// The four pages, the plan that changes them, and the finger
#include "app.h"
#include <stdlib.h>
#include "menu.h"
#include "sys.h"
#include "texts.h"
#include "tz.h"
#include "ui.h"

#define FADE 1000.0f
#define HOLD_MS 60000  // a page that was swiped to stays for a minute
#define DAY 86400000LL

static const race_t *R;  // the main file: next race, last race, championship
static const race_t *Q;  // the race that replay and result show, mostly the same
static const season_t *Y;
static race_t *s_buf;    // room for a race of the archive
static const season_t NONE;
static void pt(float f, float r, float *x, float *y) { float a = f * 6.2831853f; *x = C + sinf(a) * r; *y = C - cosf(a) * r; }

static void ring(uint16_t col, float w) { gfx_arc(C, C, RING, w, 0, 1, col); }
static void arc(float f, uint16_t col, float w) {
    f = roundf(f * 4000) / 4000;
    if (f <= 0) return;
    float x, y;
    gfx_arc(C, C, RING, w, 0, f, col);
    gfx_disc(C, C - RING, w / 2, col);
    pt(f, RING, &x, &y);
    gfx_disc(x, y, w / 2, col);
}
static void tick(float f, bool major, float w, uint16_t col) {
    float x0, y0, x1, y1;
    pt(f, major ? RING + 5 : RING + 13, &x0, &y0); pt(f, RING + 21, &x1, &y1);
    gfx_line(x0, y0, x1, y1, w, col);
}
static void bar(float frac, int n) {  // ticks stay outside, the leading dot runs on the ring
    int major = n == 60 ? 5 : 6;
    for (int i = 0; i < n; i++) tick((float)i / n, i % major == 0, i % major ? 2 : 2.5f, (float)i / n < frac ? INK : RGB(42, 42, 42));
    float x, y;
    pt(frac, RING, &x, &y);
    gfx_disc(x, y, 6, INK);
}

static void place(const char *race, char *out, int cap) {
    race_place(race, out, cap);
    if (!strcmp(out, "Abu Dhabi")) { snprintf(out, cap, "%s", ui_text(T_abuDhabi)); return; }
    if (!strcmp(out, "Bahrain")) { snprintf(out, cap, "%s", ui_text(T_bahrain)); return; }
    for (unsigned char *p = (unsigned char *)out; *p; p++) {
        if (*p >= 'a' && *p <= 'z') *p -= 32;
        else if (*p == 0xC3 && p[1] >= 0xA0 && p[1] != 0xB7 && p[1] <= 0xBE) *++p -= 32;  // é, ã
    }
}
static void race_date(char *b, int cap) { ui_date(b, cap, Q->last.y, Q->last.m, Q->last.d); }

// ---------- countdown
static int64_t last_at(void) { return days_from_civil(R->last.y, R->last.m, R->last.d) * DAY; }
static int64_t next_at(void) {
    if (R->next.timed) return R->next.at * 1000;
    int64_t midnight = days_from_civil(R->next.y, R->next.m, R->next.d) * 86400;
    return (midnight - tz_offset(ui_rule(), midnight)) * 1000;
}
static void lights(int n) {  // ten lamps in the dark, n columns lit
    gfx_glow(n);
    for (int i = 0; i < 10; i++) gfx_lamp(i, i / 2 < n);
}
static void page_count(int64_t up, int64_t now) {
    char name[40], when[64], b[48];
    if (!R->next.valid) { mid(ui_text(T_noDate), C, 2, INK, 700); return; }
    int64_t at = next_at(), ms = at - now, from = last_at() + 13 * 3600000LL;
    bool timed = R->next.timed;
    place(R->next.name, name, sizeof name);
    if (ms <= 0 && ms > -3 * 3600000LL) { gfx_flag(up, 0.85f); ring(RED, 4); mid("RACE", C - 58, 4, RED, 700); mid("DAY", C + 52, 4, INK, 700); mid(name, 372, 1, DIM, 500); return; }
    if (ms <= 0) { ring(TRACK, 3); mid(ui_text(T_raceOver), C - 10, 2, DIM, 700); mid(name, C + 40, 1, DIM, 500); return; }
    civil_t t = tz_civil(at / 1000 + tz_offset(ui_rule(), at / 1000));
    ui_date(when, sizeof when, t.y, t.m, t.d);
    if (timed) ui_time(b, sizeof b, at / 1000); else strcpy(b, "--:--");
    int n = (int)strlen(when);
    snprintf(when + n, sizeof when - n, " · %.20s", b);
    int days = (int)(ms / DAY), hrs = (int)(ms % DAY / 3600000), min = (int)(ms % 3600000 / 60000), sec = (int)(ms % 60000 / 1000);
    if (timed && ms <= 300000) {  // last five minutes: every minute another column lights up, at zero they all go out
        lights(5 - (int)((ms - 1) / 60000));
        snprintf(b, sizeof b, "%02d:%02d", min, sec);
        mid("LIGHTS OUT IN", 86, 1, RED, 500);
        mid(b, 146, 3, INK, 700);
        mid(name, 382, 2, INK, 700);
        return;
    }
    bool week = false;
    ring(TRACK, 3);
    if (ms > 7 * DAY || !timed) {
        for (int i = 0; i < 60; i++) tick(i / 60.0f, i % 5 == 0, 2, RGB(51, 51, 51));
        arc(clamp01((float)((double)(now - from) / (double)(at - from))), RED, 6);
        mid(ui_text(T_nextIn), 112, 1, DIM, 500);
        snprintf(b, sizeof b, "%d", days);
        mid(b, 204, 4, INK, 700);
        mid(ui_text(days == 1 ? T_day : T_days), 288, 1, DIM, 500);
    } else if (ms > DAY) {
        week = true;
        bar(1 - (float)(ms % DAY) / DAY, 24);
        mid(ui_text(T_raceWeek), 98, 1, RED, 500);
        snprintf(b, sizeof b, "%d", days);
        mid(b, 182, 4, INK, 700);
        mid(ui_text(days == 1 ? T_day2 : T_days2), 262, 1, DIM, 500);
        mid(tf(b, sizeof b, T_hrsMin, "hdm2", hrs, min), 300, 1, INK, 500);
    } else {
        bool hour = ms <= 3600000;
        arc((float)ms / (hour ? 3600000 : DAY), RED, 4); bar(hour ? (ms % 60000) / 60000.0f : (ms % 3600000) / 3600000.0f, 60);
        mid("LIGHTS OUT IN", 128, 1, RED, 500);
        snprintf(b, sizeof b, "%02d:%02d", hour ? min : hrs, hour ? sec : min);
        mid(b, 204, 4, INK, 700);
        mid(ui_text(hour ? T_msl : T_hm), 288, 1, DIM, 500);
    }
    mid(name, week ? 346 : 338, 2, INK, 700);
    mid(when, week ? 388 : 380, 1, R->next.tentative ? YEL : DIM, 500);
}

