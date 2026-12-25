#include "ui.h"
#include <stdarg.h>
#include "race.h"
#include "texts.h"
#include "tz.h"
#include "zones.h"
#include "menu.h"

set_t SET;
float ui_safe = 196;
int ui_cut;
char ui_cut_last[64];
const int SCALE[5] = {26, 26, 36, 60, 140};  // 26 is the smallest that reads well from a desk
#define NZONES ((int)(sizeof ZONES / sizeof *ZONES))

void set_defaults(set_t *s) {
    memset(s, 0, sizeof *s);
    s->version = SET_VERSION; s->lang = L_en; s->h24 = 1; s->bright = 85; s->night = NIGHT_DIM; s->from = 22; s->to = 7;
    s->pages = 15; s->freq = FREQ_NORMAL; s->speed = SPEED_NORMAL; s->auto_update = 1;
    strcpy(s->tz, "Europe/Zurich");
}
void set_check(set_t *s) {
    set_t d;
    set_defaults(&d);
    if (s->version != SET_VERSION) { *s = d; return; }
    s->fav[4] = s->tz[31] = 0;
    if (s->lang >= L_COUNT) s->lang = d.lang;
    if (s->bright < 5 || s->bright > 100) s->bright = d.bright;
    if (s->night > NIGHT_NONE) s->night = d.night;
    if (s->from > 23) s->from = d.from;
    if (s->to > 23) s->to = d.to;
    if (!(s->pages &= 15)) s->pages = 15;
    if (s->freq > FREQ_TAP) s->freq = d.freq;
    if (s->speed > SPEED_FAST) s->speed = d.speed;
    if (s->source > SRC_OPENF1) s->source = d.source;
    if (zone_find(s->tz) < 0) strcpy(s->tz, d.tz);
}
bool race_on(const race_ref_t *r) { return SET.season != r->y || !(SET.hide >> (r->round & 31) & 1); }
void race_switch(const race_ref_t *r, bool on) {
    if (SET.season != r->y) { SET.season = (uint16_t)r->y; SET.hide = 0; }  // a new season starts with all races
    if (on) SET.hide &= ~(1u << (r->round & 31)); else SET.hide |= 1u << (r->round & 31);
}
const char *ui_text(int key) { return TEXT[SET.lang][key]; }
const char *tf(char *b, int cap, int key, const char *spec, ...) {
    char v[6][24], id[6];
    int n = 0, o = 0;
    va_list ap;
    va_start(ap, spec);
    for (; spec[0] && spec[1] && n < 6; spec += 2, n++) {
        id[n] = spec[0];
        if (spec[1] == 's') snprintf(v[n], sizeof v[n], "%s", va_arg(ap, const char *));
        else snprintf(v[n], sizeof v[n], spec[1] == '2' ? "%02d" : "%d", va_arg(ap, int));
    }
    va_end(ap);
    for (const char *s = TEXT[SET.lang][key]; *s && o < cap - 1;) {
        int k = n;
        if (s[0] == '{' && s[1] && s[2] == '}') for (k = 0; k < n && id[k] != s[1]; k++) {}
        if (k == n) { b[o++] = *s++; continue; }
        for (const char *p = v[k]; *p && o < cap - 1;) b[o++] = *p++;
        s += 3;
    }
    b[o] = 0;
    return b;
}

