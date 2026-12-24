// Wi-Fi, clock from the internet and updates. One task owns the radio, everything else only leaves wishes.
#include "net.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "board.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_rom_crc.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "race.h"
#include "sys.h"

static const char *TAG = "net";
#define UPDATE_URL "https://github.com/Bugosaurus/race-tyre-display/releases/latest/download/"  // version.txt and race-tyre-v<version>-update.bin
#define NTP_SERVER "pool.ntp.org"
static nvs_handle_t s_nvs;
static int64_t ms(void) { return esp_timer_get_time() / 1000; }

// ---------- wishes from the pages
static volatile bool w_scan, w_join, w_cancel, w_forget, w_ntp, w_check, w_install;
static char w_ssid[33], w_pass[65];
// ---------- what the pages see
static net_t s_nets[MAX_NETS];
static volatile int s_nnets = -1;
static volatile join_t s_join;
static volatile bool s_online, s_clock_ok;
static char s_ssid[33], s_pass[65];
// ---------- news from the radio
static volatile bool e_ip, e_down, e_scan, e_time;
static volatile int e_reason;

void sys_scan(void) { s_nnets = -1; w_scan = true; }
int sys_nets(const net_t **l) { *l = s_nets; return s_nnets; }
void sys_join(const char *ssid, const char *pass) {
    snprintf(w_ssid, sizeof w_ssid, "%s", ssid);
    snprintf(w_pass, sizeof w_pass, "%s", pass);
    s_join = JOIN_BUSY;
    w_cancel = false;
    w_join = true;
}
join_t sys_join_state(void) { return s_join; }
void sys_join_cancel(void) { w_cancel = true; }
void sys_forget(void) { s_online = false; w_forget = true; }
const char *sys_ssid(void) { return s_ssid; }
bool sys_online(void) { return s_online; }
bool sys_clock_ok(void) { return s_clock_ok; }
static int64_t s_ntp_at = -100000;
static volatile bool s_ntp_busy;
void sys_ntp(void) { w_ntp = true; }
ntp_t sys_ntp_state(void) { return !s_online ? NTP_NONE : s_ntp_busy ? NTP_BUSY : s_clock_ok ? NTP_OK : NTP_BUSY; }
void sys_save(const struct set *s) { if (nvs_set_blob(s_nvs, "set", s, sizeof *s) != ESP_OK || nvs_commit(s_nvs) != ESP_OK) ESP_LOGE(TAG, "settings not stored"); }
void sys_restart(void) { board_light(0); esp_restart(); }
void sys_reset(void) { nvs_erase_all(s_nvs); nvs_commit(s_nvs); sys_restart(); }