// ---------- lists of four rows, one page fades into the next
#define ROWS 4
typedef struct { char pos[6], c[5], n[4], right[24]; uint16_t col, rcol; } row_t;
static void code(const char *c, const char *n, float x, float y, int step, uint16_t col) {
    gfx_text(700, SCALE[step], x, y, LEFT, c, col);
    static const float UP[5] = {4, 6, 8.3f, 14.5f, 36};
    gfx_text(500, 26, x + 4 + gfx_text_width(700, SCALE[step], c), y - UP[step], LEFT, n, DIM);
}
static void list(int count, float t, void (*get)(int, row_t *)) {
    const float PAGE = 6000, XF = 700;
    int pages = (count + ROWS - 1) / ROWS, pg = (int)(t / PAGE);
    if (!pages) return;
    if (pg > pages - 1) pg = pages - 1;
    float w = t - pg * PAGE, fin = in_out(clamp01(w / XF)), fout = pg < pages - 1 ? in_out(clamp01((w - (PAGE - XF)) / XF)) : 0;
    for (int k = 0; k < ROWS && pg * ROWS + k < count; k++) {
        row_t r;
        get(pg * ROWS + k, &r);
        float y = 184 + k * 61 + (1 - fin) * 8 - fout * 8;
        gfx_alpha(in_out(clamp01((w - k * 90) / XF)) * (1 - fout));
        gfx_text(500, 36, C - 98, y, RIGHT, r.pos, DIM);
        code(r.c, r.n, C - 84, y, 2, r.col);
        txt(r.right, C + 134, y, 1, r.rcol, 500, RIGHT);
    }
    gfx_alpha(1);
    for (int i = 0; i < pages; i++) {
        float x, y;
        pt(0.5f - (i - (pages - 1) / 2.0f) * 0.024f, RING, &x, &y);  // first page on the left
        gfx_disc(x, y, i == pg ? 4.5f : 3, i == pg ? INK : FAINT);
    }
}
static void gap_text(const result_t *r, char *b, int cap) {
    if (r->out >= 0) tf(b, cap, T_out, "nd", r->out);
    else if (r->down) tf(b, cap, r->down == 1 ? T_lapDown1 : T_lapDownN, "nd", r->down);
    else if (r->gap_ms < 0) b[0] = 0;
    else snprintf(b, cap, "+%d.%03d", r->gap_ms / 1000, r->gap_ms % 1000);
}
static void get_result(int i, row_t *o) {
    const result_t *r = &Q->result[i + 3];
    snprintf(o->pos, sizeof o->pos, r->out >= 0 ? "–" : "%d", r->p);
    strcpy(o->c, r->c); strcpy(o->n, r->n);
    gap_text(r, o->right, sizeof o->right);
    o->col = r->out >= 0 ? DIM : INK; o->rcol = r->out >= 0 ? RED : INK;
}
static void get_standing(int i, row_t *o) {
    const standing_t *r = &R->top[i + 1];
    snprintf(o->pos, sizeof o->pos, "%d", r->p);
    strcpy(o->c, r->c); strcpy(o->n, r->n);
    snprintf(o->right, sizeof o->right, "%d", r->pts);
    o->col = o->rcol = INK;
}
// One line that tells the race, worked out from grid, result and gaps. The first one that fits; otherwise the fastest lap
static const char *story(char *b, int cap) {
    const result_t *w = &Q->result[0], *best = NULL;
    int gap = Q->nfinish > 1 ? Q->result[1].gap_ms : -1, up = 0, leads = 0, outs = Q->nresult - Q->nfinish;
    for (int i = 0; i < Q->nfinish; i++) {
        const result_t *r = &Q->result[i];
        if (r->grid > 0 && r->grid <= Q->nresult && (!best || r->grid - r->p > up)) { best = r; up = r->grid - r->p; }
    }
    for (int i = 0; i < Q->nev; i++) leads += Q->ev[i].kind == EV_START || Q->ev[i].kind == EV_LEAD;
    char g[24] = "";
    if (gap >= 0) snprintf(g, sizeof g, "%d.%03d s", gap / 1000, gap % 1000);
    if (Q->nfinish && w->grid >= 5) { tf(b, cap, T_sBackV, "csnd", w->c, w->grid); return ui_text(T_sBack); }
    if (gap >= 0 && gap < 1000) { tf(b, cap, T_sGap, "gs", g); return ui_text(T_sClose); }
    if (up < 10) {
        if (Q->nfinish && !leads && w->grid == 1) { tf(b, cap, T_sLedV, "cs", w->c); return ui_text(T_sLed); }
        if (leads >= 7) { tf(b, cap, T_sChangesV, "nd", leads); return ui_text(T_sChanges); }
        if (outs >= 6) { tf(b, cap, T_sOutsV, "nd", outs); return ui_text(T_sOuts); }
        if (gap >= 20000) { tf(b, cap, T_sGap, "gs", g); return ui_text(T_sClear); }
    }
    if (up >= 7) { tf(b, cap, T_sClimbV, "csadbd", best->c, best->grid, best->p); return ui_text(T_sClimb); }
    if (!Q->last.fast_c[0]) return NULL;
    snprintf(b, cap, "%s  %s", Q->last.fast_c, Q->last.fast_time);
    return ui_text(T_fastestLine);
}
static void page_podium(float e) {
    char b[40];
    ring(TRACK, 3);
    place(Q->last.name, b, sizeof b); mid(b, 82, 1, INK, 700);
    race_date(b, sizeof b); mid(b, 119, 0, DIM, 500);
    float sw = clamp01((e - 9000) / FADE);
    if (sw < 1) {
        static const float Y[3] = {186, 251, 303};
        gfx_alpha(1 - in_out(sw));
        for (int k = 0; k < 3 && k < Q->nfinish; k++) {
            const result_t *r = &Q->result[k];
            snprintf(b, sizeof b, "%d", r->p);
            gfx_text(700, k ? 36 : 60, C - 98, Y[k], RIGHT, b, k ? DIM : RED);
            code(r->c, r->n, C - 84, Y[k], k ? 2 : 3, INK);
            if (k) { gap_text(r, b, sizeof b); txt(b, C + 134, Y[k], 1, INK, 500, RIGHT); }
        }
        char line[64];
        const char *head = story(line, sizeof line);
        if (head) { mid(head, 355, 0, DIM, 500); mid(line, 390, 0, INK, 500); }
        gfx_alpha(1);
    } else list(Q->nresult - 3, e - 9000 - FADE, get_result);
}
static void page_wm(float e) {
    char b[64];
    if (!R->ntop) { mid(ui_text(T_noStandings), C, 2, INK, 700); return; }
    const standing_t *l = &R->top[0];
    bool over = !R->next.valid || R->next.round == 1;
    float sw = clamp01((e - 10000) / FADE), t = e - 10000 - FADE - 1400;
    ring(TRACK, 3);
    if (sw < 1) {
        float p = in_out(clamp01(e / 2500));
        uint16_t c = over ? GOLD : RED;
        float dy = over ? 42 : 0;  // the champion gets a trophy, the text makes room for it
        gfx_alpha(1 - in_out(sw));
        if (over) gfx_cup(C, 72, sinf(e / 4200) * 0.19f);  // the lights wander slowly round it
        arc(p, c, 5);
        if (over) tf(b, sizeof b, T_champion, "yd", R->st_season); else tf(b, sizeof b, T_leader, "rd", R->st_round);
        mid(b, 142 + dy + (over ? 8 : 0), 1, over ? GOLD : DIM, 500);
        mid(l->c, 240 + dy + (over ? 2 : 0), 4, INK, 700);
        tf(b, sizeof b, T_ptsWins, "pdwd", (int)lroundf(l->pts * p), l->wins);
        mid(b, 334 + dy - (over ? 6 : 0), 1, INK, 500);
        gfx_alpha(1);
    }
    if (t > 0) {
        gfx_alpha(in_out(clamp01(t / FADE)));
        mid(ui_text(T_standings), 82, 1, INK, 700);
        tf(b, sizeof b, T_afterRound, "rd", R->st_round);
        mid(b, 119, 0, DIM, 500);
        gfx_alpha(1);
        list(R->ntop - 1, t > FADE ? t - FADE : 0, get_standing);
    }
}

