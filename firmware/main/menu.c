#include "menu.h"
#include <stdlib.h>
#include "sys.h"
#include "texts.h"
#include "tz.h"
#include "ui.h"

#define GREY RGB(38, 38, 40)
#define DARK RGB(25, 25, 27)
#define ROWH 60
#define LT 104
#define LB 376
#define LX 96.0f
#define LR 384.0f
#define NITEMS 12
enum { S_MENU, S_SHOW, S_RACES, S_FAV, S_WIFI, S_DIAL, S_LANG, S_NIGHT, S_TIME, S_PAGES, S_REPLAY, S_SOURCE, S_DEVICE, S_OFF, S_HOUR, S_REGION, S_CITY, S_SPEED, S_FREQ, S_SOFTWARE, S_ASK, S_KB, S_JOIN };
static const uint8_t ITEM[NITEMS] = {S_SHOW, S_FAV, S_WIFI, S_DIAL, S_LANG, S_NIGHT, S_TIME, S_PAGES, S_REPLAY, S_SOURCE, S_DEVICE, S_OFF};
static const uint8_t ITEM_TEXT[NITEMS] = {M_show, M_fav, M_wifi, M_bright, M_lang, M_night, M_time, M_pages, M_replay, M_source, M_device, M_off};
static const uint8_t PAGE_TEXT[P_PAGES] = {M_countdown, M_replay, M_result, M_table};
static const char *const REGION[] = {"Africa", "America", "Asia", "Atlantic", "Australia", "Europe", "Indian", "Pacific"};
enum { K_NONE, K_CHAR, K_SHIFT, K_DEL, K_NUM, K_SYM, K_SPACE, K_OK };
typedef struct { uint8_t f; char c[4]; float x, y, w; } keycap_t;
typedef struct {
    uint8_t k, arg;
    float y, v;
    int press;
    int64_t at;          // when it was opened
    char net[33];        // network that is being joined
    // keyboard
    bool pass, hide, rep;
    uint8_t up, layer;
    int64_t up_at, key_at;
    keycap_t key;
    char text[64];
} scr_t;
#define DEPTH 6
static scr_t s_stack[DEPTH];
static int s_n;
static const race_t *R;
static const season_t *Y;
static int s_page, s_race;
static int s_setup;  // first start: 0, or the step 1 to STEPS. The same lists as in the settings, with a button that leads on
#define STEPS 4
static int64_t s_at, s_touch, s_up, s_now;
static float s_pos, s_goal;
static struct { bool on; char axis; bool dial; int x, y, lx, ly; float p0, v; } D;
static menu_t s_result;

static scr_t *top(void) { return &s_stack[s_n - 1]; }
static int wrap(int i) { return ((i % NITEMS) + NITEMS) % NITEMS; }

// ---------- icons, drawn around 0, 0 in a field of about 34 x 34. Colours are mixed instead of see-through, so joints stay clean
static float ix, iy, is;
static uint16_t ic;
static void L(int n, const float *p) { for (int i = 0; i + 3 < n; i += 2) gfx_stroke(ix + p[i] * is, iy + p[i + 1] * is, ix + p[i + 2] * is, iy + p[i + 3] * is, 2.5f * is, ic); }
#define LINES(...) L(sizeof((float[]){__VA_ARGS__}) / sizeof(float), (float[]){__VA_ARGS__})
static void O(float x, float y, float r, float from, float to) {  // turns, clockwise from the top
    gfx_arc(ix + x * is, iy + y * is, r * is, 2.5f * is, from, to, ic);
    if (to - from < 0.999f) for (int i = 0; i < 2; i++) { float a = (i ? to : from) * 6.2831853f; gfx_disc(ix + (x + sinf(a) * r) * is, iy + (y - cosf(a) * r) * is, 1.25f * is, ic); }
}
static void dot(float x, float y, float r, uint16_t col) { gfx_disc(ix + x * is, iy + y * is, r * is, col); }
static void oval(float x, float y, float rx, float ry, float from, float to, int n) {
    for (int i = 0; i < n; i++) {
        float a = (from + (to - from) * i / n) * 6.2831853f, b = (from + (to - from) * (i + 1) / n) * 6.2831853f;
        LINES(x + sinf(a) * rx, y - cosf(a) * ry, x + sinf(b) * rx, y - cosf(b) * ry);
    }
}
static void frame_box(float x, float y, float w, float h, float r, uint16_t bg) {
    gfx_box(ix + (x - 1.25f) * is, iy + (y - 1.25f) * is, (w + 2.5f) * is, (h + 2.5f) * is, (r + 1.25f) * is, ic);
    gfx_box(ix + (x + 1.25f) * is, iy + (y + 1.25f) * is, (w - 2.5f) * is, (h - 2.5f) * is, (r - 1.25f) * is, bg);
}
enum { I_CHECK = 100, I_CROSS, I_BACK, I_MORE, I_LOCK, I_DEL, I_SHIFT, I_EYE };
static void icon(int k, float x, float y, float s, uint16_t col, uint16_t bg) {
    ix = x; iy = y; is = s; ic = col;
    switch (k) {
    case S_SHOW: O(0, 0, 15, 0, 1); gfx_tri(x - 4 * s, y - 7 * s, x + 8 * s, y, x - 4 * s, y + 7 * s, col); break;
    case S_FAV: {
        if (SET.fav[0]) ic = SKY;
        float p[22];
        for (int i = 0; i < 11; i++) { float a = i * 0.62831853f, q = i & 1 ? 7.2f : 16; p[i * 2] = sinf(a) * q; p[i * 2 + 1] = 1 - cosf(a) * q; }
        if (SET.fav[0]) {
            for (int i = 0; i < 10; i += 2) { int a = (i + 9) % 10; gfx_tri(x + p[i * 2] * s, y + p[i * 2 + 1] * s, x + p[i * 2 + 2] * s, y + p[i * 2 + 3] * s, x + p[a * 2] * s, y + p[a * 2 + 1] * s, ic); }
            dot(0, 1, 7.2f, ic);
        }
        L(22, p);
        break;
    }
    case S_WIFI: for (int i = 0; i < 3; i++) O(0, 11, 8 + 7 * i, -0.125f, 0.125f); dot(0, 10, 2.8f, col); break;
    case S_DIAL: dot(0, 0, 7, col); for (int i = 0; i < 8; i++) { float a = i * 0.78539816f; LINES(cosf(a) * 12, sinf(a) * 12, cosf(a) * 17, sinf(a) * 17); } break;
    case S_LANG: O(0, 0, 15, 0, 1); oval(0, 0, 6.5f, 15, 0, 1, 16); LINES(-15, 0, 15, 0); break;
    case S_NIGHT: dot(-1, 1, 15, col); dot(6, -4, 12.5f, bg); break;
    case S_TIME: O(0, 0, 15, 0, 1); LINES(0, -9, 0, 0, 6, 4); break;
    case S_PAGES: dot(-5, 0, 11, col); O(6, 0, 11, -0.06f, 0.56f); break;
    case S_REPLAY: O(0, 0, 14, 0.075f, 0.925f); LINES(-14, -14, -8.5f, -11, -11, -4.5f); break;
    case S_SOURCE: oval(0, -10, 13, 5, 0, 1, 14); oval(0, 0, 13, 5, 0.25f, 0.75f, 7); oval(0, 10, 13, 5, 0.25f, 0.75f, 7); LINES(-13, -10, -13, 10); LINES(13, -10, 13, 10); break;
    case S_DEVICE: frame_box(-11, -11, 22, 22, 4, bg); for (int i = -5; i <= 5; i += 10) { LINES(i, -12, i, -16); LINES(i, 12, i, 16); LINES(-12, i, -16, i); LINES(12, i, 16, i); } break;
    case S_OFF: O(0, 1, 13, 0.1f, 0.9f); LINES(0, -15, 0, -2); break;
    case I_CHECK: LINES(-9, 0, -3, 7, 10, -7); break;
    case I_CROSS: LINES(-7, -7, 7, 7); LINES(7, -7, -7, 7); break;
    case I_BACK: LINES(4, -8, -4, 0, 4, 8); break;
    case I_MORE: LINES(-3, -7, 4, 0, -3, 7); break;
    case I_LOCK: gfx_box(x - 7 * s, y - 2 * s, 14 * s, 11 * s, 2 * s, col); O(0, -3, 4.5f, -0.25f, 0.25f); break;
    case I_DEL: LINES(-14, 0, -6, -9, 13, -9, 13, 9, -6, 9, -14, 0); LINES(-1, -4, 7, 4); LINES(7, -4, -1, 4); break;
    case I_SHIFT: LINES(0, -11, 11, 1, 5, 1, 5, 10, -5, 10, -5, 1, -11, 1, 0, -11); break;
    case I_EYE:
        for (int side = -1; side <= 1; side += 2) { float p[14]; for (int i = 0; i < 7; i++) { float t = i / 6.0f; p[i * 2] = -15 + 30 * t; p[i * 2 + 1] = side * 30 * t * (1 - t); } L(14, p); }
        dot(0, 0, 4.5f, col);
        break;
    }
}
static void pill(const char *label, int ic2, float y, bool red) {
    float w = fminf(270, gfx_text_width(700, 26, label) + 68), x = C - w / 2;
    gfx_box(x, y - 26, w, 52, 26, red ? RED : GREY);
    icon(ic2, x + 28, y, 0.85f, INK, 0);
    fit(label, x + 46, y, w - 62, 26, INK, 700, LEFT);
}
static bool on_pill(int x, int y, int py) { return abs(y - py) < 34 && abs(x - 240) < 125; }