// ---------- race data: two files in their own part of the flash. The head is written last, so a cut-off write is never used
#define DATA_URL "https://raw.githubusercontent.com/Bugosaurus/race-tyre-display/main/data/"
typedef struct { uint32_t magic, len, crc, pad; } head_t;
#define MAGIC 0x31445452
static const struct { uint32_t at, room; const char *name; } FILES[F_COUNT] = {{0, 0x40000, "latest.json"}, {0x40000, 0x1C0000, "season.jsonl"}};
static const esp_partition_t *d_part;
static uint32_t d_crc[F_COUNT];  // of the stored files, 0: none
static volatile bool d_new, d_wish;
static volatile int64_t d_at, d_next_race, d_last_race;
static bool d_first = true;
int64_t sys_data_at(void) { return d_at; }
bool net_new_data(void) { bool n = d_new; d_new = false; return n; }
void net_race(int64_t next, int64_t last) { d_next_race = next; d_last_race = last; }
char *net_file(file_t f, size_t *len) {
    head_t h;
    if (!d_part || esp_partition_read(d_part, FILES[f].at, &h, sizeof h) != ESP_OK || h.magic != MAGIC || !h.len || h.len > FILES[f].room - 4096) return NULL;
    char *b = heap_caps_malloc(h.len + 1, MALLOC_CAP_SPIRAM);
    if (!b) return NULL;
    if (esp_partition_read(d_part, FILES[f].at + 4096, b, h.len) != ESP_OK || esp_rom_crc32_le(0, (uint8_t *)b, h.len) != h.crc) { free(b); return NULL; }
    b[h.len] = 0;
    *len = h.len;
    d_crc[f] = h.crc;
    return b;
}
static bool store(file_t f, const char *b, uint32_t len, uint32_t crc) {
    if (!d_part || len > FILES[f].room - 4096) return false;
    uint32_t span = 4096 + ((len + 4095) & ~4095u);
    for (uint32_t o = 0; o < span; o += 4096) {  // in small steps, the picture goes on meanwhile
        if (esp_partition_erase_range(d_part, FILES[f].at + o, 4096) != ESP_OK) return false;
        vTaskDelay(1);
    }
    for (uint32_t o = 0; o < len; o += 4096) {
        if (esp_partition_write(d_part, FILES[f].at + 4096 + o, b + o, len - o < 4096 ? len - o : 4096) != ESP_OK) return false;
        vTaskDelay(1);
    }
    head_t h = {MAGIC, len, crc, 0};
    if (esp_partition_write(d_part, FILES[f].at, &h, sizeof h) != ESP_OK) return false;
    d_crc[f] = crc;
    return true;
}

void net_load_settings(set_t *s, bool clock_kept) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { ESP_ERROR_CHECK(nvs_flash_erase()); e = nvs_flash_init(); }
    ESP_ERROR_CHECK(e);
    ESP_ERROR_CHECK(nvs_open("tyre", NVS_READWRITE, &s_nvs));
    set_defaults(s);
    set_t t = *s;
    size_t n = sizeof t;
    if (nvs_get_blob(s_nvs, "set", &t, &n) == ESP_OK && n >= offsetof(set_t, ready)) *s = t;  // older versions stored less
    set_check(s);
    d_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "data");
    int64_t at = 0;
    nvs_get_i64(s_nvs, "data_at", &at);
    d_at = at;
    n = sizeof s_ssid;
    if (nvs_get_str(s_nvs, "ssid", s_ssid, &n) != ESP_OK) s_ssid[0] = 0;
    n = sizeof s_pass;
    if (nvs_get_str(s_nvs, "pass", s_pass, &n) != ESP_OK) s_pass[0] = 0;
    uint8_t timed = 0;
    nvs_get_u8(s_nvs, "timed", &timed);
    s_clock_ok = clock_kept && timed;  // the chip has been running since it was set from the internet
    if (timed && !clock_kept) { nvs_set_u8(s_nvs, "timed", 0); nvs_commit(s_nvs); }
}

// ---------- updates
static volatile upd_t u_state;
static volatile int u_percent;
static volatile bool u_running, u_user, u_load, d_busy;  // u_user: asked for by a tap, so it may restart at once
static char u_version[12];
upd_t sys_update(int *p, const char **v) { if (p) *p = u_percent; if (v) *v = u_version; return u_state; }
void sys_update_check(void) { if (u_running) return; u_state = UPD_SEARCH; w_check = true; }
void sys_update_install(void) { if (u_running) return; u_state = UPD_LOAD; u_percent = 0; w_install = true; }

