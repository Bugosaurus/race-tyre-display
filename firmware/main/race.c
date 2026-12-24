#include "race.h"
#include <stdlib.h>
#include <string.h>

// ---------- a small JSON reader: turns the text into a flat list of tokens, never writes outside of it
typedef struct { char type; int start, end, next; } tok_t;  // next: index of the token after this whole value
typedef struct { const char *s; int len, pos, n, cap; tok_t *t; bool bad; } js_t;
static void ws(js_t *j) { while (j->pos < j->len && strchr(" \t\r\n", j->s[j->pos]) && j->s[j->pos]) j->pos++; }
static void value(js_t *j, int depth) {
    ws(j);
    if (j->bad || depth > 12 || j->pos >= j->len || j->n >= j->cap) { j->bad = true; return; }
    int me = j->n++;
    char c = j->s[j->pos];
    j->t[me].type = c; j->t[me].start = j->pos;
    if (c == '{' || c == '[') {
        char end = c == '{' ? '}' : ']';
        j->pos++;
        ws(j);
        if (j->pos < j->len && j->s[j->pos] == end) j->pos++;
        else for (;;) {
            value(j, depth + 1);
            ws(j);
            if (j->bad || j->pos >= j->len) { j->bad = true; return; }
            if (c == '{') {
                if (j->s[j->pos++] != ':') { j->bad = true; return; }
                value(j, depth + 1);
                ws(j);
                if (j->bad || j->pos >= j->len) { j->bad = true; return; }
            }
            char d = j->s[j->pos++];
            if (d == end) break;
            if (d != ',') { j->bad = true; return; }
        }
    } else if (c == '"') {
        j->pos++;
        while (j->pos < j->len && j->s[j->pos] != '"') j->pos += j->s[j->pos] == '\\' ? 2 : 1;
        if (j->pos >= j->len) { j->bad = true; return; }
        j->pos++;
    } else {
        while (j->pos < j->len && !strchr(",]} \t\r\n", j->s[j->pos])) j->pos++;
        if (j->pos == j->t[me].start) { j->bad = true; return; }
        j->t[me].type = c == '-' || (c >= '0' && c <= '9') ? '0' : c;
    }
    j->t[me].end = j->pos;
    j->t[me].next = j->n;
}
static int get(const js_t *j, int obj, const char *key) {
    if (obj < 0 || j->t[obj].type != '{') return -1;
    int kl = (int)strlen(key);
    for (int i = obj + 1; i < j->t[obj].next;) {
        const tok_t *k = &j->t[i];
        int v = k->next;
        if (k->end - k->start - 2 == kl && !memcmp(j->s + k->start + 1, key, kl)) return v;
        i = j->t[v].next;
    }
    return -1;
}
static int num(const js_t *j, int v, int def) {
    if (v < 0 || j->t[v].type != '0') return def;
    char b[16] = {0};
    int n = j->t[v].end - j->t[v].start;
    memcpy(b, j->s + j->t[v].start, n < 15 ? n : 15);
    double d = atof(b);
    return d > 2e9 || d < -2e9 ? def : (int)d;
}
static void str(const js_t *j, int v, char *out, int cap) {
    out[0] = 0;
    if (v < 0 || j->t[v].type != '"') return;
    int n = 0;
    for (int i = j->t[v].start + 1; i < j->t[v].end - 1 && n < cap - 1; i++) {
        if (j->s[i] == '\\') i++;
        if (i < j->t[v].end - 1) out[n++] = j->s[i];
    }
    out[n] = 0;
}
#define EACH(j, arr, it) for (int it = (arr) < 0 || (j)->t[arr].type != '[' ? 0 : (arr) + 1, end_##it = it ? (j)->t[arr].next : 0; it < end_##it; it = (j)->t[it].next)

int64_t days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097LL + doe - 719468;
}
static int digits(const char *s, int n) {
    int v = 0;
    while (n--) { if (*s < '0' || *s > '9') return -1; v = v * 10 + *s++ - '0'; }
    return v;
}
static bool date(const char *s, int *y, int *m, int *d) {
    if (strlen(s) < 10) return false;
    *y = digits(s, 4); *m = digits(s + 5, 2); *d = digits(s + 8, 2);
    return *y > 1949 && *y < 2100 && *m >= 1 && *m <= 12 && *d >= 1 && *d <= 31;
}