// ---------- lists
typedef struct { char label[40], right[32]; bool on, more, red, play; int8_t toggle, bars; bool lock; } row_t;  // toggle, bars: -1 if the row has none
static const char *city(const char *z) {
    static char b[32];
    const char *p = strrchr(z, '/');
    snprintf(b, sizeof b, "%s", p ? p + 1 : z);
    for (char *q = b; *q; q++) if (*q == '_') *q = ' ';
    return b;
}
static bool in_region(int zone, int region) { size_t n = strlen(REGION[region]); return !strncmp(zone_name(zone), REGION[region], n) && zone_name(zone)[n] == '/'; }
static void offset(char *b, int cap, const char *rule) {
    int o = tz_offset(rule, s_now / 1000), a = abs(o);
    snprintf(b, cap, "%c%02d:%02d", o < 0 ? '-' : '+', a / 3600, a / 60 % 60);
}
static const char *update_text(char *b, int cap) {
    int p = 0;
    const char *v = "";
    switch (sys_update(&p, &v)) {
    case UPD_SEARCH: return "…";
    case UPD_CURRENT: return ui_text(M_upToDate);
    case UPD_NEW: snprintf(b, cap, "%s: v%s", ui_text(M_newV), v); return b;
    case UPD_LOAD: snprintf(b, cap, "%d %%", p); return b;
    case UPD_READY: return ui_text(M_ready);
    case UPD_FAILED: return ui_text(sys_online() ? M_failed : M_noNet);
    default: return ui_text(sys_online() ? M_unchecked : M_noNet);
    }
}
static int by_code(const void *a, const void *b) { return strcmp(R->top[*(const uint8_t *)a].c, R->top[*(const uint8_t *)b].c); }
static int races_on(void) { int n = 0; for (int i = 0; i < Y->n; i++) n += race_on(&Y->r[i]); return n; }
static int rows(const scr_t *s, int i, row_t *r) {  // returns how many there are, fills row i if r is given
    const char *label = "", *right = "";
    const net_t *net;
    char b[32], b2[40];
    int n = 0;
    if (r) { memset(r, 0, sizeof *r); r->toggle = r->bars = -1; }
#define PICK(cond) do { if (r) r->on = (cond); } while (0)
#define MORE do { if (r) r->more = true; } while (0)
    switch (s->k) {
    case S_SHOW: n = P_PAGES; if (r) { label = ui_text(PAGE_TEXT[i]); PICK(i == s_page); MORE; } break;
    case S_RACES:  // newest first. The switch takes a race in or out, the rest of the row plays it now
        n = Y->n + 1;
        if (!r) break;
        if (!i) { label = ui_text(M_all); r->toggle = races_on() == Y->n; break; }
        label = race_place(Y->r[Y->n - i].name, b2, sizeof b2);
        r->toggle = race_on(&Y->r[Y->n - i]);
        r->play = true;
        PICK(s_race == Y->n - i);
        break;
    case S_FAV: {
        n = R->ntop + 1;
        if (!r) break;
        uint8_t o[40];
        for (int k = 0; k < R->ntop; k++) o[k] = (uint8_t)k;
        qsort(o, R->ntop, 1, by_code);
        if (i) { label = R->top[o[i - 1]].c; right = R->top[o[i - 1]].n; PICK(!strcmp(SET.fav, label)); } else { label = ui_text(M_nobody); PICK(!SET.fav[0]); }
        break;
    }
    case S_WIFI:
        n = sys_nets(&net);
        if (n < 0) return 0;
        n++;
        if (!r) break;
        if (i < n - 1) { label = net[i].ssid; r->bars = net[i].bars; r->lock = net[i].lock; PICK(sys_online() && !strcmp(sys_ssid(), label)); }
        else { label = ui_text(M_other); MORE; }
        break;
    case S_LANG: n = L_COUNT; if (r) { label = TEXT[i][T_name]; PICK(SET.lang == i); } break;
    case S_NIGHT:
        n = SET.night == NIGHT_NONE ? 3 : 5;
        if (!r) break;
        if (i < 3) { static const uint8_t T[3] = {M_dimmed, M_dark, M_never}; label = ui_text(T[i]); PICK(SET.night == i); }
        else { label = ui_text(i == 3 ? M_from : M_to); snprintf(b, sizeof b, "%02d:00", i == 3 ? SET.from : SET.to); right = b; MORE; }
        break;
    case S_HOUR: n = 24; if (r) { snprintf(b, sizeof b, "%02d:00", i); label = b; PICK((s->arg ? SET.to : SET.from) == i); } break;
    case S_TIME:
        n = 4;
        if (!r) break;
        if (i == 0) { label = ui_text(M_zone); right = city(SET.tz); MORE; }
        if (i == 1) { label = "UTC"; offset(b, sizeof b, ui_rule()); right = b; }
        if (i == 2) { label = "NTP"; ntp_t t = sys_ntp_state(); right = t == NTP_BUSY ? "…" : t == NTP_OK ? "pool.ntp.org" : ui_text(M_noNet); }
        if (i == 3) { label = ui_text(M_h24); r->toggle = SET.h24; }
        break;
    case S_REGION: n = 8; if (r) { label = REGION[i]; size_t l = strlen(label); PICK(!strncmp(SET.tz, label, l) && SET.tz[l] == '/'); MORE; } break;
    case S_CITY: {
        int first = 0;
        while (!in_region(first, s->arg)) first++;
        while (first + n < zone_count() && in_region(first + n, s->arg)) n++;
        if (r) { label = city(zone_name(first + i)); offset(b, sizeof b, zone_rule(first + i)); right = b; PICK(!strcmp(SET.tz, zone_name(first + i))); }
        break;
    }
    case S_PAGES: n = P_PAGES; if (r) { label = ui_text(PAGE_TEXT[i]); r->toggle = SET.pages >> i & 1; } break;
    case S_REPLAY: {
        static const uint8_t SP[3] = {M_calm, M_normal, M_fast}, FR[3] = {M_rare, M_normal, M_tapOnly};
        n = 3;
        if (!r) break;
        if (i == 0) { label = ui_text(M_races); snprintf(b, sizeof b, "%d / %d", races_on(), Y->n); right = b; }
        if (i == 1) { label = ui_text(M_speed); right = ui_text(SP[SET.speed]); }
        if (i == 2) { label = ui_text(M_byItself); right = ui_text(FR[SET.freq]); }
        MORE;
        break;
    }
    case S_SPEED: n = 3; if (r) { static const uint8_t T[3] = {M_calm, M_normal, M_fast}; label = ui_text(T[i]); PICK(SET.speed == i); } break;
    case S_FREQ: n = 3; if (r) { static const uint8_t T[3] = {M_rare, M_normal, M_tapOnly}; label = ui_text(T[i]); PICK(SET.freq == i); } break;
    case S_SOURCE:
        n = 4;
        if (!r) break;
        if (i == 0) {  // the check: when the device last got its data
            int64_t at = sys_data_at();
            label = ui_text(M_fetched);
            right = ui_text(M_builtin);
            if (at) {
                char d[16], h[12];
                civil_t t = tz_civil(at + tz_offset(ui_rule(), at));
                ui_date(d, sizeof d, t.y, t.m, t.d);
                ui_time(h, sizeof h, at);
                snprintf(b, sizeof b, "%.5s %s", d, h);
                right = b;
            }
            if (sys_data_busy()) right = "…";
            break;
        }
        label = i == 1 ? ui_text(M_auto) : i == 2 ? "Jolpica" : "OpenF1";
        PICK(SET.source == i - 1);
        break;
    case S_SOFTWARE: {
        n = 4;
        if (!r) break;
        upd_t u = sys_update(NULL, NULL);
        if (i == 0) { label = ui_text(M_version); right = VERSION; }
        if (i == 1) { label = ui_text(M_status); right = update_text(b, sizeof b); }
        if (i == 2) { label = ui_text(M_auto); r->toggle = SET.auto_update; }
        if (i == 3) { label = ui_text(u == UPD_NEW ? M_install : u == UPD_READY ? M_restart : M_checkNow); if (u != UPD_SEARCH && u != UPD_LOAD) MORE; }
        break;
    }
    case S_DEVICE:
        n = 4;
        if (!r) break;
        if (i == 0) { label = ui_text(M_software); right = update_text(b, sizeof b); MORE; }
        if (i == 1) { label = ui_text(M_data); if (R->gen_y) ui_date(b, sizeof b, R->gen_y, R->gen_m, R->gen_d); else strcpy(b, "–"); right = b; }
        if (i == 2) { label = ui_text(M_restart); MORE; }
        if (i == 3) { label = ui_text(M_reset); MORE; r->red = true; }
        break;
    }
    if (r) { snprintf(r->label, sizeof r->label, "%s", label); snprintf(r->right, sizeof r->right, "%s", right); }
    return n;
}
static int title(const scr_t *s) {
    switch (s->k) {
    case S_HOUR: return s->arg ? M_to : M_from;
    case S_REGION: case S_CITY: return M_zone;
    case S_RACES: return M_races;
    case S_SPEED: return M_speed;
    case S_SOFTWARE: return M_software;
    case S_FREQ: return M_byItself;
    default: for (int i = 0; i < NITEMS; i++) if (ITEM[i] == s->k) return ITEM_TEXT[i]; return M_settings;
    }
}
static bool is_list(const scr_t *s) { return s->k != S_MENU && s->k != S_DIAL && s->k != S_ASK && s->k != S_KB && s->k != S_JOIN; }
static float max_scroll(const scr_t *s) { return fmaxf(0, rows(s, 0, NULL) * ROWH - (LB - LT)); }
static float pad_top(int n) { return fmaxf(0, (LB - LT - n * ROWH) / 2.0f); }  // short lists sit in the middle
static int row_at(const scr_t *s, int y) {
    int n = rows(s, 0, NULL), i = (int)floorf((y - LT - pad_top(n) + s->y) / ROWH);
    return y > LT && y < LB && i >= 0 && i < n ? i : -1;
}
static scr_t *push(int k, int arg) {
    if (s_n == DEPTH) s_n--;
    scr_t *s = &s_stack[s_n++];
    memset(s, 0, sizeof *s);
    s->k = k; s->arg = arg; s->press = -1; s->at = s_at = s_up;
    if (k == S_WIFI) sys_scan();
    else if (is_list(s)) {  // start at the chosen row
        row_t r;
        int n = rows(s, 0, NULL);
        for (int i = 2; i < n; i++) { rows(s, i, &r); if (r.on) { s->y = fminf(max_scroll(s), i * ROWH - 106); break; } }
    }
    return s;
}
static void setup_step(int n) { static const uint8_t K[STEPS] = {S_LANG, S_WIFI, S_REGION, S_PAGES}; s_setup = n; s_n = 0; push(K[n - 1], 0); }
static bool leads_on(const scr_t *s) { return s_setup && (s_n == 1 || s->k == S_CITY); }
static void back(void) {
    if (s_n > 1) { s_n--; s_at = s_up; }
    else if (!s_setup) s_result = MENU_CLOSED;
    else if (s_setup > 1) setup_step(s_setup - 1);
}
static void forward(const scr_t *s) {
    if (!leads_on(s)) back();
    else if (s_setup < STEPS) setup_step(s_setup + 1);
    else { SET.ready = 1; s_result = MENU_CLOSED; }
}