// ---------- replay: red is the lead, yellow means something happens
static struct {
    float rt, speed, sc;
    int cap, pass, past, place, rank[MAX_CARS];  // pass: who overtakes, past: whom, place: the place it is worth
    bool ranked;
    int64_t cap_at, pass_at, last_pass, intro_until, finished;
    struct { float size, f, v, glow, lead; bool seen; } v[MAX_CARS];
} P;
typedef struct { int i; float x, since; bool out, done; } pos_t;
static void replay_start(int64_t up) {
    memset(&P, 0, sizeof P);
    P.cap = P.pass = -1; P.last_pass = -100000; P.finished = -1;
    P.intro_until = up + 3200;
    for (int i = 0; i < MAX_CARS; i++) P.v[i].size = 4.5f;
}
static pos_t where(int i, float t) {
    const car_t *c = &Q->car[i];
    pos_t p = {.i = i};
    if (!c->laps) { p.out = true; p.since = t; return p; }
    if (t >= c->cum[c->laps - 1]) { p.x = c->laps; p.out = c->retired; p.done = !c->retired; p.since = t - c->cum[c->laps - 1]; return p; }
    int k = 0;
    while (c->cum[k] <= t) k++;
    int32_t a = k ? c->cum[k - 1] : 0;
    p.x = k + (t - a) / (c->cum[k] - a);
    return p;
}
static bool in_pit(const pos_t *p) {
    int l = (int)p->x + 1;
    const uint32_t *b = Q->car[p->i].pit;
    return l <= MAX_LAPS && ((b[l / 32] >> (l % 32) & 1) || (b[(l - 1) / 32] >> ((l - 1) % 32) & 1));
}
static void caption(const event_t *e, char *a, char *b, int cap) {
    b[0] = 0;
    switch (e->kind) {
    case EV_START: tf(a, cap, T_start, "cs", e->c); tf(b, cap, T_pole, "xs", e->from); break;
    case EV_LEAD: tf(a, cap, T_leads, "cs", e->c); if (e->pit[0]) tf(b, cap, T_pit, "xs", e->pit); else tf(b, cap, T_passes, "xs", e->from); break;
    case EV_NEUTRAL: snprintf(a, cap, "%s", ui_text(T_neutral)); snprintf(b, cap, "%s", ui_text(T_bunch)); break;
    case EV_OUT: tf(a, cap, T_outEv, "cs", e->c); break;
    case EV_FASTEST: tf(a, cap, T_fastestEv, "cs", e->c); snprintf(b, cap, "%s", e->time); break;
    case EV_FINISH:
        tf(a, cap, T_wins, "cs", e->c);
        if (e->gap_ms) { char g[24]; snprintf(g, sizeof g, "%d.%03d s", e->gap_ms / 1000, e->gap_ms % 1000); tf(b, cap, T_ahead, "xsgs", Q->result[1].c, g); }
        break;
    }
}
static void page_replay(int64_t up, float dt) {
    char b[64], c[64];
    if (up < P.intro_until) {
        int64_t iw = up - (P.intro_until - 3200);
        lights(iw > 2600 ? 0 : iw >= 2250 ? 5 : (int)(iw / 450));
        place(Q->last.name, b, sizeof b); mid(b, 118, 1, INK, 700);
        race_date(b, sizeof b); mid(b, 155, 0, DIM, 500);
        if (iw > 2600) ring(mix(TRACK, in_out(clamp01((iw - 2600) / 600.0f))), 3);  // comes up when the lights are out
        return;
    }
    ui_safe = 146;  // names run inside the ring here
    // busy stretches run slower, and the speed itself glides
    static const float SECONDS[3] = {216000, 162000, 108000};
    float k60 = dt * 0.06f, slow = 0;  // 1 at 60 frames per second
    for (int i = 0; i < Q->nev; i++) { float d = (P.rt - Q->ev[i].t) / (Q->t_end * 0.035f); if (fabsf(d) < 3) slow = fmaxf(slow, expf(-d * d)); }
    P.speed = lerp(P.speed, fmaxf(0.03f, in_out(clamp01((up - P.intro_until) / 3000.0f))) * (1 - 0.55f * slow), 0.015f * k60);
    float rate = Q->t_end / SECONDS[SET.speed] * P.speed;  // race time per ms
    if (P.rt < Q->t_end) P.rt = fminf(Q->t_end, P.rt + dt * rate);
    if (P.rt >= Q->t_end && P.finished < 0) P.finished = up;

    pos_t s[MAX_CARS];
    int n = Q->ncar;
    for (int i = 0; i < n; i++) {  // sorted, first car first
        pos_t p = where(i, P.rt);
        int j = i;
        while (j && s[j - 1].x < p.x) { s[j] = s[j - 1]; j--; }
        s[j] = p;
    }
    int lead = 0;
    while (lead < n - 1 && s[lead].out) lead++;
    const pos_t L = s[lead];
    int lap = (int)L.x + 1;
    if (lap > Q->laps) lap = Q->laps;
    bool sc = Q->neutral[lap] && !L.done;

    // overtakes are announced in the middle: one at a time, with calm gaps, and never into another message
    const float HOLD = 4200, IN = 900, TOLD = 3400;
    bool calm = P.cap < 0 || up - P.cap_at > HOLD + IN;
    for (int i = 0; i < Q->nev; i++) calm &= Q->ev[i].t <= P.rt || Q->ev[i].t > P.rt + rate * TOLD * 1.2f;
    int alive[MAX_CARS], na = 0, rank[MAX_CARS];
    for (int i = 0; i < n; i++) rank[i] = -1;
    for (int i = 0; i < n; i++) if (!s[i].out && !s[i].done) { rank[s[i].i] = na; alive[na++] = i; }
    if (P.ranked && lap > 1 && !sc && calm && up - P.last_pass > 8000)
        for (int j = 1; j + 1 < na; j++) {
            const pos_t *me = &s[alive[j]], *other = &s[alive[j + 1]];
            int was = P.rank[me->i];
            if (j > 9 && strcmp(Q->car[me->i].c, SET.fav)) continue;  // the points, and the favourite wherever it drives
            if (was < 0 || j >= was || P.rank[other->i] != j || in_pit(me) || in_pit(other)) continue;
            P.pass = me->i; P.past = other->i; P.place = j + 1; P.pass_at = P.last_pass = up;
            break;
        }
    memcpy(P.rank, rank, sizeof rank);
    P.ranked = true;
    if (P.pass >= 0 && up - P.pass_at > TOLD) P.pass = -1;

    P.sc = lerp(P.sc, sc ? 1 : 0, 0.03f * k60);
    if (P.finished >= 0) gfx_flag(up, in_out(clamp01((up - P.finished) / 1800.0f)));
    if (P.sc > 0.02f) {  // safety car: the ring breathes in yellow like the lights on its roof
        float beat = 0.5f - 0.5f * cosf(up / 60 * 60 % 1500 / 1500.0f * 6.2831853f), on = P.sc * (0.28f + 0.72f * beat * beat);
        gfx_alpha(on * 0.10f); ring(YEL, 28);
        gfx_alpha(on * 0.22f); ring(YEL, 14);
        gfx_alpha(1);
        ring(RGB((int)lerp(29, 255, on), (int)lerp(29, 212, on), (int)lerp(31, 0, on)), 3 + 3 * roundf(P.sc * 4) / 4);
    } else ring(TRACK, 3);
    gfx_line(C, C - RING - 10, C, C - RING + 6, 2, RGB(90, 88, 83));

    int fav = -1;  // place in the order
    for (int q = 0; q < n; q++) if (SET.fav[0] && !strcmp(Q->car[s[q].i].c, SET.fav)) fav = q;
    for (int turn = n - 1; turn >= -1; turn--) {
        if (turn == fav && fav != lead) continue;  // the favourite is painted last, never hidden under another dot
        int q = turn;
        if (turn < 0) { if (fav < 0 || fav == lead) break; q = fav; }
        const pos_t *p = &s[q];
        if (!Q->car[p->i].laps) continue;
        float u = clamp01(p->since / 6000), a = p->out ? 1 - u * u * (3 - 2 * u) : p->done ? 0.3f : 1;
        if (a <= 0) continue;
        bool is_lead = q == lead && !p->done, own = q == fav;
        float f = p->done ? 0 : p->x - floorf(p->x);
#define V P.v[p->i]
        V.lead = lerp(V.lead, is_lead, 0.06f * k60); V.glow = lerp(V.glow, P.pass == p->i, 0.05f * k60);
        V.size = lerp(V.size, is_lead ? 8 : (own ? 6.5f : 4) + V.glow * 1.5f, 0.06f * k60);
        float df = V.seen ? f - V.f : 0;
        if (df < 0) df += 1;
        if (df > 0.2f) df = 0;
        V.v = lerp(V.v, df / (k60 > 0.1f ? k60 : 1), fminf(1, 0.15f * k60)); V.f = f; V.seen = true;
        float x, y;
        if (V.lead > 0.05f) {
            float len = fminf(0.04f, V.v * 6);
            for (int j = 8; j >= 1; j--) {
                float w = j / 8.0f;
                pt(f - len * w, RING, &x, &y);
                gfx_alpha(a * V.lead * 0.5f * powf(1 - w, 3));
                gfx_disc(x, y, V.size * (1 - 0.45f * w), RED);
            }
        }
        pt(f, RING, &x, &y);
        if (V.glow > 0.02f) { gfx_alpha(a * V.glow * 0.35f); gfx_disc(x, y, V.size + 7, YEL); }
        if (own && V.lead > 0.02f) { gfx_alpha(a * V.lead); gfx_arc(x, y, V.size + 5, 3, 0, 1, SKY); }  // in the lead: red with a blue ring
        static const float WHITE[3] = {236, 232, 224}, BLUE[3] = {79, 179, 255}, HOT[3] = {244, 212, 0}, LEAD[3] = {255, 59, 47};
        int col[3];
        for (int j = 0; j < 3; j++) col[j] = (int)lerp(own ? BLUE[j] : lerp(WHITE[j], HOT[j], V.glow), LEAD[j], V.lead);  // the favourite keeps its blue, the halo tells of the overtake
        gfx_alpha(a);
        gfx_disc(x, y, V.size, RGB(col[0], col[1], col[2]));
        float lab = fmaxf(V.lead, V.glow);
        if (own && lab < 1) {  // its name stays on, but steps aside for the leader and an overtake close by
            float near = 1;
            for (int j = 0; j < n; j++) {
                if (j == q || s[j].out || !(P.v[s[j].i].lead > 0.3f || P.v[s[j].i].glow > 0.3f)) continue;
                float d = s[j].x - p->x;
                d = fabsf(d - roundf(d));
                if (d < near) near = d;
            }
            lab = fmaxf(lab, clamp01((near - 0.045f) / 0.02f));
        }
        if (lab > 0.05f) {
            pt(f, RING - 27 - 11 * fabsf(sinf(f * 6.2831853f)), &x, &y);
            gfx_alpha(lab * a);
            gfx_text(700, 26, x, y, CENTER, Q->car[p->i].c, V.lead > 0.5f ? RED : own ? SKY : V.glow > V.lead ? YEL : RED);
        }
        gfx_alpha(1);
    }

    // centre: either the key moment or the top three, never both
    for (int j = Q->nev - 1; j >= 0; j--) if (P.rt >= Q->ev[j].t) { if (j != P.cap) { P.cap = j; P.cap_at = up; } break; }
    float age = up - P.cap_at;
    place(Q->last.name, b, sizeof b); mid(b, 118, 1, INK, 700);
    if (L.done) mid(ui_text(T_finish), 153, 1, INK, 500);
    else { tf(b, sizeof b, T_lap, "adbd", lap, Q->laps); mid(b, 153, 1, sc ? YEL : DIM, 500); }
    if (P.cap >= 0 && age < HOLD) {
        caption(&Q->ev[P.cap], b, c, sizeof b);
        gfx_alpha(in_out(clamp01(age / IN)) * (1 - in_out(clamp01((age - (HOLD - IN)) / IN))));
        mid(b, C + 10, 2, INK, 700);
        if (c[0]) mid(c, C + 55, 1, DIM, 500);
    } else {
        float told = 0;  // 0 the top three, 1 the overtake
        if (P.pass >= 0) { float t = up - P.pass_at; told = in_out(clamp01(t / 700)) * (1 - in_out(clamp01((t - (TOLD - 700)) / 700))); }
        if (told > 0.5f) {
            gfx_alpha(told * 2 - 1);
            const char *who = Q->car[P.pass].c;
            snprintf(b, sizeof b, "P%d", P.place);
            float w1 = gfx_text_width(700, 36, b), w2 = gfx_text_width(700, 60, who), x = C - (w1 + 14 + w2) / 2;
            gfx_text(700, 36, x, C + 7, LEFT, b, YEL);
            gfx_text(700, 60, x + w1 + 14, C, LEFT, who, !strcmp(who, SET.fav) ? SKY : INK);
            mid(tf(b, sizeof b, T_passes, "xs", Q->car[P.past].c), C + 56, 1, DIM, 500);
        }
        gfx_alpha((P.cap >= 0 ? in_out(clamp01((age - HOLD) / IN)) : 1) * clamp01(1 - told * 2));
        int fk = -1, k = 0;  // place of the favourite among those still running
        for (int j = 0; j < n; j++) { if (s[j].out) continue; if (j == fav) fk = k; k++; }
        bool gone = fav >= 0 && s[fav].out && Q->car[s[fav].i].laps, four = gone || fk > 2;  // a fourth line, only while it is not in the top three
        if (gone) {
            gfx_text(500, 26, C - 78, 338, RIGHT, "–", DIM);
            gfx_text(700, 36, C - 62, 338, LEFT, SET.fav, SKY);
            txt(tf(b, sizeof b, T_out, "nd", Q->car[s[fav].i].laps + 1), C + 118, 338, 1, DIM, 500, RIGHT);
        }
        k = 0;
        for (int j = lead; j < n; j++) {
            if (s[j].out) continue;
            if (k < 3 || j == fav) {
                float y = !four ? 208 + k * 50 : k > 2 ? 338 : 196 + k * 44;
                int common = (int)fminf(floorf(s[j].x), floorf(L.x));
                snprintf(b, sizeof b, "P%d", k + 1);
                gfx_text(500, 26, C - 78, y, RIGHT, b, k ? DIM : RED);
                gfx_text(700, 36, C - 62, y, LEFT, Q->car[s[j].i].c, j == fav ? SKY : INK);
                if (k && common > 0) {
                    int g = Q->car[s[j].i].cum[common - 1] - Q->car[L.i].cum[common - 1];
                    // measured at the last lap both have finished; right after an overtake it is negative and means nothing
                    if (g >= 0) { snprintf(b, sizeof b, "+%d.%d", g / 1000, g % 1000 / 100); gfx_text(500, 26, C + 118, y, RIGHT, b, DIM); }
                }
            }
            k++;
        }
    }
    gfx_alpha(1);
    ui_safe = 196;
}

