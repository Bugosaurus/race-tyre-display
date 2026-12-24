#include "gfx.h"
#include <math.h>
#include <string.h>

void (*gfx_breathe)(void);
typedef struct { uint16_t cp, adv; int8_t x, y; uint8_t w, h; uint32_t off; } glyph_t;
typedef struct { uint16_t a, b; int16_t d; uint16_t pad; } kern_t;
typedef struct { uint16_t weight, size, nglyph, nkern; uint32_t glyphs, kerns, px, pad; } font_t;
static const uint8_t *s_file;
static const font_t *s_fonts;
static uint32_t s_nfonts;

enum { DISC, LINE, ARC, TEXT, STROKE, BOX, TRI };
typedef struct {
    uint32_t hash;
    int16_t x0, y0, x1, y1;  // area it can touch, x1 and y1 excluded
    uint8_t type, alpha, font;
    uint16_t col;
    int16_t p[7];  // places in 1/8 pixel
    char s[44];
} cmd_t;
#define MAXCMD 256
#define MAXRECT 64
static cmd_t s_now[MAXCMD];
static int s_n;
static float s_alpha = 1;
static int s_top, s_bottom = SCR;
static struct { int n; bool valid; struct { uint32_t hash; int16_t x0, y0, x1, y1; } c[MAXCMD]; } s_old[2];
typedef struct { int x0, y0, x1, y1; } rect_t;

bool gfx_init(const uint8_t *f, uint32_t len) {
    if (len < 8 || memcmp(f, "RTF1", 4) || sizeof(glyph_t) != 12 || sizeof(font_t) != 24) return false;
    s_file = f;
    memcpy(&s_nfonts, f + 4, 4);
    s_fonts = (const font_t *)(f + 8);
    return true;
}
void gfx_forget(void) { s_old[0].valid = s_old[1].valid = false; }
void gfx_begin(void) { s_n = 0; s_alpha = 1; s_top = 0; s_bottom = SCR; }
void gfx_clip(int y0, int y1) { s_top = y0 < 0 ? 0 : y0; s_bottom = y1 > SCR ? SCR : y1; }
int gfx_count(void) { return s_n; }
void gfx_alpha(float a) { s_alpha = a < 0 ? 0 : a > 1 ? 1 : a; }

static cmd_t *add(int type, uint16_t col, float x0, float y0, float x1, float y1) {
    int a = (int)(s_alpha * 32 + 0.5f);
    if (!a || s_n >= MAXCMD) return NULL;
    int ix0 = (int)floorf(x0), iy0 = (int)floorf(y0), ix1 = (int)ceilf(x1), iy1 = (int)ceilf(y1);
    if (ix0 < 0) ix0 = 0;
    if (iy0 < s_top) iy0 = s_top;
    if (ix1 > SCR) ix1 = SCR;
    if (iy1 > s_bottom) iy1 = s_bottom;
    if (ix0 >= ix1 || iy0 >= iy1) return NULL;
    cmd_t *c = &s_now[s_n++];
    memset(c, 0, sizeof *c);
    c->type = type; c->alpha = a; c->col = col;
    c->x0 = ix0; c->y0 = iy0; c->x1 = ix1; c->y1 = iy1;
    return c;
}
static int16_t q(float v) { return (int16_t)lrintf(v * 8); }