// ---------- what a tap on a row does
static void keyboard(const char *net, bool pass) { scr_t *s = push(S_KB, 0); snprintf(s->net, sizeof s->net, "%s", net); s->pass = pass; }
static void join(const char *net, const char *pw) { char n[33]; snprintf(n, sizeof n, "%s", net); sys_join(n, pw); scr_t *s = push(S_JOIN, 0); strcpy(s->net, n); }
static void tap(scr_t *s, int i) {
    row_t r;
    if (i >= rows(s, i, NULL)) return;
    rows(s, i, &r);
    switch (s->k) {
    case S_SHOW: s_page = i; s_result = MENU_GOTO; break;
    case S_RACES:
        if (!i) { bool on = races_on() != Y->n; for (int k = 0; k < Y->n; k++) race_switch(&Y->r[k], on); }
        else if (D.x < LR - 80) { s_race = Y->n - i; s_result = MENU_RACE; }
        else race_switch(&Y->r[Y->n - i], !race_on(&Y->r[Y->n - i]));
        break;
    case S_FAV: snprintf(SET.fav, sizeof SET.fav, "%.4s", i ? r.label : ""); break;
    case S_WIFI:
        if (r.bars < 0) keyboard("", false);
        else {
            const net_t *net;
            if (sys_nets(&net) <= i) break;
            if (r.on) { scr_t *q = push(S_ASK, 1); strcpy(q->net, net[i].ssid); }
            else if (net[i].lock) keyboard(net[i].ssid, true);
            else join(net[i].ssid, "");
        }
        break;
    case S_LANG: SET.lang = i; break;
    case S_NIGHT: if (i < 3) SET.night = i; else push(S_HOUR, i - 3); break;
    case S_HOUR: if (s->arg) SET.to = i; else SET.from = i; break;
    case S_TIME: if (i == 0) push(S_REGION, 0); if (i == 2) sys_ntp(); if (i == 3) SET.h24 = !SET.h24; break;
    case S_REGION: push(S_CITY, i); break;
    case S_CITY: { int f = 0; while (!in_region(f, s->arg)) f++; snprintf(SET.tz, sizeof SET.tz, "%s", zone_name(f + i)); break; }
    case S_PAGES: SET.pages ^= 1 << i; if (!SET.pages) SET.pages = 1 << i; break;  // one page always stays
    case S_REPLAY: push(i == 0 ? S_RACES : i == 1 ? S_SPEED : S_FREQ, 0); break;
    case S_SPEED: SET.speed = i; break;
    case S_FREQ: SET.freq = i; break;
    case S_SOURCE: if (i) SET.source = i - 1; else sys_data_check(); break;
    case S_SOFTWARE: {
        upd_t u = sys_update(NULL, NULL);
        if (i == 2) SET.auto_update = !SET.auto_update;
        if (i == 3) { if (u == UPD_NEW) sys_update_install(); else if (u == UPD_READY) { sys_save(&SET); sys_restart(); } else if (u != UPD_SEARCH && u != UPD_LOAD) sys_update_check(); }
        break;
    }
    case S_DEVICE: if (i == 0) push(S_SOFTWARE, 0); if (i == 2) { sys_save(&SET); sys_restart(); } if (i == 3) push(S_ASK, 0); break;
    }
}

