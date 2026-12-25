// Race tyre display: countdown, replay, podium and standings. The race data comes from the internet, with built-in files to start with.
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "app.h"
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "net.h"

static const char *TAG = "tyre";
extern const uint8_t font_start[] asm("_binary_font_bin_start"), font_end[] asm("_binary_font_bin_end");
extern const uint8_t more_start[] asm("_binary_font_more_bin_start"), more_end[] asm("_binary_font_more_bin_end");
extern const char season_start[] asm("_binary_season_jsonl_start"), season_end[] asm("_binary_season_jsonl_end");
extern const char demo_start[] asm("_binary_demo_json_start"), demo_end[] asm("_binary_demo_json_end");
static uint16_t *s_fb[2];

static void breathe(void) { esp_rom_delay_us(100); }
static bool set_clock(void) {
    int64_t t = 0;
    bool kept = board_clock_get(&t) && t > BUILD_TIME;
    if (!kept) board_clock_set(t = BUILD_TIME);  // without Wi-Fi the build time is the best guess
    struct timeval tv = {.tv_sec = t};
    settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "clock: %s, %" PRId64, kept ? "kept by the clock chip" : "set to the build time", t);
    return kept;
}
// The files from the internet if there are any that can be read, otherwise the built-in ones
typedef struct { race_t race; season_t season; char *text; } data_t;
static data_t *load_data(void) {
    data_t *d = heap_caps_calloc(1, sizeof *d, MALLOC_CAP_SPIRAM), *b = heap_caps_calloc(1, sizeof *b, MALLOC_CAP_SPIRAM);
    if (!d || !b) return NULL;
    size_t n = 0;
    char *t = net_file(F_LATEST, &n);
    bool stored = t && race_parse(&d->race, t, n), built = race_parse(&b->race, demo_start, demo_end - demo_start);
    free(t);
    // a new firmware can bring newer data than the last download
#define DAY_OF(r) days_from_civil((r).y, (r).m, (r).d)
    if (built && (!stored || DAY_OF(b->race.last) > DAY_OF(d->race.last))) { d->race = b->race; stored = true; }
    free(b);
    if (!stored) { free(d); return NULL; }
    d->text = net_file(F_SEASON, &n);
    if (!d->text || !season_index(&d->season, d->text, n) || DAY_OF(d->season.r[d->season.n - 1]) < DAY_OF(d->race.last)) {
        season_t *s = heap_caps_calloc(1, sizeof *s, MALLOC_CAP_SPIRAM);
        if (s && season_index(s, season_start, season_end - season_start) && (!d->season.n || DAY_OF(s->r[s->n - 1]) > DAY_OF(d->season.r[d->season.n - 1]))) d->season = *s;
        free(s);
    }
    net_race(d->race.next.valid ? d->race.next.timed ? d->race.next.at : days_from_civil(d->race.next.y, d->race.next.m, d->race.next.d) * 86400 + 43200 : 0, DAY_OF(d->race.last) * 86400);
    ESP_LOGI(TAG, "data: %s, %d races of the season", d->race.last.name, d->season.n);
    return d;
}
static const uint8_t *aligned(const uint8_t *from, const uint8_t *to) {  // the font tables are read as whole numbers, so they must start on a multiple of four
    if (!((uintptr_t)from & 3)) return from;
    uint8_t *copy = heap_caps_malloc(to - from, MALLOC_CAP_SPIRAM);
    return copy ? memcpy(copy, from, to - from) : from;
}
static void render(void *arg) {
    data_t *data = load_data();
    const uint8_t *font = aligned(font_start, font_end), *more = aligned(more_start, more_end);
    if (!data || !gfx_init(font, font_end - font_start) || !gfx_more(more, more_end - more_start)) {
        ESP_LOGE(TAG, "font or data file not readable");
        vTaskDelete(NULL);
    }
    gfx_breathe = breathe;
    app_init(&data->race, &data->season, esp_timer_get_time() / 1000);
    app_boot(esp_timer_get_time() / 1000);
    int i = 1, frames = 0, misses = 0, late = 0;
    touch_t held = {0};
    float light = 0;
    int64_t last = esp_timer_get_time(), shown = last, busy = 0, worst = 0;
    for (;;) {
        touch_t t = {0};
        t.down = board_touch(&t.x, &t.y);
        if (t.down) { held = t; misses = 0; }
        else if (held.down && ++misses < 3) t = held;  // one failed read does not count as a release
        else held.down = false;
        if (net_new_data()) {
            data_t *fresh = load_data();
            if (fresh) { app_data(&fresh->race, &fresh->season, esp_timer_get_time() / 1000); free(data->text); free(data); data = fresh; }
        }
        struct timeval tv;
        gettimeofday(&tv, NULL);
        int64_t a = esp_timer_get_time();
        float want = app_frame(a / 1000, tv.tv_sec * 1000LL + tv.tv_usec / 1000, t);
        if (want < light) board_light(light = want);  // darker before the new picture, brighter after it
        gfx_flush(i, s_fb[i]);
        int64_t b = esp_timer_get_time();
        board_present(s_fb[i]);
        i ^= 1;
        if (want > light) board_light(light = want);
        int64_t now = esp_timer_get_time();
        busy += b - a;
        if (b - a > worst) worst = b - a;
        if (now - shown > 22000) late++;
        shown = now;
        frames++;
        if (now - last >= 10000000) {
            float c = 0;
            board_temp(&c);
            ESP_LOGI(TAG, "%.1f frames/s, drawing %.1f ms, at most %.1f ms, late %d, chip %.0f C, free memory %u", frames * 1e6f / (now - last), busy / 1000.0f / frames, worst / 1000.0f, late, c, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            if (now > 30000000) net_healthy();
            last = now; frames = late = 0; busy = worst = 0;
        }
    }
}
void app_main(void) {
    board_state_t st;
    ESP_ERROR_CHECK(board_init(&st, &s_fb[0], &s_fb[1]));
    net_load_settings(&SET, set_clock());
    xTaskCreatePinnedToCore(render, "render", 16384, NULL, 5, NULL, 1);  // display output and radio run on core 0
    net_start();
}