bool sys_data_busy(void) { return d_busy || (d_wish && s_online); }
void sys_data_check(void) { if (s_online) d_wish = true; }
static bool parse(const char *s, int v[3]) {
    v[0] = v[1] = v[2] = 0;
    for (int i = 0; i < 3; i++) {
        char *e;
        long n = strtol(s, &e, 10);
        if (e == s || n < 0 || n > 9999) return false;
        v[i] = (int)n;
        if (*e != '.') return *e == 0 && i > 0;
        s = e + 1;
    }
    return false;
}
static bool newer(const char *a, const char *b) {
    int x[3], y[3];
    if (!parse(a, x) || !parse(b, y)) return false;
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}
typedef struct { char b[32]; int n; } small_t;
static esp_err_t on_http(esp_http_client_event_t *e) {
    small_t *s = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_DATA && esp_http_client_get_status_code(e->client) == 200)
        for (int i = 0; i < e->data_len && s->n < (int)sizeof s->b - 1; i++) s->b[s->n++] = ((char *)e->data)[i];
    return ESP_OK;
}
// GitHub answers with long addresses, so both buffers are larger than usual
#define HTTP_BASICS .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 15000, .buffer_size = 4096, .buffer_size_tx = 4096, .max_redirection_count = 5, .user_agent = "race-tyre-display"
static bool ask_version(char *out, size_t cap) {
    small_t s = {0};
    esp_http_client_config_t c = {.url = UPDATE_URL "version.txt", .event_handler = on_http, .user_data = &s, HTTP_BASICS};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return false;
    esp_err_t e = esp_http_client_perform(h);
    int code = esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);
    while (s.n && strchr(" \r\n", s.b[s.n - 1])) s.b[--s.n] = 0;
    int v[3];
    if (e != ESP_OK || code != 200 || s.n >= (int)cap || !parse(s.b, v)) { ESP_LOGW(TAG, "update check: %s, answer %d", esp_err_to_name(e), code); return false; }
    strcpy(out, s.b);
    return true;
}
static bool load_update(void) {
    char url[160];
    snprintf(url, sizeof url, UPDATE_URL "race-tyre-v%s-update.bin", u_version);
    esp_http_client_config_t c = {.url = url, .keep_alive_enable = true, HTTP_BASICS};
    esp_https_ota_config_t o = {.http_config = &c};
    esp_https_ota_handle_t h = NULL;
    esp_app_desc_t d;
    if (esp_https_ota_begin(&o, &h) != ESP_OK || !h) return false;
    esp_err_t e = esp_https_ota_get_img_desc(h, &d);
    const esp_app_desc_t *me = esp_app_get_description();
    // only this project, and exactly the version that was announced
    if (e != ESP_OK || strcmp(d.project_name, me->project_name) || strcmp(d.version, u_version)) { esp_https_ota_abort(h); return false; }
    int size = esp_https_ota_get_image_size(h);
    while ((e = esp_https_ota_perform(h)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
        if (size > 0) u_percent = (int)(esp_https_ota_get_image_len_read(h) * 100LL / size);
        vTaskDelay(pdMS_TO_TICKS(5));  // the display needs its share of the memory
    }
    if (e != ESP_OK || !esp_https_ota_is_complete_data_received(h)) { esp_https_ota_abort(h); return false; }
    return esp_https_ota_finish(h) == ESP_OK;  // checks the checksum of the whole image
}
static void update_task(void *arg) {
    bool load = u_load;
    const char *mine = esp_app_get_description()->version;
    if (!load) {
        char v[12];
        if (!ask_version(v, sizeof v)) u_state = UPD_FAILED;
        else if (!newer(v, mine)) u_state = UPD_CURRENT;
        else {
            strcpy(u_version, v);
            esp_app_desc_t d;
            const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
            bool failed_before = bad && esp_ota_get_partition_description(bad, &d) == ESP_OK && !strcmp(d.version, v);
            u_state = UPD_NEW;
            load = SET.auto_update && !failed_before;  // a version that did not start here is not fetched again by itself
        }
    }
    if (load) {
        u_percent = 0;
        u_state = UPD_LOAD;
        bool ok = load_update();
        ESP_LOGI(TAG, "update %s %s", u_version, ok ? "loaded" : "failed");
        u_state = ok ? UPD_READY : UPD_FAILED;
        if (ok && u_user) { sys_save(&SET); vTaskDelay(pdMS_TO_TICKS(1500)); sys_restart(); }
    }
    u_running = false;
    vTaskDelete(NULL);
}
// ---------- fetching the race data
typedef struct { char *b; uint32_t n, room; } big_t;
static esp_err_t on_big(esp_http_client_event_t *e) {
    big_t *s = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_DATA && esp_http_client_get_status_code(e->client) == 200) {
        if (s->n + e->data_len > s->room) { s->n = s->room + 1; return ESP_FAIL; }
        memcpy(s->b + s->n, e->data, e->data_len);
        s->n += e->data_len;
    }
    return ESP_OK;
}
static bool fetch(const char *name, big_t *s) {
    char url[160];
    snprintf(url, sizeof url, DATA_URL "%s/%s", SET.source == SRC_OPENF1 ? "openf1" : "jolpica", name);
    esp_http_client_config_t c = {.url = url, .event_handler = on_big, .user_data = s, HTTP_BASICS};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return false;
    s->n = 0;
    esp_err_t e = esp_http_client_perform(h);
    int code = esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);
    if (e != ESP_OK || code != 200) ESP_LOGW(TAG, "%s: %s, answer %d", name, esp_err_to_name(e), code);
    return e == ESP_OK && code == 200 && s->n <= s->room;
}
static bool usable(file_t f, const char *b, size_t len) {  // a file that the pages can't read is never stored
    bool ok = false;
    if (f == F_LATEST) { race_t *r = heap_caps_malloc(sizeof *r, MALLOC_CAP_SPIRAM); ok = r && race_parse(r, b, len); free(r); }
    else { season_t *s = heap_caps_malloc(sizeof *s, MALLOC_CAP_SPIRAM); ok = s && season_index(s, b, len) > 0; free(s); }
    return ok;
}
static void data_task(void *arg) {  // stamp.txt has one line per file: checksum and length. Only what changed is loaded
    big_t s = {.room = 4000};
    s.b = heap_caps_malloc(s.room + 1, MALLOC_CAP_SPIRAM);
    bool good = s.b && fetch("stamp.txt", &s), any = false;
    if (good) {
        s.b[s.n] = 0;
        char *p = s.b;
        for (int f = 0; f < F_COUNT && good; f++) {
            uint32_t crc = strtoul(p, &p, 16), len = strtoul(p, &p, 10);
            if (!len || len > FILES[f].room - 4096) { good = false; break; }
            if (crc == d_crc[f]) continue;
            big_t d = {.room = len};
            d.b = heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
            good = d.b && fetch(FILES[f].name, &d) && d.n == len && esp_rom_crc32_le(0, (uint8_t *)d.b, len) == crc && usable(f, d.b, len) && store(f, d.b, len, crc);
            free(d.b);
            any |= good;
            ESP_LOGI(TAG, "%s: %s", FILES[f].name, good ? "stored" : "not usable");
        }
    }
    free(s.b);
    if (any) d_new = true;
    if (good) { d_at = time(NULL); nvs_set_i64(s_nvs, "data_at", d_at); nvs_commit(s_nvs); }
    d_busy = false;
    u_running = false;
    vTaskDelete(NULL);
}
static int64_t data_pause(void) {  // ms until the next look: often after a race, otherwise four times a day
    int64_t now = time(NULL), since = now - d_next_race;
    bool waiting = s_clock_ok && d_next_race && since > 5400 && since < 2 * 86400;  // the known "next" race is over, its result is not here yet
    return waiting ? 900000 + esp_random() % 300000 : 21600000 + esp_random() % 3600000;
}
static void start_update(bool load, bool user) {
    u_load = load; u_user = load && user; u_running = true;
    if (!load) u_state = UPD_SEARCH;
    if (xTaskCreatePinnedToCore(update_task, "update", 10240, NULL, 2, NULL, 0) != pdPASS) { u_running = false; u_state = UPD_FAILED; }
}
void net_healthy(void) {  // called again and again; only now the new version is kept
    static bool done;
    if (done || (s_ssid[0] && !s_online && ms() < 600000)) return;  // it should also find its way back into the network
    done = true;
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "this version is kept");
    }
}