// ---------- drawing
static void draw_way(const scr_t *s, bool waiting) {  // the button at the bottom of a list
    if (!leads_on(s)) { pill(ui_text(waiting ? M_cancel : M_done), waiting ? I_BACK : I_CHECK, 410, false); return; }
    pill(ui_text(s_setup == STEPS ? M_done : s_setup == 2 && !sys_online() ? M_later : M_next), s_setup == STEPS ? I_CHECK : I_MORE, 410, false);
    for (int i = 1; i <= STEPS; i++) gfx_disc(C + (i - (STEPS + 1) / 2.0f) * 16, 456, i == s_setup ? 4 : 2.5f, i == s_setup ? INK : RGB(85, 85, 85));
}
static void spinner(void) {
    float a = s_up % 3142 / 3142.0f;
    gfx_arc(C, C, 228, 5, a, a + 0.22f, RED);
    for (int i = 0; i < 2; i++) { float b = (a + i * 0.22f) * 6.2831853f; gfx_disc(C + sinf(b) * 228, C - cosf(b) * 228, 2.5f, RED); }
}
static void draw_list(scr_t *s, float k60) {
    int n = rows(s, 0, NULL);
    float mx = max_scroll(s);
    if (!D.on) {
        s->y += s->v * k60; s->v *= powf(0.92f, k60);
        if (s->y < 0 || s->y > mx) { s->y += ((s->y < 0 ? 0 : mx) - s->y) * fminf(1, 0.25f * k60); s->v *= 0.5f; }
        if (fabsf(s->v) < 0.05f) s->v = 0;
    }
    float sy = roundf(s->y * 2) / 2, pad = pad_top(n);
    char head[48];
    if (s->k == S_RACES && Y->n) snprintf(head, sizeof head, "%s %d", ui_text(M_races), Y->r[Y->n - 1].y); else snprintf(head, sizeof head, "%s", ui_text(title(s)));
    if (s->k == S_WIFI && n) {  // a round button beside the title searches again
        float w = fminf(150, gfx_text_width(500, 26, head)), x = C + w / 2 + 7;
        fit(head, C - 29, 66, 150, 26, DIM, 500, CENTER);
        gfx_disc(x, 66, 24, GREY);
        icon(S_REPLAY, x, 66, 0.72f, INK, GREY);
    } else fit(head, C, 70, 230, 26, DIM, 500, CENTER);
    if (s->k == S_WIFI && !n) { fit(ui_text(M_scanning), C, C, 300, 36, INK, 500, CENTER); spinner(); draw_way(s, true); return; }
    gfx_clip(LT - 6, LB + 6);
    for (int i = 0; i < n; i++) {
        float y = LT + pad + i * ROWH + ROWH / 2.0f - sy;
        if (y < LT - 40 || y > LB + 40) continue;
        float a = clamp01(fminf(y - LT + 14, LB + 14 - y) / 34);
        if (a < 0.02f) continue;
        row_t r;
        rows(s, i, &r);
        if (s->press == i) gfx_box(LX - 16, y - 27, LR - LX + 32, 54, 14, mix(RGB(27, 27, 29), a));
        float right = LR, lx = s->k == S_WIFI ? LX + 12 : r.play ? LX + 28 : LX;
        uint16_t ink = mix(INK, a), dim = mix(DIM, a), red = mix(RED, a);
        if (r.play) gfx_tri(LX, y - 9, LX + 14, y, LX, y + 9, dim);
        if (r.toggle >= 0) { gfx_box(LR - 58, y - 16, 58, 32, 16, r.toggle ? red : mix(RGB(51, 51, 51), a)); gfx_disc(LR - 29 + (r.toggle ? 13 : -13), y, 12, ink); right -= 72; }
        else if (r.bars >= 0) {
            for (int b = 0; b < 4; b++) gfx_box(LR - 26 + b * 7, y + 3 - b * 4, 5, 6 + b * 4, 0, b < r.bars ? ink : mix(FAINT, a));
            if (r.lock) icon(I_LOCK, LR - 46, y, 0.9f, dim, 0);
            right -= 66;
            if (r.on) gfx_disc(LX - 4, y, 5, red);
        } else if (r.more) { icon(I_MORE, LR - 8, y, 0.8f, dim, 0); right -= 24; }
        else if (r.on) { icon(I_CHECK, LR - 12, y, 1, red, 0); right -= 34; }
        if (r.right[0]) right -= fit(r.right, right, y, fmaxf(150, right - lx - 12 - gfx_text_width(500, 36, r.label)), 26, dim, 500, RIGHT) + 12;
        bool strong = r.on || r.toggle >= 0 || r.more || r.bars >= 0 || r.right[0];
        fit(r.label, lx, y, right - lx, 36, r.red ? red : strong ? ink : mix(RGB(181, 177, 169), a), r.on ? 700 : 500, LEFT);
    }
    gfx_clip(0, SCR);
    if (mx > 0) {  // where you are in the list, along the right edge
        float f = clamp01(sy / mx), a0 = 0.25f - 0.0668f + f * 0.0891f, a1 = a0 + 0.0446f;
        gfx_arc(C, C, 226, 5, 0.1832f, 0.3168f, TRACK);
        gfx_arc(C, C, 226, 5, a0, a1, DIM);
    }
    draw_way(s, false);
}
static const char *value(int k, char *b, int cap) {
    static const uint8_t NI[3] = {M_dimmed, M_dark, M_never}, SP[3] = {M_calm, M_normal, M_fast};
    b[0] = 0;
    switch (k) {
    case S_SHOW: return ui_text(PAGE_TEXT[s_page]);
    case S_FAV: return SET.fav[0] ? SET.fav : ui_text(M_nobody);
    case S_WIFI: return sys_online() ? sys_ssid() : ui_text(M_noNet);
    case S_DIAL: snprintf(b, cap, "%d %%", SET.bright); return b;
    case S_LANG: return ui_text(T_name);
    case S_NIGHT: return ui_text(NI[SET.night]);
    case S_TIME: ui_time(b, cap, s_now / 1000); return b;
    case S_PAGES: snprintf(b, cap, "%d / 4", __builtin_popcount(SET.pages)); return b;
    case S_REPLAY: return ui_text(SP[SET.speed]);
    case S_SOURCE: return SET.source == SRC_AUTO ? ui_text(M_auto) : SET.source == SRC_JOLPICA ? "Jolpica" : "OpenF1";
    case S_DEVICE: { upd_t u = sys_update(NULL, NULL); return u == UPD_NEW || u == UPD_READY ? update_text(b, cap) : VERSION; }
    }
    return b;
}
static void draw_menu(float k60) {
    if (!D.on) { s_pos += (s_goal - s_pos) * fminf(1, 0.18f * k60); if (fabsf(s_goal - s_pos) < 0.002f) s_pos = s_goal; }
    fit(ui_text(M_settings), C, 78, 250, 26, DIM, 500, CENTER);
    int near = (int)roundf(s_pos);
    static const int8_t O2[7] = {-3, 3, -2, 2, -1, 1, 0};
    for (int q = 0; q < 7; q++) {
        int i = near + O2[q], k = ITEM[wrap(i)];
        float d = i - s_pos, ad = fabsf(d), far = fmaxf(0, ad - 1);
        if (ad > 2.6f) continue;
        float big = clamp01(1 - ad), x = C + (d < 0 ? -1 : 1) * (fminf(ad, 1) * 116 + far * 82), r = 34 + 20 * big - far * 8, a = clamp01(1.05f - far * 0.62f) * (0.6f + 0.4f * big);
        uint16_t bg = mix(k == S_OFF ? RGB(42, 13, 11) : RGB((int)lerp(25, 44, big), (int)lerp(25, 44, big), (int)lerp(27, 47, big)), a);
        gfx_disc(x, 190, r, bg);
        icon(k, x, 190, r / 34 * 1.05f, mix(k == S_OFF ? RED : INK, a), bg);
        if (k == S_DEVICE && (sys_update(NULL, NULL) == UPD_NEW || sys_update(NULL, NULL) == UPD_READY)) gfx_disc(x + r * 0.72f, 190 - r * 0.72f, 7, mix(RED, a));  // something new
    }
    char b[40];
    gfx_alpha(clamp01(1 - fabsf(s_pos - near) * 2.4f));
    fit(ui_text(ITEM_TEXT[wrap(near)]), C, 284, 330, 36, INK, 700, CENTER);
    fit(value(ITEM[wrap(near)], b, sizeof b), C, 326, 300, 26, DIM, 500, CENTER);
    gfx_alpha(1);
    pill(ui_text(PAGE_TEXT[s_page]), I_BACK, 410, false);
}
// Brightness: a dial on the edge, takes effect while you turn it
static void draw_dial(void) {
    char b[16];
    float f = (SET.bright - 5) / 95.0f, e = -0.375f + 0.75f * f, x, y;
#define END(t) x = C + sinf((t) * 6.2831853f) * 200, y = C - cosf((t) * 6.2831853f) * 200
    gfx_arc(C, C, 200, 16, -0.375f, 0.375f, TRACK);
    END(0.375f); gfx_disc(x, y, 8, TRACK);
    gfx_arc(C, C, 200, 16, -0.375f, e, INK);
    END(-0.375f); gfx_disc(x, y, 8, INK);
    END(e); gfx_disc(x, y, 19, INK); gfx_disc(x, y, 8, RED);
    icon(S_DIAL, C, 130, 1.3f, INK, 0);
    snprintf(b, sizeof b, "%d %%", SET.bright);
    gfx_text(700, 60, C, 220, CENTER, b, INK);
    fit(ui_text(M_bright), C, 276, 300, 26, DIM, 500, CENTER);
    for (int i = 0; i < 2; i++) { gfx_disc(i ? 362 : 118, 220, 30, GREY); gfx_text(700, 36, i ? 362 : 118, 220, CENTER, i ? "+" : "–", INK); }
    pill(ui_text(M_done), I_CHECK, 410, false);
}
static void dial_to(int x, int y) {
    float a = atan2f(y - C, x - C) / 6.2831853f - 0.375f;  // turns from the left end of the dial
    while (a < 0) a += 1;
    if (a > 0.875f) a = 0;
    SET.bright = (uint8_t)(roundf((5 + 95 * clamp01(a / 0.75f)) / 5) * 5);
}
static void draw_ask(const scr_t *s) {
    fit(ui_text(s->arg ? M_wifi : M_reset), C, 90, 250, 26, DIM, 500, CENTER);
    fit(s->arg ? s->net : ui_text(M_resetQ), C, 176, 340, 36, INK, 700, CENTER);
    pill(ui_text(s->arg ? M_forget : M_reset), I_CROSS, 266, true);
    pill(ui_text(M_cancel), I_BACK, 410, false);
}
static void draw_join(scr_t *s) {
    join_t j = sys_join_state();
    if (j == JOIN_BUSY) {
        spinner();
        icon(S_WIFI, C, 150, 1.7f, INK, 0);
        fit(ui_text(M_connecting), C, 236, 330, 36, INK, 700, CENTER);
    } else {
        if (!s->arg) { s->arg = 1; s->at = s_up; }
        bool good = j == JOIN_OK;
        gfx_arc(C, C, 228, 5, 0, in_out(clamp01((s_up - s->at) / 600.0f)), good ? GRN : RED);
        icon(good ? I_CHECK : I_CROSS, C, 146, 2.4f, good ? GRN : RED, 0);
        fit(ui_text(good ? M_connected : j == JOIN_BAD ? M_wrong : M_noNet), C, 236, 340, 36, INK, 700, CENTER);
    }
    fit(s->net, C, 282, 320, 26, DIM, 500, CENTER);
    pill(ui_text(j == JOIN_BUSY ? M_cancel : j == JOIN_OK ? M_done : M_again), j == JOIN_OK ? I_CHECK : I_BACK, 410, false);
}

