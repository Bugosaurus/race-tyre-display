// Runs on a PC: draws every page, checks partial repainting against a full repaint, and feeds broken files to the reader.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../main/app.h"
#include "../main/gfx.h"
#include "../main/menu.h"
#include "../main/sys.h"
#include "../main/texts.h"
#include "../main/tz.h"
#include "../main/ui.h"
#define N (SCR * SCR)
static uint16_t fb[2][N], ref[N];
static race_t race;
static season_t season;
static int64_t up = 1000, now;
static int fr;
static long px, maxpx;

// ---------- plays the part of the device
static const net_t NETS[] = {{"Home", 4, true}, {"Workshop 2.4", 3, true}, {"Café Zürich", 2, false}, {"Guest", 2, false}, {"Neighbour with a very long name!", 1, true}};
static int nnets = 5;
static upd_t upd;
static int checks, installs;
upd_t sys_update(int *p, const char **v) { if (p) *p = 42; if (v) *v = "0.4"; return upd; }
void sys_update_check(void) { checks++; upd = UPD_SEARCH; }
void sys_update_install(void) { installs++; upd = UPD_LOAD; }
static int64_t scan_at, join_at;
static char want[33], have[33] = "Home", typed[64];
static int saves, restarts, resets;
static bool clock_ok = true;
static set_t stored;
void sys_scan(void) { scan_at = up + 1500; }
int sys_nets(const net_t **l) { *l = NETS; return up < scan_at ? -1 : nnets; }
void sys_join(const char *s, const char *p) { snprintf(want, sizeof want, "%s", s); snprintf(typed, sizeof typed, "%s", p); join_at = up + 2000; }
join_t sys_join_state(void) { if (up < join_at) return JOIN_BUSY; if (!strcmp(typed, "00000000")) return JOIN_BAD; strcpy(have, want); return JOIN_OK; }
void sys_join_cancel(void) {}
void sys_forget(void) { have[0] = 0; }
const char *sys_ssid(void) { return have; }
bool sys_online(void) { return have[0]; }
void sys_ntp(void) {}
ntp_t sys_ntp_state(void) { return have[0] ? NTP_OK : NTP_NONE; }
bool sys_clock_ok(void) { return clock_ok; }
void sys_save(const struct set *s) { stored = *s; saves++; }
static int64_t data_at;
int64_t sys_data_at(void) { return data_at; }
static int data_checks;
bool sys_data_busy(void) { return false; }
void sys_data_check(void) { data_checks++; }
void sys_restart(void) { restarts++; }
void sys_reset(void) { resets++; }