static bool fill(race_t *r, const js_t *j) {
    char b[40];
    int o = get(j, 0, "next");
    str(j, get(j, o, "name"), r->next.name, sizeof r->next.name);
    str(j, get(j, o, "date"), b, sizeof b);
    r->next.valid = o >= 0 && r->next.name[0] && date(b, &r->next.y, &r->next.m, &r->next.d);
    r->next.round = num(j, get(j, o, "round"), 0);
    int v = get(j, o, "tentative");
    r->next.tentative = v >= 0 && j->t[v].type == 't';
    str(j, get(j, o, "race"), b, sizeof b);
    int y, m, d;
    if (strlen(b) >= 16 && date(b, &y, &m, &d) && digits(b + 11, 2) >= 0 && digits(b + 14, 2) >= 0) {
        r->next.timed = true;
        r->next.at = days_from_civil(y, m, d) * 86400 + digits(b + 11, 2) * 3600 + digits(b + 14, 2) * 60;
    }
    str(j, get(j, 0, "generated"), b, sizeof b);
    if (!date(b, &r->gen_y, &r->gen_m, &r->gen_d)) r->gen_y = 0;
    o = get(j, 0, "last");
    str(j, get(j, o, "name"), r->last.name, sizeof r->last.name);
    str(j, get(j, o, "date"), b, sizeof b);
    if (!date(b, &r->last.y, &r->last.m, &r->last.d)) return false;
    r->last.round = num(j, get(j, o, "round"), 0);
    v = get(j, o, "fastest");
    str(j, get(j, v, "c"), r->last.fast_c, sizeof r->last.fast_c);
    str(j, get(j, v, "time"), r->last.fast_time, sizeof r->last.fast_time);

    for (int pass = 0; pass < 2; pass++) {
        EACH(j, get(j, 0, "classification"), i) {
            int out = num(j, get(j, i, "out"), -1);
            if ((out >= 0) != pass || r->nresult == MAX_CARS) continue;
            result_t *x = &r->result[r->nresult++];
            str(j, get(j, i, "c"), x->c, sizeof x->c); str(j, get(j, i, "n"), x->n, sizeof x->n);
            x->p = num(j, get(j, i, "p"), 0); x->grid = num(j, get(j, i, "g"), 0); x->gap_ms = num(j, get(j, i, "gap_ms"), -1); x->down = num(j, get(j, i, "down"), 0); x->out = out;
            if (!pass) r->nfinish++;
        }
    }
    o = get(j, 0, "standings");
    r->st_round = num(j, get(j, o, "round"), 0); r->st_season = num(j, get(j, o, "season"), 0);
    EACH(j, get(j, o, "top"), i) {
        if (r->ntop == 40) break;
        standing_t *x = &r->top[r->ntop++];
        str(j, get(j, i, "c"), x->c, sizeof x->c); str(j, get(j, i, "n"), x->n, sizeof x->n);
        x->p = num(j, get(j, i, "p"), 0); x->pts = num(j, get(j, i, "pts"), 0); x->wins = num(j, get(j, i, "w"), 0);
    }

    o = get(j, 0, "replay");
    r->laps = num(j, get(j, o, "laps"), 0);
    if (r->laps < 1 || r->laps > MAX_LAPS) return false;
    EACH(j, get(j, o, "drivers"), i) {
        if (r->ncar == MAX_CARS) break;
        car_t *x = &r->car[r->ncar++];
        str(j, get(j, i, "c"), x->c, sizeof x->c); str(j, get(j, i, "n"), x->n, sizeof x->n);
        x->p = num(j, get(j, i, "p"), 0);
        str(j, get(j, i, "s"), b, sizeof b);
        x->retired = b[0] != 'F';
    }
    int k = 0;
    EACH(j, get(j, o, "lt"), i) {
        if (k == r->ncar) break;
        car_t *x = &r->car[k++];
        int32_t sum = 0;
        EACH(j, i, l) {
            int ms = num(j, l, 0);
            if (x->laps == MAX_LAPS || ms < 1000 || ms > 7200000) return false;
            x->cum[x->laps++] = sum += ms;
        }
    }
    EACH(j, get(j, o, "pit"), i) {
        if (j->t[i].type != '[' || j->t[i].next != i + 3) continue;
        int c = num(j, i + 1, -1), l = num(j, i + 2, -1);
        if (c >= 0 && c < r->ncar && l >= 0 && l <= MAX_LAPS) r->car[c].pit[l / 32] |= 1u << (l % 32);
    }
    EACH(j, get(j, o, "neutral"), i) {
        int l = num(j, i, -1);
        if (l >= 0 && l < MAX_LAPS + 2) r->neutral[l] = true;
    }
    for (int i = 0; i < r->ncar; i++)
        if (r->car[i].p == 1 && r->car[i].laps) r->t_end = r->car[i].cum[r->car[i].laps - 1] + 3000;
    if (!r->t_end || !r->nresult) return false;

    static const char *KIND[] = {"start", "lead", "neutral", "out", "fastest", "finish"};
    EACH(j, get(j, 0, "events"), i) {
        if (r->nev == MAX_EVENTS) break;
        event_t e = {0};
        str(j, get(j, i, "k"), b, sizeof b);
        int kind = 0;
        while (kind < 6 && strcmp(b, KIND[kind])) kind++;
        e.kind = kind; e.lap = num(j, get(j, i, "lap"), 0); e.gap_ms = num(j, get(j, i, "gap_ms"), 0);
        if (kind == 6 || e.lap < 1 || e.lap > r->laps) continue;
        str(j, get(j, i, "c"), e.c, sizeof e.c); str(j, get(j, i, "from"), e.from, sizeof e.from);
        str(j, get(j, i, "pit"), e.pit, sizeof e.pit); str(j, get(j, i, "t"), e.time, sizeof e.time);
        // the moment the first car completes that lap
        int32_t t = r->t_end;
        for (int q = 0; q < r->ncar; q++) if (r->car[q].laps >= e.lap && r->car[q].cum[e.lap - 1] < t) t = r->car[q].cum[e.lap - 1];
        e.t = kind == EV_START ? 6000 : kind == EV_OUT && e.lap == 1 ? 9000 : t;
        r->ev[r->nev++] = e;
    }
    return true;
}
int season_index(season_t *s, const char *text, size_t len) {
    s->n = 0;
    tok_t *t = malloc(sizeof(tok_t) * 12000);
    if (!t) return 0;
    for (size_t a = 0; a < len && s->n < MAX_RACES;) {
        const char *e = memchr(text + a, '\n', len - a);
        size_t n = e ? (size_t)(e - text) - a : len - a;
        js_t j = {.s = text + a, .len = (int)n, .cap = 12000, .t = t};
        race_ref_t *r = &s->r[s->n];
        char b[40];
        if (n > 20 && n < 200000) {
            value(&j, 0);
            int o = j.bad ? -1 : get(&j, 0, "last");
            str(&j, get(&j, o, "name"), r->name, sizeof r->name);
            str(&j, get(&j, o, "date"), b, sizeof b);
            r->round = num(&j, get(&j, o, "round"), 0);
            r->json = text + a; r->len = (int)n;
            if (o >= 0 && r->name[0] && date(b, &r->y, &r->m, &r->d) && get(&j, 0, "replay") >= 0) s->n++;
        }
        a += n + 1;
    }
    free(t);
    return s->n;
}
bool race_parse(race_t *r, const char *json, size_t len) {
    memset(r, 0, sizeof *r);
    if (len > 200000) return false;
    js_t j = {.s = json, .len = (int)len, .cap = (int)len / 2 + 8};
    if (j.cap > 12000) j.cap = 12000;
    j.t = malloc(sizeof(tok_t) * j.cap);
    if (!j.t) return false;
    value(&j, 0);
    bool ok = !j.bad && fill(r, &j);
    free(j.t);
    if (!ok) memset(r, 0, sizeof *r);
    return ok;
}