// ---------- radio
static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) e_ip = true;
    if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) e_scan = true;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) { e_reason = ((wifi_event_sta_disconnected_t *)data)->reason; e_down = true; }
}
static void on_time(struct timeval *tv) { e_time = true; }
static void connect_to(const char *ssid, const char *pass) {
    wifi_config_t c = {0};
    memcpy(c.sta.ssid, ssid, strnlen(ssid, 32));
    memcpy(c.sta.password, pass, strnlen(pass, 64));
    c.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;  // never fall back to an open copy of the network
    c.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    c.sta.pmf_cfg.capable = true;
    c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    e_down = e_ip = false;
    esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &c);
    if (e == ESP_OK) e = esp_wifi_connect();
    if (e != ESP_OK) { ESP_LOGW(TAG, "connect: %s", esp_err_to_name(e)); e_reason = 0; e_down = true; }
}
static void read_scan(void) {
    uint16_t n = 40;
    wifi_ap_record_t *r = calloc(n, sizeof *r);
    int k = 0;
    if (r && esp_wifi_scan_get_ap_records(&n, r) == ESP_OK)
        for (int i = 0; i < n && k < MAX_NETS; i++) {  // strongest first
            bool known = !r[i].ssid[0];
            for (int j = 0; j < k; j++) known |= !strcmp(s_nets[j].ssid, (char *)r[i].ssid);
            if (known) continue;
            snprintf(s_nets[k].ssid, sizeof s_nets[k].ssid, "%s", (char *)r[i].ssid);
            s_nets[k].bars = r[i].rssi > -58 ? 4 : r[i].rssi > -68 ? 3 : r[i].rssi > -78 ? 2 : 1;
            s_nets[k++].lock = r[i].authmode != WIFI_AUTH_OPEN && r[i].authmode != WIFI_AUTH_OWE;
        }
    free(r);
    esp_wifi_clear_ap_list();
    s_nnets = k;
}
static bool wrong_password(int r) {
    return r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_EXPIRE || r == WIFI_REASON_MIC_FAILURE;
}
static void net_task(void *arg) {
    enum { IDLE, WAITING, TRYING, JOINING, ON } st = s_ssid[0] ? WAITING : IDLE;
    int64_t at = 0, wait = 0, scan_at = 0, asked = 0, next_check = 0, next_data = 0;  // at: when the current state began
    bool sntp = false, scanning = false, linked = false;    // linked: the radio is busy with a network
    int tries = 0;
#define GO(s) do { st = s; at = ms(); } while (0)
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        int64_t t = ms();
        if (w_forget) {
            w_forget = false;
            nvs_erase_key(s_nvs, "ssid"); nvs_erase_key(s_nvs, "pass"); nvs_commit(s_nvs);
            s_ssid[0] = s_pass[0] = 0; s_online = false;
            esp_wifi_disconnect(); linked = false;
            GO(IDLE);
        }
        if (w_cancel) {
            w_cancel = false;
            if (st == JOINING) { esp_wifi_disconnect(); linked = false; wait = 500; GO(s_ssid[0] ? WAITING : IDLE); }
        }
        if (w_join && !scanning) {
            w_join = false;
            if (linked) { esp_wifi_disconnect(); vTaskDelay(pdMS_TO_TICKS(300)); }
            s_online = false; tries = 0; linked = true;
            GO(JOINING);
            connect_to(w_ssid, w_pass);
        }
        if (w_scan && !scanning) {
            w_scan = false;
            if (!asked) asked = t;
            if (st == TRYING) { esp_wifi_disconnect(); linked = false; wait = 1000; GO(WAITING); }  // the radio cannot search and connect at once
            e_scan = false; scanning = true; scan_at = t;
            if (esp_wifi_scan_start(NULL, false) != ESP_OK) { scanning = false; if (t - asked > 5000) { s_nnets = 0; asked = 0; } else w_scan = true; }  // still letting go of a network: try again
            else asked = 0;
        }
        if (scanning && (e_scan || t - scan_at > 12000)) {
            if (e_scan) read_scan(); else { esp_wifi_scan_stop(); s_nnets = 0; }
            scanning = false;
        }
        if (e_ip) {
            e_ip = false;
            if (st == JOINING) {  // only a network that works is stored
                strcpy(s_ssid, w_ssid); strcpy(s_pass, w_pass);
                nvs_set_str(s_nvs, "ssid", s_ssid); nvs_set_str(s_nvs, "pass", s_pass); nvs_commit(s_nvs);
                memset(w_pass, 0, sizeof w_pass);
                s_join = JOIN_OK;
            }
            if (st == JOINING || st == TRYING) {
                GO(ON); s_online = true; wait = 0; w_ntp = true;
                next_check = t + 20000;
            }
        }
        if (e_down) {
            e_down = false;
            int r = e_reason;
            if (st == JOINING && r != WIFI_REASON_ASSOC_LEAVE) {
                ESP_LOGI(TAG, "join: reason %d", r);
                if (++tries < 3) connect_to(w_ssid, w_pass);  // one lost packet looks like a wrong password
                else { s_join = wrong_password(r) ? JOIN_BAD : JOIN_FAILED; linked = false; wait = 500; GO(s_ssid[0] ? WAITING : IDLE); }
            } else if (st == ON || st == TRYING) {
                s_online = false; linked = false;
                wait = wait ? (wait * 2 > 120000 ? 120000 : wait * 2) : 2000;
                GO(WAITING);
            }
        }
        if (st == JOINING && t - at > 30000) { s_join = JOIN_FAILED; esp_wifi_disconnect(); linked = false; wait = 500; GO(s_ssid[0] ? WAITING : IDLE); }
        if (st == TRYING && t - at > 30000) { esp_wifi_disconnect(); linked = false; wait = 60000; GO(WAITING); }
        if (st == WAITING && t - at >= wait && !scanning) { linked = true; GO(TRYING); connect_to(s_ssid, s_pass); }

        if (w_ntp && s_online) {
            w_ntp = false;
            if (t - s_ntp_at > 20000) {  // the servers are run by volunteers, so not more often
                s_ntp_at = t; s_ntp_busy = true;
                if (!sntp) { esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG(NTP_SERVER); c.sync_cb = on_time; sntp = esp_netif_sntp_init(&c) == ESP_OK; }
                else esp_sntp_restart();
            }
        }
        if (s_ntp_busy && t - s_ntp_at > 15000) s_ntp_busy = false;
        if (e_time) {
            e_time = false;
            s_ntp_busy = false;
            if (!s_clock_ok) { nvs_set_u8(s_nvs, "timed", 1); nvs_commit(s_nvs); }
            s_clock_ok = true;
            board_clock_set(time(NULL));  // keeps the time while there is no Wi-Fi
            ESP_LOGI(TAG, "clock set from " NTP_SERVER);
        }

        static uint8_t source = 255;
        if (source != SET.source) { if (source != 255) d_wish = true; source = SET.source; }
        if (!u_running) {
            if (w_check || w_install) {
                bool load = w_install;
                w_check = w_install = false;
                if (s_online) start_update(load, true); else u_state = UPD_FAILED;
            } else if (s_online && s_clock_ok && (d_wish || d_first || t > next_data)) {
                d_wish = d_first = false;
                next_data = t + data_pause();
                d_busy = u_running = true;
                if (xTaskCreatePinnedToCore(data_task, "data", 10240, NULL, 2, NULL, 0) != pdPASS) d_busy = u_running = false;
            } else if (s_online && t > next_check && SET.auto_update && u_state != UPD_READY) {
                next_check = t + 86400000 + esp_random() % 3600000;  // once a day, not all devices in the same second
                start_update(false, false);
            }
        }
    }
}
void net_start(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&c));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    xTaskCreatePinnedToCore(net_task, "net", 6144, NULL, 3, NULL, 0);
}