// ---------- text that knows the round screen: steps down in size, then breaks into two lines, then shortens
static float room(float x, float y, align_t al) {
    float dy = y - C;
    if (fabsf(dy) >= ui_safe) return 0;
    float h = sqrtf(ui_safe * ui_safe - dy * dy);
    return al == LEFT ? C + h - x : al == RIGHT ? x - (C - h) : 2 * (h - fabsf(x - C));
}
static void shorten(char *a, int cap, const char *s, int w, int size, float max) {
    snprintf(a, cap - 3, "%s", s);
    int n = (int)strlen(a);
    while (n > 1) {
        do n--; while (n > 1 && ((unsigned char)a[n] & 0xC0) == 0x80);
        strcpy(a + n, "…");
        if (gfx_text_width(w, size, a) <= max) break;
    }
    ui_cut++;
    snprintf(ui_cut_last, sizeof ui_cut_last, "%.60s", s);
}
static bool strchr_utf(const char *set, const char *c) {  // is the character at c, three bytes long, one of these?
    for (; *set; set += 3) if (!strncmp(set, c, 3)) return true;
    return false;
}
void txt(const char *s, float x, float y, int step, uint16_t col, int w, align_t al) {
    float max = hypotf(x - C, y - C) < ui_safe ? room(x, y, al) : 1e9f;
    if (gfx_text_width(w, SCALE[step], s) <= max) { gfx_text(w, SCALE[step], x, y, al, s, col); return; }
    if (step > 0 && gfx_text_width(w, SCALE[step - 1], s) <= max) { gfx_text(w, SCALE[step - 1], x, y, al, s, col); return; }
    if (step > 0) step--;
    char a[64], best[64] = "";
    int bestd = 999, cut = 0, n = (int)strlen(s), size = SCALE[step];
    for (int i = 1; i < n - 1 && i < 60; i++) {
        // Japanese and Chinese have no spaces: there a line may end between two characters, but not before a small one or a mark
        bool cjk = ((unsigned char)s[i] & 0xC0) != 0x80 && (unsigned char)s[i] >= 0xE3 && (unsigned char)s[i - 1] >= 0x80 && !strchr_utf("ーっゃゅょッャュョァィェォ：？、。", s + i) && SET.lang != L_ar;
        if (s[i] != ' ' && !cjk) continue;
        int e = i, next = cjk ? i : i + 1;
        if (s[e - 1] == ',') e--;
        if (e > 2 && !memcmp(s + e - 2, "·", 2)) e -= 3;  // no dot at the end of the first line
        memcpy(a, s, e); a[e] = 0;
        float m = fminf(room(x, y - size * 0.55f, al), room(x, y + size * 0.55f, al));
        int d = i > n - i ? 2 * i - n : n - 2 * i;
        if (d < bestd && gfx_text_width(w, size, a) <= m && gfx_text_width(w, size, s + next) <= m) { bestd = d; cut = next; strcpy(best, a); }
    }
    if (cut && SET.lang == L_ar) {  // words stand as they are seen, so what is read first is on the right: it goes on the first line
        gfx_text(w, size, x, y - size * 0.55f, al, s + cut, col); gfx_text(w, size, x, y + size * 0.55f, al, best, col); return;
    }
    if (cut) { gfx_text(w, size, x, y - size * 0.55f, al, best, col); gfx_text(w, size, x, y + size * 0.55f, al, s + cut, col); return; }
    while (step > 0 && gfx_text_width(w, SCALE[step], s) > max) step--;
    if (gfx_text_width(w, SCALE[step], s) > max) { shorten(a, sizeof a, s, w, SCALE[step], max); s = a; }
    gfx_text(w, SCALE[step], x, y, al, s, col);
}
void mid(const char *s, float y, int step, uint16_t col, int w) { txt(s, C, y, step, col, w, CENTER); }
float fit(const char *s, float x, float y, float max, int size, uint16_t col, int w, align_t al) {
    char a[64];
    if (size == 36 && gfx_text_width(w, 36, s) > max) size = 26;
    if (gfx_text_width(w, size, s) > max) { shorten(a, sizeof a, s, w, size, max); s = a; }
    gfx_text(w, size, x, y, al, s, col);
    return gfx_text_width(w, size, s);
}
uint16_t mix(uint16_t c, float a) {
    int k = (int)(clamp01(a) * 32 + 0.5f);
    return (uint16_t)(((c >> 11) * k >> 5) << 11 | ((c >> 5 & 63) * k >> 5) << 5 | ((c & 31) * k >> 5));
}

// ---------- time
int zone_count(void) { return NZONES; }
const char *zone_name(int i) { return ZONES[i].name; }
const char *zone_rule(int i) { return ZONES[i].rule; }
int zone_find(const char *name) {
    for (int i = 0; i < NZONES; i++) if (!strcmp(ZONES[i].name, name)) return i;
    return -1;
}
const char *ui_rule(void) {
    static char cached[32];
    static const char *r = "UTC0";
    if (strcmp(cached, SET.tz)) { int i = zone_find(SET.tz); strcpy(cached, SET.tz); r = i < 0 ? "UTC0" : ZONES[i].rule; }
    return r;
}
void ui_time(char *b, int cap, int64_t utc) {
    civil_t t = tz_civil(utc + tz_offset(ui_rule(), utc));
    if (SET.h24) snprintf(b, cap, "%02d:%02d", t.hh, t.mm);
    else snprintf(b, cap, "%d:%02d %s", (t.hh + 11) % 12 + 1, t.mm, t.hh < 12 ? "AM" : "PM");
}
void ui_date(char *b, int cap, int y, int m, int d) {
    char sep = SET.lang == L_de || SET.lang == L_pl || SET.lang == L_tr ? '.' : SET.lang == L_nl ? '-' : '/';
    if (SET.lang == L_ja || SET.lang == L_zh) { snprintf(b, cap, "%04d/%02d/%02d", y, m, d); return; }
    snprintf(b, cap, "%02d%c%02d%c%04d", d, sep, m, sep, y);
}