// ---------- plan and touch
static struct {
    int64_t up, start, manual_until, hint_until, last_replay, awake_until, boot, skew, changed, touched;
    int page, manual, held, level, race, turn;  // race: place of Q in the season, -1 for the main file; turn: the race that had its turn last
    int64_t now;
    bool tap_replay, off, was_down, menu, night, wake;
    set_t saved;
    int sx, sy, lx, ly;
} A;
static void show(int want) {  // which race replay and result show, -1: the last one. Called when a page begins, never in the middle of one
    if (want >= Y->n || (want >= 0 && Y->r[want].y == R->last.y && Y->r[want].round == R->last.round)) want = -1;
    if (want == A.race) return;
    A.race = -1; Q = R;
    if (want < 0) return;
    if (!s_buf) s_buf = malloc(sizeof *s_buf);
    if (s_buf && race_parse(s_buf, Y->r[want].json, Y->r[want].len)) { Q = s_buf; A.race = want; }
}
static int next_race(void) {  // every replay shows another race of the season, in turn. In the days after a race only that one
    if (A.turn < 0 && Y->n) A.turn = (int)((A.now > 0 ? A.now : 0) / DAY % Y->n);  // not the same start after every restart
    if (A.level != 3) for (int i = 1; i <= Y->n; i++) { int k = (A.turn + i) % Y->n; if (race_on(&Y->r[k])) return A.turn = k; }
    return -1;  // nothing chosen: always the last race
}
static int level_now(int64_t now) {  // 0 a normal week, 1 race week, 2 the last day, 3 the days after a race
    int64_t since = now - last_at() - 15 * 3600000LL, ms = R->next.valid ? next_at() - now : 1000 * DAY;
    return since >= 0 && since < 3 * DAY ? 3 : ms <= DAY ? 2 : ms <= 7 * DAY ? 1 : 0;
}
static bool alone(void) { return A.level == 2 || __builtin_popcount(SET.pages & ~(1 << P_REPLAY)) < 2; }  // no other page to change to
static bool replay_due(int64_t up) {
    static const int EVERY[4] = {60, 30, 0, 30};  // minutes
    return A.level != 2 && SET.freq != FREQ_TAP && SET.pages >> P_REPLAY & 1 && up - A.last_replay > EVERY[A.level] * 60000LL * (SET.freq == FREQ_RARE ? 3 : 1);
}
static float page_len(void) {  // ms, 0: no end
    if (A.page == P_REPLAY) return 0;
    if (alone() && !(A.level != 2 && SET.freq != FREQ_TAP && SET.pages >> P_REPLAY & 1)) return 0;
    return A.page == P_PODIUM ? 42000 : A.page == P_WM ? 50000 : A.level ? 40000 : 60000;
}
static void start_replay(int64_t up, int race) { show(race); A.last_replay = up; replay_start(up); }
static void advance(int64_t up, bool first) {
    A.start = up;
    if (replay_due(up)) { A.page = P_REPLAY; start_replay(up, next_race()); return; }
    if (!first && A.page == P_REPLAY && A.level != 2 && SET.pages >> P_PODIUM & 1) { A.page = P_PODIUM; return; }  // a replay is followed by its result
    show(-1);
    int p = first || A.page == P_REPLAY ? P_PAGES - 1 : A.page;
    for (int i = 0; i < P_PAGES; i++) {
        p = (p + 1) % P_PAGES;
        if (p != P_REPLAY && (A.level == 2 ? p == P_COUNT : SET.pages >> p & 1)) { A.page = p; return; }
    }
    A.page = P_COUNT;
}
void app_init(const race_t *r, const season_t *y, int64_t up) {
    R = Q = r; Y = y ? y : &NONE;
    memset(&A, 0, sizeof A);
    A.manual = A.held = A.race = A.turn = A.level = -1; A.start = A.up = up;
    A.last_replay = up;
    A.saved = SET;
    replay_start(up);
}
void app_data(const race_t *r, const season_t *y, int64_t up) {
    up -= A.skew;
    bool fresh = r->last.round != R->last.round || r->last.y != R->last.y;
    R = Q = r; Y = y ? y : &NONE;
    A.race = A.manual = A.held = -1;
    A.tap_replay = false;
    A.page = P_COUNT; A.start = up;
    replay_start(up);
    if (fresh) A.level = -1;  // the plan starts again, after a race with its replay
}
void app_boot(int64_t up) { A.boot = up; }
void app_show(int page, int64_t up) { up -= A.skew; A.held = page; A.start = up; if (page == P_REPLAY) replay_start(up); }
void app_seek(float part) { P.rt = part * Q->t_end; P.intro_until = 0; P.cap = -1; P.ranked = false; P.speed = 1; }