void gfx_disc(float x, float y, float r, uint16_t col) {
    cmd_t *c = add(DISC, col, x - r - 1, y - r - 1, x + r + 2, y + r + 2);
    if (c) { c->p[0] = q(x); c->p[1] = q(y); c->p[2] = q(r); }
}
void gfx_line(float x0, float y0, float x1, float y1, float w, uint16_t col) {
    float m = w / 2 + 1;
    cmd_t *c = add(LINE, col, fminf(x0, x1) - m, fminf(y0, y1) - m, fmaxf(x0, x1) + m + 1, fmaxf(y0, y1) + m + 1);
    if (c) { c->p[0] = q(x0); c->p[1] = q(y0); c->p[2] = q(x1); c->p[3] = q(y1); c->p[4] = q(w); }
}
void gfx_stroke(float x0, float y0, float x1, float y1, float w, uint16_t col) {
    float m = w / 2 + 1;
    cmd_t *c = add(STROKE, col, fminf(x0, x1) - m, fminf(y0, y1) - m, fmaxf(x0, x1) + m + 1, fmaxf(y0, y1) + m + 1);
    if (c) { c->p[0] = q(x0); c->p[1] = q(y0); c->p[2] = q(x1); c->p[3] = q(y1); c->p[4] = q(w); }
}
void gfx_box(float x, float y, float w, float h, float r, uint16_t col) {
    cmd_t *c = add(BOX, col, x - 1, y - 1, x + w + 1, y + h + 1);
    if (c) { c->p[0] = q(x + w / 2); c->p[1] = q(y + h / 2); c->p[2] = q(w / 2); c->p[3] = q(h / 2); c->p[4] = q(fminf(r, fminf(w, h) / 2)); }
}
void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t col) {
    if ((x1 - x0) * (y2 - y0) < (x2 - x0) * (y1 - y0)) { float t = x1; x1 = x2; x2 = t; t = y1; y1 = y2; y2 = t; }
    cmd_t *c = add(TRI, col, fminf(x0, fminf(x1, x2)) - 1, fminf(y0, fminf(y1, y2)) - 1, fmaxf(x0, fmaxf(x1, x2)) + 1, fmaxf(y0, fmaxf(y1, y2)) + 1);
    if (c) { c->p[0] = q(x0); c->p[1] = q(y0); c->p[2] = q(x1); c->p[3] = q(y1); c->p[4] = q(x2); c->p[5] = q(y2); }
}
// Cut into pieces, so that a growing arc only repaints its tip
void gfx_arc(float cx, float cy, float r, float w, float from, float to, uint16_t col) {
    const int N = r < 60 ? 4 : 40;
    if (to - from < 0.0005f) return;
    for (int k = (int)floorf(from * N + 0.001f); k < to * N - 0.001f; k++) {
        float a = fmaxf(from, (float)k / N) * 6.2831853f, b = fminf(to, (float)(k + 1) / N) * 6.2831853f;
        float ax = sinf(a), ay = -cosf(a), bx = sinf(b), by = -cosf(b), o = r + w / 2 + 1, i = r - w / 2 - 1, mid = (a + b) / 2;
        float mx = sinf(mid) * o, my = -cosf(mid) * o;
        float x0 = fminf(fminf(fminf(ax, bx) * o, fminf(ax, bx) * i), mx), x1 = fmaxf(fmaxf(fmaxf(ax, bx) * o, fmaxf(ax, bx) * i), mx);
        float y0 = fminf(fminf(fminf(ay, by) * o, fminf(ay, by) * i), my), y1 = fmaxf(fmaxf(fmaxf(ay, by) * o, fmaxf(ay, by) * i), my);
        cmd_t *c = add(ARC, col, cx + x0 - 1, cy + y0 - 1, cx + x1 + 2, cy + y1 + 2);
        if (!c) return;
        c->p[0] = q(cx); c->p[1] = q(cy); c->p[2] = q(r); c->p[3] = q(w);
        // directions of both ends, packed in 1/4096
        c->p[4] = (int16_t)lrintf(ax * 4096); c->p[5] = (int16_t)lrintf(ay * 4096); c->p[6] = (int16_t)lrintf(bx * 4096);
        int16_t e = (int16_t)lrintf(by * 4096);
        memcpy(c->s, &e, 2);
    }
}

static const font_t *font(int weight, int size) {
    for (uint32_t i = 0; i < s_nfonts; i++)
        if (s_fonts[i].weight == weight && s_fonts[i].size == size) return &s_fonts[i];
    for (uint32_t i = 0; i < s_nfonts; i++)
        if (s_fonts[i].size == size) return &s_fonts[i];
    return &s_fonts[0];
}
static unsigned next_cp(const char **s) {
    unsigned c = (unsigned char)*(*s)++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3F >> more;
    while (more-- && ((unsigned char)**s & 0xC0) == 0x80) c = c << 6 | ((unsigned char)*(*s)++ & 0x3F);
    return c;
}
static const glyph_t *glyph(const font_t *f, unsigned cp) {
    const glyph_t *g = (const glyph_t *)(s_file + f->glyphs);
    int lo = 0, hi = f->nglyph - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (g[m].cp == cp) return &g[m];
        if (g[m].cp < cp) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}