// ---------- keyboard, shaped for the circle: the widest row sits in the middle of the screen
static const float KY[4] = {212, 269, 326, 384};
#define KH 50.0f
static keycap_t s_keys[40];
static int s_nkeys;
static void put(const keycap_t *l, int n, float y, float w) {
    float sum = 0;
    for (int i = 0; i < n; i++) sum += l[i].w;
    float x = C - sum * w / 2;
    for (int i = 0; i < n; i++) { keycap_t k = l[i]; float kw = k.w * w; k.x = x + kw / 2; k.y = y; k.w = kw - 4; x += kw; if (s_nkeys < 40) s_keys[s_nkeys++] = k; }
}
static int letters(const scr_t *s, const char *p, keycap_t *l) {
    int n = 0;
    while (*p && n < 14) {
        keycap_t k = {.f = K_CHAR, .w = 1};
        int m = 0;
        do k.c[m++] = *p++; while (m < 3 && ((unsigned char)*p & 0xC0) == 0x80);
        if (s->up && !s->layer && k.c[0] >= 'a' && k.c[0] <= 'z') k.c[0] -= 32;
        l[n++] = k;
    }
    return n;
}
static void lay_keys(const scr_t *s) {
    static const char *const KB[5][3] = {
        {"qwertyuiop", "asdfghjkl", "zxcvbnm"}, {"qwertzuiop", "asdfghjkl", "yxcvbnm"}, {"azertyuiop", "qsdfghjklm", "wxcvbn"},
        {"1234567890", "-/:;()&@\"", ".,?!'#+"}, {"[]{}%^*=_~", "\\|<>$€£§°", "`´¨¿¡·"}};
    const char *const *r = KB[s->layer ? 2 + s->layer : SET.lang == L_de ? 1 : SET.lang == L_fr ? 2 : 0];
    keycap_t l[16];
    s_nkeys = 0;
    put(l, letters(s, r[0], l), KY[0], 45.5f);
    int n = letters(s, r[1], l);
    put(l, n, KY[1], n > 9 ? 44 : 48);
    n = letters(s, r[2], l + 1);
    l[0] = (keycap_t){.f = s->layer ? K_SYM : K_SHIFT, .w = 1.25f};
    l[n + 1] = (keycap_t){.f = K_DEL, .w = 1.25f};
    put(l, n + 2, KY[2], 42);
    put((keycap_t[]){{.f = K_NUM, .w = 1.5f}, {.f = K_SPACE, .w = 2.9f}, {.f = K_OK, .w = 1.7f}}, 3, KY[3], 48);
}
static bool kb_ready(const scr_t *s) { return strlen(s->text) >= (s->pass ? 8 : 1); }
static void draw_kb(scr_t *s) {
    lay_keys(s);
    fit(s->net[0] ? s->net : ui_text(M_netName), C, 52, 210, 26, DIM, 500, CENTER);
    gfx_disc(80, 122, 27, GREY); icon(I_BACK, 78, 122, 1, INK, 0);
    gfx_box(116, 95, s->pass ? 248 : 292, 54, 14, DARK);
    if (s->pass) { gfx_disc(400, 122, 27, GREY); icon(I_EYE, 400, 122, 0.95f, s->hide ? DIM : INK, 0); }
    float max = s->pass ? 216 : 260, w = 0;
    if (!s->text[0]) fit(ui_text(s->pass ? M_password : M_netName), 132, 122, max, 26, DIM, 500, LEFT);
    else {
        if (s->hide) {
            int n = 0;
            for (const char *p = s->text; *p; p++) n += ((unsigned char)*p & 0xC0) != 0x80;
            if (n > 14) n = 14;
            for (int i = 0; i < n; i++) gfx_disc(138 + i * 15, 122, 4.5f, INK);
            w = n * 15;
        } else {
            const char *t = s->text;
            while ((w = gfx_text_width(500, 36, t)) > max && t[1]) do t++; while (((unsigned char)*t & 0xC0) == 0x80);  // the end stays visible
            gfx_text(500, 36, 132, 122, LEFT, t, INK);
        }
        if (s_up % 1000 < 550) gfx_box(135 + w, 104, 3, 36, 0, RED);
    }
    bool ready = kb_ready(s);
    for (int i = 0; i < s_nkeys; i++) {
        const keycap_t *k = &s_keys[i];
        bool hot = s->key.f == k->f && !strcmp(s->key.c, k->c);
        gfx_box(k->x - k->w / 2, k->y - KH / 2, k->w, KH, 9, k->f == K_OK ? ready ? RED : RGB(42, 20, 18) : hot ? RGB(90, 88, 83) : k->f != K_CHAR ? DARK : RGB(44, 44, 47));
        switch (k->f) {
        case K_CHAR: gfx_text(500, 36, k->x, k->y, CENTER, k->c, INK); break;
        case K_DEL: icon(I_DEL, k->x, k->y, 0.95f, INK, 0); break;
        case K_SHIFT: icon(I_SHIFT, k->x, k->y, 1, s->up ? RED : INK, 0); if (s->up == 2) gfx_box(k->x - 8, k->y + 15, 16, 3, 0, RED); break;
        case K_NUM: gfx_text(500, 26, k->x, k->y, CENTER, s->layer ? "abc" : "123", INK); break;
        case K_SYM: gfx_text(500, 26, k->x, k->y, CENTER, s->layer == 2 ? "123" : "#+=", INK); break;
        case K_OK: icon(I_CHECK, k->x, k->y, 1.15f, ready ? INK : DIM, 0); break;
        case K_SPACE: gfx_box(k->x - 22, k->y + 6, 44, 3, 0, DIM); break;
        }
    }
    if (s->key.f == K_CHAR) {  // the key under the finger, large and above it
        float x = fminf(424, fmaxf(56, s->key.x)), y = s->key.y - 66;
        gfx_disc(x, y, 34, INK);
        gfx_text(700, 60, x, y, CENTER, s->key.c, 0);
    }
}
static keycap_t key_at(const scr_t *s, int x, int y) {
    keycap_t b = {0};
    float bd = 1600;
    lay_keys(s);
    if (y < KY[0] - 34 || y > KY[3] + 40) return b;
    for (int i = 0; i < s_nkeys; i++) {
        float dx = fmaxf(0, fabsf(x - s_keys[i].x) - s_keys[i].w / 2), dy = (y - s_keys[i].y) * 1.02f, d = dx * dx + dy * dy;
        if (d < bd) { bd = d; b = s_keys[i]; }
    }
    return b;
}
static void type(scr_t *s, const keycap_t *k) {
    size_t n = strlen(s->text), max = s->pass ? 63 : 32;
    const char *c = k->f == K_SPACE ? " " : k->c;
    switch (k->f) {
    case K_CHAR: case K_SPACE: if (n + strlen(c) <= max) { strcpy(s->text + n, c); if (k->f == K_CHAR && s->up == 1) s->up = 0; } break;
    case K_DEL: if (n) { do n--; while (n && ((unsigned char)s->text[n] & 0xC0) == 0x80); s->text[n] = 0; } break;
    case K_SHIFT: s->up = s->up == 1 && s_up - s->up_at < 400 ? 2 : s->up ? 0 : 1; s->up_at = s_up; break;
    case K_NUM: s->layer = s->layer ? 0 : 1; s->up = 0; break;
    case K_SYM: s->layer = s->layer == 2 ? 1 : 2; break;
    case K_OK:
        if (!kb_ready(s)) break;
        if (s->pass) join(s->net, s->text);
        else { char name[33]; snprintf(name, sizeof name, "%.32s", s->text); s_n--; keyboard(name, true); }
        break;
    }
}