static int current(void) { return A.held >= 0 ? A.held : A.manual >= 0 ? A.manual : A.tap_replay ? P_REPLAY : A.night ? P_COUNT : A.page; }
int app_race(void) { return A.race; }
int app_page(void) { return current(); }
static bool same_race(void) { int p = current(); return p == P_REPLAY || p == P_PODIUM; }  // replay and result belong together
static void go(int64_t up, int page) {
    bool same = same_race();
    A.manual = page; A.held = -1; A.tap_replay = false; A.manual_until = up + HOLD_MS; A.start = up;
    if (page == P_REPLAY) start_replay(up, same ? A.race : next_race()); else if (!same) show(-1);
}
static void gesture(int64_t up, int64_t real, int page) {
    int dx = A.lx - A.sx, dy = A.ly - A.sy;
    bool far = dx * dx + dy * dy > 1600, across = dx * dx > dy * dy;
    if (A.off || A.wake) { A.off = A.wake = false; A.start = up; return; }  // this touch only wakes the screen
    if (!far) { int race = same_race() ? A.race : next_race(); A.manual = -1; A.held = -1; A.tap_replay = true; A.start = up; start_replay(up, race); }
    else if (across) {
        for (int i = 0; i < P_PAGES; i++) { page = (page + (dx < 0 ? 1 : P_PAGES - 1)) % P_PAGES; if (SET.pages >> page & 1) break; }
        go(up, page);
        A.hint_until = up + 2200;
    } else if (dy > 0) { A.menu = true; menu_open(real, page); }
}
static float boot_picture(int64_t real) {
    float p = (real - A.boot) / 3200.0f;
    ring(TRACK, 3); arc(in_out(clamp01(p / 0.7f)), RED, 4);
    gfx_alpha(in_out(clamp01((p - 0.4f) / 0.4f)));
    mid(VERSION, C, 0, DIM, 500);
    gfx_alpha(1);
    return (0.15f + 0.85f * SET.bright / 100) * (1 - in_out(clamp01((p - 0.88f) / 0.12f)));
}
static bool night_now(int64_t now) {
    if (SET.night == NIGHT_NONE || !sys_clock_ok()) return false;  // a guessed clock must not switch the screen off
    int h = tz_civil(now / 1000 + tz_offset(ui_rule(), now / 1000)).hh;
    return SET.from > SET.to ? h >= SET.from || h < SET.to : h >= SET.from && h < SET.to;
}
float app_frame(int64_t real, int64_t now, touch_t t) {
    float dt = real - A.up, light = 0.15f + 0.85f * SET.bright / 100;
    if (dt > 100) dt = 100;
    if (A.menu) A.skew += real - A.up;  // the page behind waits exactly where it was
    A.up = real;
    int64_t up = real - A.skew;
    A.now = now;
    gfx_begin();
    if (memcmp(&SET, &A.saved, sizeof SET)) {  // stored once the last change is two seconds old
        A.saved = SET;
        A.changed = real;
    }
    if (A.changed && real - A.changed > 2000) { A.changed = 0; sys_save(&SET); }
    if (A.boot && (real - A.boot > 3200 || t.down)) { A.boot = 0; A.start = up; }
    if (A.boot) return boot_picture(real);

    if (t.down) A.touched = real;
    if (SET.auto_update && sys_update(NULL, NULL) == UPD_READY && !A.menu && A.level != 2 && sys_clock_ok() && real - A.touched > 600000) {
        int h = tz_civil(now / 1000 + tz_offset(ui_rule(), now / 1000)).hh;
        if (h == 3 || h == 4) { A.touched = real; sys_restart(); }  // an update that came by itself starts at night, when nobody looks
    }
    if (A.menu) {
        int page = P_COUNT, race = A.race < 0 ? Y->n - 1 : A.race;
        menu_t m = menu_frame(real, now, dt, t, R, Y, &page, &race);
        if (m == MENU_OPEN) return light * menu_fade(real);
        A.menu = false;
        A.was_down = false;
        A.awake_until = up + HOLD_MS;
        A.start = up - (page == P_REPLAY ? 0 : 200);
        if (m == MENU_GOTO) go(up, page);
        else if (m == MENU_RACE) { go(up, P_REPLAY); start_replay(up, race); }
        else if (m == MENU_OFF) A.off = true;
        gfx_begin();
        return 0;
    }
    if (!SET.ready) {  // first start: language, Wi-Fi, time zone
        A.menu = true;
        menu_setup(real);
        gfx_begin();
        return 0;
    }
    int level = level_now(now);
    if (level != A.level) {
        if (level == 3) A.last_replay = -100 * DAY;  // fresh from the race: start with the replay
        A.level = level;
        advance(up, true);
    }
    bool night = night_now(now);
    if (night != A.night) { A.night = night; A.start = up; if (!night) advance(up, true); }
    bool asleep = A.night && up > A.awake_until;
    if (t.down) {
        if (!A.was_down) { A.sx = t.x; A.sy = t.y; A.wake = asleep && SET.night == NIGHT_DARK; }
        A.lx = t.x; A.ly = t.y;
        A.awake_until = up + HOLD_MS;
    } else if (A.was_down) gesture(up, real, current());
    A.was_down = t.down;
    if (A.off || A.menu) return 0;
    if (A.tap_replay || A.manual == P_REPLAY) A.awake_until = up + 8000;
    asleep = A.night && up > A.awake_until;
    if (asleep && SET.night == NIGHT_DARK && A.held < 0) return 0;
    if (asleep) light *= 0.28f;

    bool automatic = A.held < 0 && A.manual < 0 && !A.tap_replay;
    if (A.manual >= 0 && A.manual != P_REPLAY && up > A.manual_until) { A.manual = -1; show(-1); A.start = up; automatic = true; }
    if (automatic && !A.night && page_len() > 0 && up - A.start > page_len()) advance(up, false);
    int page = current();
    if (page == P_REPLAY && P.finished >= 0 && up - P.finished > 8000 && A.held < 0) {  // the finish stays for a moment
        if (automatic) advance(up, false);
        else { A.manual = -1; A.tap_replay = false; A.start = up; show(-1); }
        page = current();
        if (page == P_REPLAY) start_replay(up, next_race());
    }
    float e = up - A.start, len = automatic && !A.night ? page_len() : 0;
    if (page == P_REPLAY) len = P.finished >= 0 ? e + 8000 - (up - P.finished) : 0;
    if (page == P_COUNT) page_count(up, now);
    else if (page == P_PODIUM) page_podium(e);
    else if (page == P_WM) page_wm(e);
    else page_replay(up, dt);
    if (up < A.hint_until) {
        int n = __builtin_popcount(SET.pages);
        gfx_alpha(fminf(1, (A.hint_until - up) / 600.0f));
        for (int i = 0, k = 0; i < P_PAGES; i++) if (SET.pages >> i & 1) gfx_disc(C - (n - 1) * 7 + 14 * k++, 446, i == page ? 4 : 2.5f, i == page ? INK : RGB(85, 85, 85));
        gfx_alpha(1);
    }
    return light * in_out(clamp01(e / FADE)) * (len > 0 ? 1 - in_out(clamp01((e - (len - FADE)) / FADE)) : 1);
}