static int kern(const font_t *f, unsigned a, unsigned b) {
    const kern_t *k = (const kern_t *)(s_file + f->kerns);
    uint32_t want = a << 16 | b;
    int lo = 0, hi = f->nkern - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        uint32_t v = (uint32_t)k[m].a << 16 | k[m].b;
        if (v == want) return k[m].d;
        if (v < want) lo = m + 1; else hi = m - 1;
    }
    return 0;
}
static int width64(const font_t *f, const char *s) {
    int w = 0;
    unsigned prev = 0;
    while (*s) {
        unsigned cp = next_cp(&s);
        const glyph_t *g = glyph(f, cp);
        if (!g) continue;
        w += g->adv + (prev ? kern(f, prev, cp) : 0);
        prev = cp;
    }
    return w;
}
float gfx_text_width(int weight, int size, const char *s) { return width64(font(weight, size), s) / 64.0f; }
void gfx_text(int weight, int size, float x, float y, align_t al, const char *s, uint16_t col) {
    const font_t *f = font(weight, size);
    float w = width64(f, s) / 64.0f;
    x -= al == CENTER ? w / 2 : al == RIGHT ? w : 0;
    float base = y + size * 0.3333f;
    cmd_t *c = add(TEXT, col, x - 2, base - size, x + w + 3, base + size * 0.3f + 1);
    if (!c) return;
    c->font = (uint8_t)(f - s_fonts);
    c->p[0] = q(x); c->p[1] = q(base);
    strncpy(c->s, s, sizeof c->s - 1);
    int n = (int)strlen(c->s);  // never cut a letter in half
    if (s[n]) { while (n && ((unsigned char)c->s[n - 1] & 0xC0) == 0x80) c->s[--n] = 0; if (n && (unsigned char)c->s[n - 1] >= 0xC0) c->s[--n] = 0; }
}

static inline void blend(uint16_t *p, uint32_t fg, int a) {  // a 0..32
    uint32_t bg = (*p | (uint32_t)*p << 16) & 0x07E0F81F;
    bg = (bg + (((fg - bg) * a + 0x02008010) >> 5)) & 0x07E0F81F;  // rounded, or faint text turns green
    *p = (uint16_t)(bg | bg >> 16);
}
static inline uint32_t spread(uint16_t c) { return (c | (uint32_t)c << 16) & 0x07E0F81F; }