static char *load(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); assert(f);
    fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    char *b = malloc(*n + 1); assert(fread(b, 1, *n, f) == *n); b[*n] = 0; fclose(f);
    return b;
}
static float frame(touch_t t, bool check) {
    float l = app_frame(up, now, t);
    assert(gfx_count() < 256);
    int b = fr++ & 1, n = gfx_flush(b, fb[b]);
    px += n; if (n > maxpx) maxpx = n;
    if (check) {
        memcpy(ref, fb[b], sizeof ref);
        gfx_forget(); gfx_flush(b, fb[b]); gfx_flush(b ^ 1, fb[b ^ 1]);
        int bad = 0;
        for (int i = 0; i < N; i++) bad += ref[i] != fb[b][i];
        if (bad) { printf("frame %d at %lld ms: %d pixels differ\n", fr, (long long)up, bad); exit(1); }
    }
    up += 15; now += 15;
    return l;
}
static void save(const char *name) {
    char p[64]; snprintf(p, sizeof p, "%s.ppm", name);
    FILE *o = fopen(p, "wb"); fprintf(o, "P6 %d %d 255\n", SCR, SCR);
    uint16_t *q = fb[(fr - 1) & 1];
    for (int i = 0; i < N; i++) { fputc((q[i] >> 11) * 255 / 31, o); fputc((q[i] >> 5 & 63) * 255 / 63, o); fputc((q[i] & 31) * 255 / 31, o); }
    fclose(o);
}
static void run(int ms, int every) { for (int i = 0; i < ms / 15; i++) frame((touch_t){0}, every && i % every == 0); }
static void drag(int x0, int y0, int x1, int y1) { for (int i = 0; i <= 8; i++) frame((touch_t){true, x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8}, true); frame((touch_t){0}, true); }
static void stat(const char *n, int ms) { px = maxpx = 0; int f0 = fr; run(ms, 0); printf("%-10s %6ld pixels per frame, at most %ld\n", n, px / (fr - f0), maxpx); }
static void tap(int x, int y) { for (int i = 0; i < 5; i++) frame((touch_t){true, x, y}, true); frame((touch_t){0}, true); run(500, 4); }
static void pull(void) { drag(240, 60, 240, 300); run(500, 3); }
static void item(int i) {  // opens an entry of the icon row, counted from the current one
    for (; i > 0; i--) tap(356, 190);
    for (; i < 0; i++) tap(124, 190);
    run(600, 5);
    tap(240, 190);
}
static void type(const char *s) {  // finds the keys by trying the keyboard, small letters and digits only
    static const char *R[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') { tap(160, 384); tap(240 + (int)(((*s + 9 - '0') % 10 - 4.5f) * 45.5f), 212); tap(160, 384); continue; }
        for (int r = 0; r < 3; r++) { const char *p = strchr(R[r], *s); if (p) tap(240 + (int)((p - R[r] - (strlen(R[r]) - 1) / 2.0f) * (r == 0 ? 45.5f : r == 1 ? 48 : 42)), r == 0 ? 212 : r == 1 ? 269 : 326); }
    }
}
static void check_zones(void) {
    for (int i = 0; i < zone_count(); i++) {
        setenv("TZ", zone_rule(i), 1); tzset();
        for (int64_t t = 1798000000; t < 1798000000 + 6 * 31557600LL; t += 1800 * 7) {
            time_t tt = (time_t)t; struct tm l; localtime_r(&tt, &l);
            civil_t m = tz_civil(t + tz_offset(zone_rule(i), t));
            if (l.tm_hour != m.hh || l.tm_min != m.mm || l.tm_mday != m.d || l.tm_mon + 1 != m.m || l.tm_year + 1900 != m.y) { printf("%s at %lld is wrong\n", zone_name(i), (long long)t); exit(1); }
        }
    }
    printf("%d time zones agree with the C library\n", zone_count());
}
int main(int c, char **v) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    assert(c > 4);
    check_zones();
    set_defaults(&SET); SET.ready = 1;
    size_t n, jn, sn, mn;
    char *font = load(v[1], &n), *json = load(v[2], &jn), *text = load(v[3], &sn), *more = load(v[4], &mn);
    assert(season_index(&season, text, sn) > 0);
    printf("%d races, the last one is %s\n", season.n, season.r[season.n - 1].name);
    assert(gfx_init((uint8_t *)font, n) && gfx_more((uint8_t *)more, mn) && race_parse(&race, json, jn));
    assert(race.ncar == 22 && race.nev == 14 && race.nresult == 22 && race.nfinish == 19 && race.ntop == 25);
    now = days_from_civil(2026, 12, 24) * 86400000LL + 13 * 3600000LL;
    app_init(&race, &season, up);

    app_show(P_COUNT, up); run(1500, 7); save("count"); stat("count", 3000);
    app_show(P_PODIUM, up); run(3000, 7); save("podium"); run(9000, 3); save("result"); stat("result", 6000); run(20000, 9); save("result_last");
    app_show(P_WM, up); run(1200, 1); run(2000, 7); save("champion"); race.next.round = 2; run(100, 1); save("leader"); race.next.round = 1; run(12000, 3); save("table"); stat("table", 6000);
    app_show(P_REPLAY, up); run(2000, 5); save("lights"); run(4000, 1); save("start"); stat("replay", 20000);
    static const struct { float at; const char *n; } S[] = {{0.27f, "r27"}, {0.5f, "r50"}, {0.612f, "r61"}, {0.66f, "r66"}, {0.97f, "r97"}};
    for (int i = 0; i < 5; i++) { app_seek(S[i].at); run(6000, 3); save(S[i].n); }
    app_show(P_REPLAY, up); run(260000, 41); save("finish");

    // the last days before a race
    race_t r2 = race; r2.next.timed = true; r2.next.tentative = false; r2.next.at = days_from_civil(2027, 3, 14) * 86400 + 15 * 3600;
    app_init(&r2, &season, up); app_show(P_COUNT, up);
    static const struct { int64_t left; const char *n; } T[] = {{5 * 86400000LL - 4000000, "week"}, {9 * 3600000LL, "raceday"}, {754000, "hour"}, {290000, "min5"}, {170000, "min3"}, {30000, "min1"}, {-5000, "race"}, {-5 * 3600000LL, "over"}};
    for (int i = 0; i < 8; i++) { now = r2.next.at * 1000 - T[i].left; run(1500, 3); save(T[i].n); if (i == 6) stat("race day", 6000); }

    // the plan and the touch gestures
    now = days_from_civil(2026, 12, 24) * 86400000LL;
    app_init(&race, &season, up); run(200000, 53);
    app_init(&race, &season, up); run(1500, 0);
    drag(350, 240, 150, 240); run(4500, 5); save("swipe_replay");
    drag(350, 240, 150, 240); run(1500, 5); save("swipe_podium");
    drag(150, 240, 350, 240); drag(150, 240, 350, 240); run(1500, 5); save("swipe_count");
    app_show(P_REPLAY, up); strcpy(SET.fav, "HAM");
    static const struct { float at; const char *n, *f; } F[] = {{0.5f, "fav", "HAM"}, {0.5f, "fav_lead", "PIA"}, {0.5f, "fav_second", "NOR"}, {0.7f, "fav_out", "BOR"}, {0.97f, "fav_late", "RUS"}};
    for (int i = 0; i < 5; i++) { strcpy(SET.fav, F[i].f); app_seek(F[i].at); run(6000, 3); save(F[i].n); }
    SET.fav[0] = 0;

    // the menu, tapped through like a finger would
    app_init(&race, &season, up); run(1500, 0);
    pull(); save("menu");
    item(8); save("m_replay0"); tap(200, 180); save("m_races");
    tap(350, 194); tap(350, 254); save("m_races2"); assert(!race_on(&season.r[season.n - 1]) && !race_on(&season.r[season.n - 2]) && race_on(&season.r[0]));
    tap(350, 134); assert(!SET.hide); tap(350, 134); for (int k = 0; k < season.n; k++) assert(!race_on(&season.r[k]));
    save("m_races_none"); tap(350, 134); assert(!SET.hide);
    tap(200, 254); assert(app_page() == P_REPLAY && app_race() == season.n - 2); run(3000, 5); save("race_pick"); run(4000, 5); save("race_pick2");
    drag(350, 240, 150, 240); run(2000, 5); save("race_pick_result"); assert(app_page() == P_PODIUM && app_race() == season.n - 2);
    menu_home(); pull(); save("menu_race"); tap(240, 410); app_init(&race, &season, up); run(1500, 0); pull();
    item(1); save("m_fav"); tap(200, 194); assert(!strcmp(SET.fav, "ALB")); tap(200, 134); assert(!SET.fav[0]); tap(200, 254); tap(240, 410);
    save("menu_fav"); assert(!strcmp(SET.fav, "ALO")); SET.fav[0] = 0;
    tap(356, 190); run(600, 5); tap(240, 190); save("m_scan"); run(1500, 5); save("m_wifi");
    tap(270, 66); { const net_t *l; assert(sys_nets(&l) == -1); } save("m_rescan"); run(2000, 5); { const net_t *l; assert(sys_nets(&l) == nnets); }
    tap(200, 194); save("m_kb"); type("race12"); save("m_kb_text"); tap(320, 384); assert(!join_at); type("34"); tap(320, 384); assert(!strcmp(typed, "race1234") && !strcmp(want, "Workshop 2.4")); save("m_join"); run(3000, 5); save("m_joined");
    tap(240, 410); save("m_after"); assert(!strcmp(have, "Workshop 2.4"));
    tap(240, 190); run(1500, 5); tap(200, 134); type("00000000"); tap(320, 384); run(3000, 5); save("m_wrong"); tap(240, 410); tap(80, 122); save("m_back");
    tap(200, 194); save("m_forget"); tap(240, 266); assert(!have[0]); save("m_forgot"); tap(240, 410);
    item(1); save("m_bright"); tap(362, 220); assert(SET.bright == 90); drag(40, 240, 240, 38); assert(SET.bright > 45 && SET.bright < 60); tap(240, 410); SET.bright = 85;
    item(1); save("m_lang"); tap(200, 194); assert(SET.lang == L_de); tap(240, 410);
    item(1); save("m_night"); tap(200, 314); save("m_hour"); tap(240, 410); tap(240, 410);
    item(1); save("m_time"); tap(200, 134); save("m_region"); drag(240, 330, 240, 170); run(1200, 3); tap(200, 200); run(500, 1); save("m_city");
    { char was[32]; strcpy(was, SET.tz); tap(200, 200); printf("zone %s -> %s\n", was, SET.tz); strcpy(SET.tz, "Europe/Zurich"); }
    tap(240, 410); tap(240, 410); tap(240, 410);
    item(1); save("m_pages"); tap(300, 164); assert(SET.pages == 15 - 1); tap(300, 164); tap(240, 410);
    item(1); save("m_replay"); tap(200, 240); save("m_speed"); tap(240, 410); tap(240, 410);
    item(1); save("m_source"); tap(200, 330); assert(SET.source == SRC_OPENF1); tap(200, 150); assert(SET.source == SRC_OPENF1); SET.source = 0; data_at = now / 1000; run(100, 1); save("m_fetched"); data_at = 0; tap(240, 410);
    item(1); save("m_device"); tap(200, 150); save("m_software"); tap(200, 330); assert(checks == 1); save("m_search"); tap(200, 330); assert(checks == 1);
    upd = UPD_NEW; run(100, 1); save("m_new"); tap(200, 330); assert(installs == 1); save("m_load"); upd = UPD_READY; run(100, 1); save("m_ready"); tap(200, 270); assert(!SET.auto_update); tap(200, 270); assert(SET.auto_update);
    tap(200, 330); assert(restarts == 1); tap(240, 410); tap(240, 410); save("menu_new"); upd = UPD_CURRENT; tap(240, 190); tap(200, 330); save("m_reset"); tap(240, 266); assert(resets == 1); tap(240, 410); tap(240, 410);
    item(-10); save("m_show"); tap(200, 210); run(4000, 5); save("goto_replay");
    pull(); item(-1); assert(frame((touch_t){0}, true) == 0); tap(240, 240); run(1500, 3); save("awake");
    assert(saves > 0 && !memcmp(&stored, &SET, sizeof SET));

    // night: dimmed or dark, a touch wakes it, a guessed clock never does it
    now = days_from_civil(2026, 12, 24) * 86400000LL + 23 * 3600000LL;
    app_init(&race, &season, up); run(3000, 9); float dim = frame((touch_t){0}, true);
    assert(dim > 0.05f && dim < 0.3f); SET.night = NIGHT_DARK; assert(frame((touch_t){0}, true) == 0);
    tap(240, 240); run(1500, 9); assert(frame((touch_t){0}, true) > 0.5f); run(62000, 99); assert(frame((touch_t){0}, true) == 0);
    clock_ok = false; run(3000, 9); assert(frame((touch_t){0}, true) > 0.5f); clock_ok = true; SET.night = NIGHT_DIM;

    // races take turns: every one of them once, without those that are switched off, and only the new one right after a race
    now = days_from_civil(2026, 12, 24) * 86400000LL + 12 * 3600000LL;
    {
        app_init(&race, &season, up); run(200, 0);
        unsigned seen = 0;
        for (int d = 0; d < season.n; d++) { app_show(P_COUNT, up); run(100, 0); tap(240, 240); int q = app_race() < 0 ? season.n - 1 : app_race(); assert(!(seen >> q & 1)); seen |= 1u << q; }
        assert(seen == (1u << season.n) - 1);
        int same = app_race(); tap(240, 240); assert(app_race() == same);  // a tap on a replay starts the same one again
        for (int d = 0; d < season.n; d++) race_switch(&season.r[d], d == 1 || d == 3);
        for (int d = 0; d < 6; d++) { app_show(P_COUNT, up); run(100, 0); tap(240, 240); int q = app_race(); assert(q == 1 || q == 3); assert(d == 0 || q != same); same = q; }
        for (int d = 0; d < season.n; d++) race_switch(&season.r[d], false);
        app_show(P_COUNT, up); run(100, 0); tap(240, 240); assert(app_race() < 0);  // none: always the last one
        race_ref_t later = season.r[0]; later.y++; assert(race_on(&later)); race_switch(&later, false); assert(race_on(&season.r[0]) && !race_on(&later));
        SET.hide = 0;
        now = days_from_civil(2026, 12, 8) * 86400000LL + 43200000; app_init(&race, &season, up); run(200, 0); assert(app_page() == P_REPLAY && app_race() < 0);
        app_data(&race, &season, up); run(3000, 3); app_data(&r2, NULL, up); run(3000, 3);
        // by itself: the replay, then the result of the same race, later the last race again
        now = days_from_civil(2026, 12, 24) * 86400000LL + 8 * 3600000LL; app_init(&race, &season, up);
        int step = 0, q = -1;
        for (int i = 0; i < 2 * 3600 * 12 && step < 4; i++) {
            up += 85; now += 85; frame((touch_t){0}, false);
            int p = app_page();
            if (step == 0 && p == P_REPLAY) { q = app_race(); step = 1; }
            if (step == 1 && p != P_REPLAY) { assert(p == P_PODIUM && app_race() == q); step = 2; }
            if (step == 2 && p != P_PODIUM) step = 3;
            if (step == 3 && p == P_PODIUM) { assert(app_race() < 0); step = 4; }
        }
        assert(step == 4);
    }

    // an update that is ready waits for the night, and not while the finger was just there
    upd = UPD_READY; restarts = 0;
    now = days_from_civil(2026, 12, 24) * 86400000LL + 8 * 3600000LL; app_init(&race, &season, up); up += 700000; run(100, 0); assert(!restarts);
    now += 18 * 3600000LL; up += 100; frame((touch_t){true, 240, 240}, false); frame((touch_t){0}, false); run(100, 0); assert(!restarts);
    up += 700000; run(100, 0); assert(restarts == 1);
    SET.auto_update = 0; up += 700000; run(100, 0); assert(restarts == 1); SET.auto_update = 1; upd = UPD_NONE;

    // the plan: a replay by itself once an hour in a normal week, never on "only on tap"
    now = days_from_civil(2026, 12, 24) * 86400000LL + 8 * 3600000LL;
    for (int k = 0; k < 2; k++) {
        SET.freq = k ? FREQ_TAP : FREQ_NORMAL; app_init(&race, &season, up);
        int seen = 0; bool was = false;
        for (int i = 0; i < 3 * 3600 * 10; i++) { up += 85; now += 85; frame((touch_t){0}, false); bool is = app_page() == P_REPLAY; seen += is && !was; was = is; }
        printf("replays in 3 hours: %d\n", seen); assert(k ? !seen : seen == 2 || seen == 3);
    }
    SET.freq = FREQ_NORMAL;

    // every page and menu in every language: nothing may be cut off
    nnets = 4;
    int cuts = 0;
    for (int l = 0; l < L_COUNT; l++) {
        SET.lang = l; ui_cut = 0; gfx_missing = 0;
        char nm[24];
        app_init(&race, &season, up);
        for (int p = 0; p < P_PAGES; p++) { app_show(p, up); if (p == P_REPLAY) { for (int e = 0; e < race.nev; e++) { app_seek(race.ev[e].t / (float)race.t_end + 0.0005f); run(1500, 0); } } else run(22000, 0); snprintf(nm, sizeof nm, "l%d_%d", l, p); save(nm); }
        app_init(&r2, &season, up);
        int64_t keep = now;
        for (int i = 0; i < 8; i++) { now = r2.next.at * 1000 - T[i].left; app_show(P_COUNT, up); run(100, 0); }
        now = keep;
        for (int i = 0; i < 12; i++) {
            app_init(&race, &season, up); run(100, 0); menu_home(); pull();
            for (int k = 0; k < i; k++) tap(356, 190);
            if (i != 11) { tap(240, 190); run(2000, 0); snprintf(nm, sizeof nm, "l%d_m%d", l, i); save(nm); }
            if (i == 8) { tap(200, 180); for (int k = 0; k < 9; k++) { run(300, 0); drag(200, 330, 200, 180); } }
        }
        for (int u = 0; u <= UPD_FAILED; u++) {
            upd = u; app_init(&race, &season, up); run(100, 0); menu_home(); pull();
            for (int k = 0; k < 10; k++) tap(356, 190);
            for (int net = 0; net < 2; net++) { strcpy(have, net ? "Home" : ""); run(100, 0); }
            tap(240, 190); tap(200, 150);
            for (int net = 0; net < 2; net++) { strcpy(have, net ? "Home" : ""); run(100, 0); if (u == UPD_FAILED) { snprintf(nm, sizeof nm, "l%d_u%d", l, net); save(nm); } }
        }
        upd = UPD_NONE;
        SET.ready = 0; app_init(&race, &season, up); run(100, 0);
        have[0] = 0; tap(240, 410); run(2000, 0); strcpy(have, "Home"); run(100, 0); tap(240, 410); run(100, 0); tap(240, 410); run(100, 0); assert(!SET.ready); tap(240, 410); assert(SET.ready);
        cuts += ui_cut + gfx_missing;
        if (gfx_missing) printf("letters missing or cut: %d\n", gfx_missing);
        printf("%s: %d texts cut%s%s\n", TEXT[l][T_name], ui_cut, ui_cut ? ", last: " : "", ui_cut ? ui_cut_last : "");
    }
    assert(!cuts); nnets = 5;
    set_defaults(&SET);
    // first start: nothing closes it until the last question, then it never comes again
    app_init(&race, &season, up); have[0] = 0; run(500, 0); save("setup1"); run(200000, 0); tap(200, 194); assert(SET.lang == L_de);
    tap(240, 410); save("setup2_scan"); run(1500, 5); save("setup2"); tap(200, 194); type("12345678"); tap(320, 384); run(3000, 5); tap(240, 410); assert(have[0]); save("setup3");
    drag(150, 240, 350, 240); run(2000, 5); save("setup2_back"); tap(240, 410); tap(200, 194); save("setup3_city"); assert(!SET.ready); tap(240, 410); save("setup4"); assert(!SET.ready && SET.pages == 15); tap(300, 224); assert(SET.pages == 13); drag(150, 240, 350, 240); run(300, 5); tap(240, 410); assert(!SET.ready); tap(240, 410); assert(SET.ready && SET.pages == 13); run(1500, 5); save("setup_done");
    app_init(&race, &season, up); run(3000, 5); assert(app_page() == P_COUNT);
    // the line that tells each race of the season
    for (int l = 0; l < L_COUNT; l++) for (int k = 0; k < season.n; k++) {
        static race_t q; assert(race_parse(&q, season.r[k].json, season.r[k].len));
        SET.lang = l; ui_cut = 0; app_init(&q, NULL, up); app_show(P_PODIUM, up); run(60, 0); assert(!ui_cut);
        if (k == 12) { char nm[24]; run(1500, 0); snprintf(nm, sizeof nm, "story_%d", l); save(nm); }
    }
    app_init(&race, &season, up);
    set_defaults(&SET);
    set_t bad; memset(&bad, 0xEE, sizeof bad); bad.version = SET_VERSION; set_check(&bad); assert(bad.lang < L_COUNT && zone_find(bad.tz) >= 0 && bad.pages);
    srand(1);
    for (int i = 0; i < 6000; i++) frame((touch_t){rand() % 9 != 0, rand() % 520 - 20, rand() % 520 - 20}, i % 7 == 0);
    for (int i = 0; i < 3000; i++) {  // short taps and drags reach deeper into the menu
        int x = rand() % 480, y = rand() % 480, x1 = rand() % 3 ? x : rand() % 480, y1 = rand() % 3 ? y : rand() % 480;
        for (int k = 0; k < 6; k++) frame((touch_t){true, x + (x1 - x) * k / 5, y + (y1 - y) * k / 5}, k == 5);
        for (int k = 0; k < 8; k++) frame((touch_t){0}, k == 7);
    }
    set_defaults(&SET); SET.ready = 1;

    // broken, cut and scrambled files must be refused or read safely, and what is accepted must be drawable
    int good = 0;
    for (int i = 0; i < 4000; i++) {
        size_t len = i % 3 == 0 ? (size_t)rand() % jn : jn;
        char *b = malloc(len ? len : 1); memcpy(b, json, len);
        for (int k = rand() % 6; k >= 0 && len; k--) b[(size_t)rand() % (i % 2 ? len : len < 3000 ? len : 3000)] = "{}[],:\"0-9ea\\x"[rand() % 14];
        static race_t q;
        if (race_parse(&q, b, len)) { good++; app_init(&q, i & 1 ? &season : NULL, up); for (int p = 0; p < P_PAGES; p++) { app_show(p, up); if (p == P_REPLAY) app_seek((rand() % 100) / 100.0f); up += 12500; frame((touch_t){0}, false); } }
        free(b);
    }
    for (int i = 0; i < 300; i++) {  // a damaged season file
        size_t len = i % 2 ? sn : (size_t)rand() % sn;
        char *b = malloc(len + 1); memcpy(b, text, len);
        for (int k = 0; k < 40 && len; k++) b[(size_t)rand() % len] = "{}[],:\"0-9e\n\\"[rand() % 13];
        static season_t y; static race_t q;
        season_index(&y, b, len);
        for (int k = 0; k < y.n; k++) race_parse(&q, y.r[k].json, y.r[k].len);
        free(b);
    }
    free(font); free(json); free(text);
    printf("all good, %d damaged files still readable\n", good);
}