// ---------- the finger
static void finger_down(int x, int y) {
    scr_t *s = top();
    memset(&D, 0, sizeof D);
    D.on = true; D.x = D.lx = x; D.y = D.ly = y; D.p0 = s_pos;
    s->v = 0;
    if (s->k == S_KB) { s->key = key_at(s, x, y); s->key_at = s_up; s->rep = false; }
    if (s->k == S_DIAL && hypotf(x - C, y - C) > 160 && y < 380) { D.dial = true; dial_to(x, y); }
    if (is_list(s)) s->press = row_at(s, y);
}
static void finger_move(int x, int y, float k60) {
    scr_t *s = top();
    if (s->k == S_KB) {
        if (s->key.f || y > KY[0] - 30) { keycap_t k = key_at(s, x, y); if (k.f != s->key.f || strcmp(k.c, s->key.c)) { s->key = k; s->key_at = s_up; } }
        else if (hypotf(x - D.x, y - D.y) > 40) D.axis = 'x';
        return;
    }
    if (D.dial) { dial_to(x, y); return; }
    int dx = abs(x - D.x), dy = abs(y - D.y);
    if (!D.axis && dx * dx + dy * dy > 144) { D.axis = dx > dy ? 'x' : 'y'; s->press = -1; }
    if (s->k == S_MENU && D.axis == 'x') s_pos = D.p0 - (x - D.x) / 116.0f;
    // a little inertia in the speed, because the touch chip reports in steps
    if (is_list(s) && D.axis == 'y') { s->y -= y - D.ly; s->v = lerp(s->v, (D.ly - y) / fmaxf(k60, 0.3f), 0.4f); }
    D.v = lerp(D.v, (x - D.lx) / fmaxf(k60, 0.3f), 0.4f);
    D.lx = x; D.ly = y;
}
static void finger_up(void) {
    scr_t *s = top();
    int x = D.lx, y = D.ly, dx = x - D.x, dy = y - D.y;
    bool still = !D.axis;
    D.on = false;
    if (s->k == S_KB) {
        keycap_t k = s->key;
        memset(&s->key, 0, sizeof s->key);
        if (k.f) { if (!s->rep) type(s, &k); return; }
        if (still && hypotf(D.x - 80, D.y - 122) < 44) back();
        else if (still && s->pass && hypotf(D.x - 400, D.y - 122) < 44) s->hide = !s->hide;
        return;
    }
    if (D.dial) return;
    int press = s->press;
    s->press = -1;
    if (s->k == S_MENU) {
        if (D.axis == 'x') { s_goal = roundf(s_pos - (abs(dx) > 30 ? (dx > 0 ? 0.3f : -0.3f) : 0) - fmaxf(-1, fminf(1, D.v / 25))); return; }
        if (D.axis == 'y') { if (dy < -40) s_result = MENU_CLOSED; return; }
        if (on_pill(x, y, 410)) { s_result = MENU_CLOSED; return; }
        if (y > 110 && y < 350) {
            int side = x < 240 ? -1 : 1, o = abs(x - 240) < 66 || y > 262 ? 0 : abs(x - 240) < 160 ? side : 2 * side, near = (int)roundf(s_pos);
            if (o) s_goal = near + o;
            else { s_goal = near; int k = ITEM[wrap(near)]; if (k == S_OFF) s_result = MENU_OFF; else push(k, 0); }
        }
        return;
    }
    if (D.axis == 'x' && dx > 60) { if (s->k == S_JOIN && sys_join_state() != JOIN_OK) sys_join_cancel(); back(); return; }  // swipe right: one step back, everywhere
    if (D.axis) return;
    if (s->k == S_JOIN) {
        if (!on_pill(x, y, 410)) return;
        if (sys_join_state() == JOIN_OK) { if (s_setup) setup_step(3); else { s_n = 1; s_at = s_up; } } else { sys_join_cancel(); back(); }
        return;
    }
    if (s->k == S_ASK && on_pill(x, y, 266)) { if (s->arg) { sys_forget(); back(); } else sys_reset(); return; }
    if (s->k == S_DIAL && abs(y - 220) < 42 && abs(abs(x - 240) - 122) < 42) { int b = SET.bright + (x < 240 ? -5 : 5); SET.bright = b < 5 ? 5 : b > 100 ? 100 : b; return; }
    if (on_pill(x, y, 410)) { forward(s); return; }
    if (s->k == S_WIFI && y < 102 && rows(s, 0, NULL)) { s->y = 0; s_at = s_up; sys_scan(); return; }
    if (is_list(s) && press >= 0) tap(s, press);
}