static void paint_text(uint16_t *fb, const cmd_t *c, rect_t r) {
    const font_t *f = &s_fonts[c->font];
    const uint8_t *px = s_file + f->px;
    uint32_t fg = spread(c->col);
    int pen = c->p[0] * 8, fy = c->p[1] & 7, base = c->p[1] >> 3;
    unsigned prev = 0;
    for (const char *s = c->s; *s;) {
        unsigned cp = next_cp(&s);
        const glyph_t *g = glyph(f, cp);
        if (!g) continue;
        if (prev) pen += kern(f, prev, cp);
        prev = cp;
        int gx = (pen >> 6) + g->x, fx = (pen & 63) >> 3, gy = base + g->y, stride = (g->w + 1) / 2;
        pen += g->adv;
        const uint8_t *gp = px + g->off;
#define COV(i, j) ((i) < 0 || (j) < 0 || (i) >= g->w || (j) >= g->h ? 0 : (gp[(j) * stride + ((i) >> 1)] >> (((i) & 1) * 4)) & 15)
        int x0 = gx > r.x0 ? gx : r.x0, x1 = gx + g->w + 1 < r.x1 ? gx + g->w + 1 : r.x1;
        int y0 = gy > r.y0 ? gy : r.y0, y1 = gy + g->h + 1 < r.y1 ? gy + g->h + 1 : r.y1;
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                int i = x - gx, j = y - gy;
                // shifted by a fraction of a pixel, so that moving text glides
                int v = (COV(i, j) * (8 - fx) + COV(i - 1, j) * fx) * (8 - fy);
                if (fy) v += (COV(i, j - 1) * (8 - fx) + COV(i - 1, j - 1) * fx) * fy;
                if (!v) continue;
                blend(&fb[y * SCR + x], fg, (v * c->alpha + 480) / 960);
            }
    }
}
static void paint(uint16_t *fb, const cmd_t *c, rect_t r) {
    if (r.x0 < c->x0) r.x0 = c->x0;
    if (r.y0 < c->y0) r.y0 = c->y0;
    if (r.x1 > c->x1) r.x1 = c->x1;
    if (r.y1 > c->y1) r.y1 = c->y1;
    if (r.x0 >= r.x1 || r.y0 >= r.y1) return;
    if (c->type == TEXT) { paint_text(fb, c, r); return; }
    uint32_t fg = spread(c->col);
    float al = c->alpha;
    if (c->type == LINE) {
        float x0 = c->p[0] / 8.0f, y0 = c->p[1] / 8.0f, dx = c->p[2] / 8.0f - x0, dy = c->p[3] / 8.0f - y0, hw = c->p[4] / 16.0f, len = sqrtf(dx * dx + dy * dy);
        if (len < 0.01f) return;
        dx /= len; dy /= len;
        for (int y = r.y0; y < r.y1; y++)
            for (int x = r.x0; x < r.x1; x++) {
                float px = x + 0.5f - x0, py = y + 0.5f - y0, t = px * dx + py * dy, d = fabsf(px * dy - py * dx);
                float a = fminf(hw + 0.5f - d, 1), e = fminf(fminf(t, len - t) + 0.5f, 1);
                if (a > 0 && e > 0) blend(&fb[y * SCR + x], fg, (int)(a * e * al + 0.5f));
            }
        return;
    }
    if (c->type == STROKE || c->type == BOX || c->type == TRI) {  // distance to the edge in pixels, positive is inside
        float p[7];
        for (int i = 0; i < 7; i++) p[i] = c->p[i] / 8.0f;
        float dx = p[2] - p[0], dy = p[3] - p[1], len2 = dx * dx + dy * dy, il = len2 > 1e-4f ? 1 / len2 : 0, n[3][3];
        if (c->type == TRI)
            for (int i = 0; i < 3; i++) {
                float ax = p[i * 2], ay = p[i * 2 + 1], ex = p[(i * 2 + 2) % 6] - ax, ey = p[(i * 2 + 3) % 6] - ay, l = sqrtf(ex * ex + ey * ey);
                if (l < 0.01f) return;
                n[i][0] = -ey / l; n[i][1] = ex / l; n[i][2] = -(n[i][0] * ax + n[i][1] * ay);
            }
        for (int y = r.y0; y < r.y1; y++)
            for (int x = r.x0; x < r.x1; x++) {
                float px = x + 0.5f, py = y + 0.5f, d;
                if (c->type == BOX) {
                    float ex = fabsf(px - p[0]) - p[2] + p[4], ey = fabsf(py - p[1]) - p[3] + p[4];
                    d = ex > 0 && ey > 0 ? p[4] - sqrtf(ex * ex + ey * ey) : p[4] - (ex > ey ? ex : ey);
                } else if (c->type == TRI) {
                    d = 1e9f;
                    for (int i = 0; i < 3; i++) { float e = n[i][0] * px + n[i][1] * py + n[i][2]; if (e < d) d = e; }
                } else {
                    float t = ((px - p[0]) * dx + (py - p[1]) * dy) * il;
                    t = t < 0 ? 0 : t > 1 ? 1 : t;
                    float ex = px - p[0] - t * dx, ey = py - p[1] - t * dy;
                    d = p[4] / 2 - sqrtf(ex * ex + ey * ey);
                }
                if (d > -0.5f) blend(&fb[y * SCR + x], fg, d >= 0.5f ? c->alpha : (int)((d + 0.5f) * al + 0.5f));
            }
        return;
    }
    // discs and arcs: whole numbers decide which pixels matter, the root is only taken on the edge
    int cx = c->p[0], cy = c->p[1], ro = c->p[2] + (c->type == ARC ? c->p[3] / 2 : 0), ri = c->type == ARC ? c->p[2] - c->p[3] / 2 : 0;
    int out = (ro + 4) * (ro + 4), full = ro > 4 ? (ro - 4) * (ro - 4) : 0, in = ri > 4 ? (ri - 4) * (ri - 4) : 0, infull = c->type == ARC ? (ri + 4) * (ri + 4) : 0;
    int16_t e = 0;
    if (c->type == ARC) memcpy(&e, c->s, 2);
    for (int y = r.y0; y < r.y1; y++) {
        int dy = y * 8 + 4 - cy;
        for (int x = r.x0; x < r.x1; x++) {
            int dx = x * 8 + 4 - cx, d2 = dx * dx + dy * dy;
            if (d2 >= out || d2 < in) continue;
            if (c->type == ARC && (c->p[4] * dy - c->p[5] * dx < 0 || c->p[6] * dy - e * dx >= 0)) continue;
            int a = c->alpha;
            if (d2 > full || d2 < infull) {
                float d = sqrtf((float)d2) / 8, v = ro / 8.0f + 0.5f - d;
                if (c->type == ARC) v = fminf(v, d - ri / 8.0f + 0.5f);
                a = v <= 0 ? 0 : v >= 1 ? c->alpha : (int)(v * al + 0.5f);
            }
            if (a) blend(&fb[y * SCR + x], fg, a);
        }
    }
}