void menu_open(int64_t up, int page) {
    s_up = s_touch = up;
    s_page = page;
    s_n = 0;
    s_pos = roundf(s_pos); s_goal = s_pos;
    memset(&D, 0, sizeof D);
    s_setup = 0;
    push(S_MENU, 0);
}
void menu_setup(int64_t up) { menu_open(up, P_COUNT); setup_step(1); }
void menu_home(void) { s_pos = s_goal = 0; }
float menu_fade(int64_t up) { return in_out(clamp01((up - s_at) / 240.0f)); }
const char *race_place(const char *race, char *out, int cap) {
    snprintf(out, cap, "%s", race);
    char *gp = strstr(out, " Grand Prix");
    if (gp && !strncmp(gp, " Grand Prix in ", 15)) memmove(out, gp + 15, strlen(gp + 15) + 1);  // moved to another place
    else if (gp) *gp = 0;
    // the official names are often adjectives; a place reads better
    static const char *const P[][2] = {{"Australian", "Australia"}, {"Chinese", "China"}, {"Japanese", "Japan"}, {"Saudi Arabian", "Saudi Arabia"}, {"Canadian", "Canada"}, {"Austrian", "Austria"}, {"British", "Great Britain"},
        {"Belgian", "Belgium"}, {"Hungarian", "Hungary"}, {"Dutch", "Netherlands"}, {"Italian", "Italy"}, {"Spanish", "Spain"}, {"United States", "Austin"}, {"Brazilian", "Brazil"}, {"Turkish", "Turkey"}, {"Portuguese", "Portugal"}, {"French", "France"}, {"German", "Germany"}};
    for (unsigned i = 0; i < sizeof P / sizeof *P; i++) if (!strcmp(out, P[i][0])) snprintf(out, cap, "%s", P[i][1]);
    return out;
}
menu_t menu_frame(int64_t up, int64_t now, float dt, touch_t t, const race_t *r, const season_t *y, int *page, int *race) {
    float k60 = dt * 0.06f;
    s_up = up; s_now = now; R = r; Y = y; s_race = *race;
    s_result = MENU_OPEN;
    if (t.down) {
        s_touch = up;
        if (!D.on) finger_down(t.x, t.y); else finger_move(t.x, t.y, k60);
    } else if (D.on) finger_up();
    scr_t *s = top();
    if (s_setup || (s->k == S_JOIN && sys_join_state() == JOIN_BUSY)) s_touch = up;
    if (!D.on && up - s_touch > (s->k == S_KB ? 180000 : 60000)) s_result = MENU_CLOSED;  // closes by itself
    if (s->k == S_KB && s->key.f == K_DEL && up - s->key_at > 450) { type(s, &s->key); s->key_at += 80; s->rep = true; }
    *page = s_page;
    *race = s_race;
    if (s_result != MENU_OPEN) return s_result;
    if (s->k == S_MENU) draw_menu(k60);
    else if (s->k == S_DIAL) draw_dial();
    else if (s->k == S_ASK) draw_ask(s);
    else if (s->k == S_JOIN) draw_join(s);
    else if (s->k == S_KB) draw_kb(s);
    else draw_list(s, k60);
    return MENU_OPEN;
}