static rect_t s_r[MAXRECT];
static int s_nr;
static int area(rect_t r) { return (r.x1 - r.x0) * (r.y1 - r.y0); }
static rect_t join(rect_t a, rect_t b) {
    return (rect_t){a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1};
}
static void dirty(rect_t r) {
    for (int i = 0; i < s_nr; i++) {
        rect_t j = join(r, s_r[i]);
        if (area(j) <= area(r) + area(s_r[i])) {  // cheaper as one
            r = j;
            s_r[i] = s_r[--s_nr];
            i = -1;
        }
    }
    if (s_nr == MAXRECT) { s_nr = 1; s_r[0] = (rect_t){0, 0, SCR, SCR}; return; }
    s_r[s_nr++] = r;
}
int gfx_flush(int b, uint16_t *fb) {
    static bool kept[MAXCMD];
    for (int i = 0; i < s_n; i++) {
        cmd_t *c = &s_now[i];
        uint32_t h = 2166136261u;
        c->hash = 0;
        const uint8_t *p = (const uint8_t *)c;
        for (unsigned k = 0; k < sizeof *c; k++) h = (h ^ p[k]) * 16777619u;
        c->hash = h;
    }
    s_nr = 0;
    if (!s_old[b].valid) dirty((rect_t){0, 0, SCR, SCR});
    else {
        memset(kept, 0, sizeof kept);
        for (int i = 0; i < s_n; i++) {
            int n = s_old[b].n, f = -1;
            for (int k = 0; k < n; k++) {  // mostly at the same place in the list
                int j = (i + k) % n;
                if (!kept[j] && s_old[b].c[j].hash == s_now[i].hash) { f = j; break; }
            }
            if (f >= 0) kept[f] = true;
            else dirty((rect_t){s_now[i].x0, s_now[i].y0, s_now[i].x1, s_now[i].y1});
        }
        for (int j = 0; j < s_old[b].n; j++)
            if (!kept[j]) dirty((rect_t){s_old[b].c[j].x0, s_old[b].c[j].y0, s_old[b].c[j].x1, s_old[b].c[j].y1});
    }
    int total = 0;
    for (int k = 0; k < s_nr; k++)
        for (int y = s_r[k].y0; y < s_r[k].y1; y += 16) {  // strips keep the work in the cache
            rect_t r = {s_r[k].x0, y, s_r[k].x1, y + 16 < s_r[k].y1 ? y + 16 : s_r[k].y1};
            for (int j = r.y0; j < r.y1; j++) memset(&fb[j * SCR + r.x0], 0, (r.x1 - r.x0) * 2);
            for (int i = 0; i < s_n; i++) paint(fb, &s_now[i], r);
            total += area(r);
            if (gfx_breathe && area(s_r[k]) > 40000) gfx_breathe();
        }
    s_old[b].n = s_n;
    s_old[b].valid = true;
    for (int i = 0; i < s_n; i++) {
        s_old[b].c[i].hash = s_now[i].hash;
        s_old[b].c[i].x0 = s_now[i].x0; s_old[b].c[i].y0 = s_now[i].y0; s_old[b].c[i].x1 = s_now[i].x1; s_old[b].c[i].y1 = s_now[i].y1;
    }
    return total;
}
