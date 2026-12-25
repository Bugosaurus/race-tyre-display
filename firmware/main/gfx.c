#include "gfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void (*gfx_breathe)(void);
typedef struct { uint16_t cp, adv; int8_t x, y; uint8_t w, h; uint32_t off; } glyph_t;
typedef struct { uint16_t a, b; int16_t d; uint16_t pad; } kern_t;
typedef struct { uint16_t weight, size, nglyph, nkern; uint32_t glyphs, kerns, px, pad; } font_t;
static const uint8_t *s_file;
static const font_t *s_fonts;
static uint32_t s_nfonts;
static const uint8_t *s_more;  // the second file, same format
static uint32_t s_nmore;
int gfx_missing;

enum { DISC, LINE, ARC, TEXT, STROKE, BOX, TRI, CLOTH, GLOW, LAMP, CUP, HALO };
typedef struct {
    uint32_t hash;
    int16_t x0, y0, x1, y1;  // area it can touch, x1 and y1 excluded
    uint8_t type, alpha, font;
    uint16_t col;
    int16_t p[7];  // places in 1/8 pixel
    char s[60];
} cmd_t;
#define MAXCMD 256
#define MAXRECT 64
static cmd_t s_now[MAXCMD];
static int s_n;
static float s_alpha = 1;
static int s_top, s_bottom = SCR;
static struct { int n; bool valid; struct { uint32_t hash; int16_t x0, y0, x1, y1; } c[MAXCMD]; } s_old[2];
typedef struct { int x0, y0, x1, y1; } rect_t;

static bool pictures(void);
bool gfx_init(const uint8_t *f, uint32_t len) {
    if (len < 8 || memcmp(f, "RTF1", 4) || sizeof(glyph_t) != 12 || sizeof(font_t) != 24) return false;
    s_file = f;
    memcpy(&s_nfonts, f + 4, 4);
    s_fonts = (const font_t *)(f + 8);
    return pictures();
}
bool gfx_more(const uint8_t *f, uint32_t len) {
    if (len < 8 || memcmp(f, "RTF1", 4)) return false;
    s_more = f;
    memcpy(&s_nmore, f + 4, 4);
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
static const glyph_t *glyph(const uint8_t *file, const font_t *f, unsigned cp) {
    const glyph_t *g = (const glyph_t *)(file + f->glyphs);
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
// The letter and the pictures it belongs to. NULL if no file has it
static const glyph_t *find(const font_t *f, unsigned cp, const uint8_t **px) {
    const glyph_t *g = glyph(s_file, f, cp);
    if (g) { *px = s_file + f->px; return g; }
    for (uint32_t i = 0; i < s_nmore; i++) {
        const font_t *m = (const font_t *)(s_more + 8) + i;
        if (m->weight != f->weight || m->size != f->size) continue;
        if ((g = glyph(s_more, m, cp))) { *px = s_more + m->px; return g; }
    }
    gfx_missing++;
    return NULL;
}
static int width64(const font_t *f, const char *s) {
    int w = 0;
    unsigned prev = 0;
    const uint8_t *px;
    while (*s) {
        unsigned cp = next_cp(&s);
        const glyph_t *g = find(f, cp, &px);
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
    if (s[n]) { gfx_missing++; while (n && ((unsigned char)c->s[n - 1] & 0xC0) == 0x80) c->s[--n] = 0; if (n && (unsigned char)c->s[n - 1] >= 0xC0) c->s[--n] = 0; }
}

static inline void blend(uint16_t *p, uint32_t fg, int a) {  // a 0..32
    uint32_t bg = (*p | (uint32_t)*p << 16) & 0x07E0F81F;
    bg = (bg + (((fg - bg) * a + 0x02008010) >> 5)) & 0x07E0F81F;  // rounded, or faint text turns green
    *p = (uint16_t)(bg | bg >> 16);
}
static inline uint32_t spread(uint16_t c) { return (c | (uint32_t)c << 16) & 0x07E0F81F; }

static void paint_text(uint16_t *fb, const cmd_t *c, rect_t r) {
    const font_t *f = &s_fonts[c->font];
    const uint8_t *px;
    uint32_t fg = spread(c->col);
    int pen = c->p[0] * 8, fy = c->p[1] & 7, base = c->p[1] >> 3;
    unsigned prev = 0;
    for (const char *s = c->s; *s;) {
        unsigned cp = next_cp(&s);
        const glyph_t *g = find(f, cp, &px);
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

// ---------- pictures. No image files: a coarse map of brightness, one value every four pixels, is drawn out smoothly.
// The panel knows 32 steps per colour, so the steps between are mixed with a fine dot pattern
#define GRID 121
#define HALO0 39601  // 199 squared
#define HALO1 52441  // 229 squared
static const uint8_t BAYER[64] = {0, 32, 8, 40, 2, 34, 10, 42, 48, 16, 56, 24, 50, 18, 58, 26, 12, 44, 4, 36, 14, 46, 6, 38, 60, 28, 52, 20, 62, 30, 54, 22, 3, 35, 11, 43, 1, 33, 9, 41, 51, 19, 59, 27, 49, 17, 57, 25, 15, 47, 7, 39, 13, 45, 5, 37, 63, 31, 55, 23, 61, 29, 53, 21};
static uint8_t (*s_map)[GRID][GRID];  // three moments of the flag, then the light of the lamps. Twice the brightness
typedef struct { int16_t u, h; uint8_t light; } spot_t;  // where a point of the map lies on the cloth, in 1/4096, and how much light falls there
static spot_t (*s_spot)[GRID];
static float s_sin[1025], s_fold[129], s_shine[257], s_asin[129];
static uint8_t s_led[6][6], s_halo[512], s_track[512];  // light and dark ring by squared distance from the middle
static int s_flag[3], s_rows[3], s_lit;
static float step3(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
static float bell(float x, float w) { x /= w; return expf(-x * x); }
static bool pictures(void) {
    if (!s_map && !(s_map = calloc(4, sizeof *s_map))) return false;
    if (!s_spot && !(s_spot = calloc(GRID, sizeof *s_spot))) return false;
    for (int j = 0; j < GRID; j++) for (int i = 0; i < GRID; i++) {
        float X = (i * 4 - 240) / 240.0f, Y = (j * 4 - 240) / 240.0f, q = X * X + Y * Y;
        if (q < 0.0576f || q > 1.06f) continue;  // black in the middle, and nothing to see outside the circle
        float x1 = X * 0.940f + Y * 0.342f, y1 = Y * 0.940f - X * 0.342f;  // hangs across the picture
        float z = 1 / (1 - 0.40f * x1 + 0.26f * y1);  // the far side runs away to the upper right
        s_spot[j][i] = (spot_t){(int16_t)lrintf(x1 * z * 4096), (int16_t)lrintf(y1 * z * 4096), (uint8_t)(156 * step3(0.24f, 0.98f, sqrtf(q)) * (0.26f + 0.74f * step3(1.15f, -1.0f, X * 0.75f + Y * 0.65f)))};
    }
    for (int i = 0; i <= 1024; i++) s_sin[i] = sinf(i * 6.2831853f / 1024);
    for (int i = 0; i <= 128; i++) s_fold[i] = 0.17f + 0.83f * powf(step3(-0.95f, 1.1f, (i - 64) / 45.0f), 1.35f);
    for (int i = 0; i <= 128; i++) s_asin[i] = asinf(i / 128.0f);
    for (int i = 0; i <= 256; i++) {  // what the polished cup mirrors, all around
        float a = (i - 128) / 64.0f;
        s_shine[i] = 0.07f + 0.95f * bell(a + 0.92f, 0.17f) + 0.30f * bell(a + 0.42f, 0.10f) + 0.42f * bell(a - 1.18f, 0.13f) + 0.10f * bell(a - 0.3f, 0.5f);
    }
    for (int i = 0; i < 512; i++) {
        float d = fabsf(sqrtf(HALO0 + i * 32 + 16) - 214), a = fmaxf(0, fminf(1, 3.5f - d)), b = 0.34f * expf(-d * d / 60) + 0.10f * fmaxf(0, 1 - d / 15);
        s_halo[i] = (uint8_t)(255 * fmaxf(a, b));
        s_track[i] = (uint8_t)(255 * fmaxf(0, fminf(1, 2 - d)));
    }
    for (int y = 0; y < 6; y++) for (int x = 0; x < 6; x++) s_led[y][x] = (uint8_t)(255 * step3(3.3f, 1.2f, sqrtf((x - 3) * (x - 3) + (y - 3) * (y - 3))));
    for (int i = 0; i < 3; i++) s_flag[i] = -1;
    s_lit = -1;
    return true;
}
static inline uint16_t dither(float r, float g, float b, int x, int y) {
    int d = BAYER[(y & 7) * 8 + (x & 7)], R = ((int)(r * 8) + d) >> 6, G = ((int)(g * 16) + d) >> 6, B = ((int)(b * 8) + d) >> 6;
    return (uint16_t)((R > 31 ? 31 : R) << 11 | (G > 63 ? 63 : G) << 5 | (B > 31 ? 31 : B));
}
static inline float wave(float x) {
    x *= 162.97466f;
    int i = (int)(x + 65536) - 65536;  // rounds down, and faster than floorf
    float f = x - i;
    i &= 1023;
    return s_sin[i] + (s_sin[i + 1] - s_sin[i]) * f;
}
// Huge cloth, seen from below and from the side, light only from the upper left
static void cloth_row(uint8_t *m, int j, const float *w) {
    for (int i = 0; i < GRID; i++) {
        const spot_t *o = &s_spot[j][i];
        if (!o->light) { m[i] = 0; continue; }
        float u = o->u * (1 / 4096.0f), h = o->h * (1 / 4096.0f);
        float p1 = u * 3.1f + h * 1.1f - w[0], p2 = u * 6.7f - h * 1.7f - w[1], p3 = u * 1.3f + h * 2.3f - w[2];
        h += 0.105f * wave(p1) + 0.03f * wave(p2); u += 0.05f * wave(p3);
        float slope = 0.72f * wave(p1 + 1.5707963f) + 0.42f * wave(p2 + 1.5707963f) + 0.22f * wave(p3 + 1.5707963f);
        float c = 0.5f + wave(u * 7.9f + 0.6f) * wave(h * 7.9f + 0.35f) * 9;
        c = c < 0 ? 0 : c > 1 ? 1 : c;
        m[i] = (uint8_t)(o->light * s_fold[(int)(slope * 45 + 64.5f)] * (0.07f + 0.93f * c));
    }
}
static void cloth(int k, int rows) {  // moment k, up to that row
    int s = k % 3;
    if (s_flag[s] != k) { s_flag[s] = k; s_rows[s] = 0; }
    if (s_rows[s] >= rows) return;
    double t = k * 0.24 * 0.42;  // counted in double: the display runs for months
    float w[3] = {(float)fmod(t * 2.1, 6.283185307179586), (float)fmod(t * 3.3 - 1.3, 6.283185307179586), (float)fmod(t * 1.2, 6.283185307179586)};
    for (; s_rows[s] < rows; s_rows[s]++) cloth_row(s_map[s][s_rows[s]], s_rows[s], w);
}
void gfx_flag(int64_t ms, float a) {
    // four moments a second are worked out, a few rows per frame. Every frame shows its own mix of two of them,
    // so the cloth moves exactly as often as the display does
    int k = (int)(ms / 240 % 1500000000), part = (int)(ms % 240);
    cloth(k, GRID); cloth(k + 1, GRID); cloth(k + 2, GRID * (part + 60) / 240 > GRID ? GRID : GRID * (part + 60) / 240);
    float was = s_alpha;
    s_alpha *= a;
    for (int y = 0; y < SCR; y += 32) {  // in bands as wide as the circle, the corners are never seen
        float d = y < 240 ? 240 - (y + 32) : y - 240, x = sqrtf(240 * 240 - fmaxf(0, d) * fmaxf(0, d));
        int l = (int)(240 - x) & ~3;
        cmd_t *c = add(CLOTH, 0, l, y, SCR - l, y + 32);
        if (c) { c->p[0] = k & 0x7FFF; c->p[1] = part * 64 / 240; c->p[2] = k % 3; c->p[3] = (k + 1) % 3; }
    }
    s_alpha = was;
}
// Two pieces per band, left and right of the middle, so that only the ring itself is painted
void gfx_halo(float on) {
    for (int y = 0; y < SCR; y += 32) {
        float nr = y < 240 ? 208 - y : y - 240, fr = y < 240 ? 240 - y : y - 208;
        nr = fmaxf(0, nr);
        if (nr >= 229) continue;
        float o = sqrtf(229 * 229 - nr * nr), i = fr < 199 ? sqrtf(199 * 199 - fr * fr) : 0;
        for (int k = 0; k < (i > 0 ? 2 : 1); k++) {
            cmd_t *c = i > 0 ? k ? add(HALO, 0, 240 + i, y, 240 + o, y + 32) : add(HALO, 0, 240 - o, y, 240 - i, y + 32) : add(HALO, 0, 240 - o, y, 240 + o, y + 32);
            if (c) c->p[0] = (int16_t)(on * 256 + 0.5f);
        }
    }
}
#define LAMP_X(i) (96 + (i) / 2 * 72)
#define LAMP_Y(i) (230 + (i) % 2 * 68)
void gfx_glow(int n) {
    if (n <= 0) return;
    if (n != s_lit) {
        s_lit = n;
        for (int j = 0; j < GRID; j++) for (int i = 0; i < GRID; i++) {
            float v = 0;
            for (int k = 0; k < n * 2; k++) { float dx = i * 4 - LAMP_X(k), dy = j * 4 - LAMP_Y(k), l = sqrtf(dx * dx + dy * dy); v += 34 * expf(l / -34) + 9 * expf(l / -120); }
            s_map[3][j][i] = (uint8_t)fminf(255, v * 2);
        }
    }
    cmd_t *c = add(GLOW, 0, 0, 0, SCR, SCR);
    if (c) { c->p[0] = n; c->p[2] = c->p[3] = 3; }
}
void gfx_lamp(int i, bool on) {
    cmd_t *c = add(LAMP, on, LAMP_X(i) - 29, LAMP_Y(i) - 29, LAMP_X(i) + 30, LAMP_Y(i) + 30);
    if (c) { c->p[0] = LAMP_X(i); c->p[1] = LAMP_Y(i); }
}
#define CUP_S 0.76f
void gfx_cup(float x, float y, float turn) {
    cmd_t *c = add(CUP, 0, x - 24, y, x + 24, y + 98);
    if (c) { c->p[0] = (int16_t)x; c->p[1] = (int16_t)y; c->p[2] = (int16_t)lrintf(turn * 64); }
}
static void paint_map(uint16_t *fb, const cmd_t *c, rect_t r) {
    const uint8_t (*A)[GRID] = (const void *)s_map[c->p[2]], (*B)[GRID] = (const void *)s_map[c->p[3]];
    int m = c->p[1], n[2][GRID], i0 = r.x0 >> 2, i1 = ((r.x1 - 1) >> 2) + 1, row = -1;
    uint16_t col[64];
    for (int v = 0; v < 64; v++) { int q = v > 31 ? 31 : v; col[v] = (uint16_t)(c->type == GLOW ? q << 11 : q << 11 | q << 6 | q); }
    for (int y = r.y0; y < r.y1; y++) {
        int j = y >> 2, f = y & 3;
        if (j != row) {
            row = j;
            for (int k = 0; k < 2; k++) for (int i = i0; i <= i1; i++) n[k][i] = (A[j + k][i] * (64 - m) + B[j + k][i] * m) * c->alpha;
        }
        const uint8_t *d = &BAYER[(y & 7) * 8];
        uint16_t *o = &fb[y * SCR];
        int b = (n[0][i0] * (4 - f) + n[1][i0] * f) >> 5;
        for (int i = i0; i < i1; i++) {
            int a = b;
            b = (n[0][i + 1] * (4 - f) + n[1][i + 1] * f) >> 5;
            if (!(a | b)) continue;
            int x = i * 4, v = a * 4, s = b - a;
            const uint8_t *e = d + (x & 4);
            if (x >= r.x0 && x + 4 <= r.x1) {
                o[x] = col[((v >> 8) + e[0]) >> 6]; v += s;
                o[x + 1] = col[((v >> 8) + e[1]) >> 6]; v += s;
                o[x + 2] = col[((v >> 8) + e[2]) >> 6]; v += s;
                o[x + 3] = col[((v >> 8) + e[3]) >> 6];
            } else for (int k = 0; k < 4; k++, v += s) if (x + k >= r.x0 && x + k < r.x1) o[x + k] = col[((v >> 8) + e[k]) >> 6];
        }
    }
}
static int isqrt(int v) { return v <= 0 ? 0 : (int)sqrtf(v); }
static void paint_halo(uint16_t *fb, const cmd_t *c, rect_t r) {
    // the colour at each distance, already with the four mixes the dot pattern can make of it. Worked out once per picture
    static uint16_t mixed[512][4];
    static int made = -1;
    if (made != c->p[0]) {
        made = c->p[0];
        for (int i = 0; i < 512; i++) for (int k = 0; k < 4; k++) {
            int v = s_halo[i] * made >> 8, t = s_track[i] * 29 / 255, e = k * 16 + 8;  // yellow light, or at least the dark ring
            int R = v > t ? v : t, G = v * 212 / 255 > t ? v * 212 / 255 : t, B = t * (255 - v) / 255;
            R = (R * 8 + e) >> 6; G = (G * 16 + e) >> 6; B = (B * 8 + e) >> 6;
            mixed[i][k] = (uint16_t)((R > 31 ? 31 : R) << 11 | (G > 63 ? 63 : G) << 5 | (B > 31 ? 31 : B));
        }
    }
    for (int y = r.y0; y < r.y1; y++) {
        const uint8_t *d = &BAYER[(y & 7) * 8];
        uint16_t *o = &fb[y * SCR];
        int dy = (y - 240) * (y - 240), out = isqrt(HALO1 - dy), in = isqrt(HALO0 - dy);
        if (dy >= HALO1) continue;
        for (int k = 0; k < 2; k++) {  // left piece, right piece
            int a = k ? 240 + (in ? in + 1 : 0) : 240 - out, b = k ? 240 + out + 1 : 240 - in;
            if (a < r.x0) a = r.x0;
            if (b > r.x1) b = r.x1;
            int q = (a - 240) * (a - 240) + dy - HALO0, step = 2 * (a - 240) + 1;
            for (int x = a; x < b; x++, q += step, step += 2) if (q >= 0) o[x] = mixed[q >> 5][d[x & 7] >> 4];
        }
    }
}
static void paint_lamp(uint16_t *fb, const cmd_t *c, rect_t r) {  // a field of small LEDs, as on the real thing
    for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) {
        int dx = x - c->p[0], dy = y - c->p[1], d2 = dx * dx + dy * dy;
        if (d2 > 812) continue;
        float led = s_led[(dy + 33) % 6][(dx + 33) % 6] / 255.0f, a = d2 < 756 ? 1 : fmaxf(0, fminf(1, 28.5f - sqrtf(d2)));
        uint16_t col;
        if (c->col) { float f = 1 - 0.35f * d2 / 784, f3 = f * f * f; col = dither(95 + 160 * led * f, 10 + 88 * led * f3, 6 + 64 * led * f3, x, y); }
        else col = dither(14 + 26 * led, 6 + 4 * led, 6 + 4 * led, x, y);
        blend(&fb[y * SCR + x], spread(col), (int)(a * c->alpha + 0.5f));
    }
}
// Turned like on a lathe: half the width at each height
static float cup_half(float y) {
    static const float P[][2] = {{0, 27}, {2, 28}, {5, 27}, {20, 25.5f}, {38, 21}, {52, 14}, {60, 7.5f}, {66, 4}, {71, 3.2f}, {74, 6}, {77, 6}, {80, 3.2f}, {92, 3.4f}, {100, 6}, {105, 13}, {108, 19}, {109, 21}, {111, 21}, {112, 24}, {126, 24}, {127, 23}};
    if (y <= 0) return P[0][1];
    for (unsigned k = 1; k < sizeof P / sizeof *P; k++) if (y <= P[k][0]) return P[k - 1][1] + (P[k][1] - P[k - 1][1]) * (y - P[k - 1][0]) / (P[k][0] - P[k - 1][0]);
    return 0;
}
static void paint_cup(uint16_t *fb, const cmd_t *c, rect_t r) {
    for (int y = r.y0; y < r.y1; y++) {
        float h = (y - c->p[1]) / CUP_S, w = cup_half(h) * CUP_S, t = (cup_half(fminf(126, h + 2)) - cup_half(h - 2)) / 8;
        if (w <= 0) continue;
        t = 1 - 0.8f * fmaxf(-0.5f, fminf(0.5f, t));
        bool stone = h > 111;  // the base
        for (int x = r.x0; x < r.x1; x++) {
            float dx = x + 0.5f - c->p[0], in = fminf(1, w + 0.5f - fabsf(dx));
            if (in <= 0) continue;
            float n = fminf(1, fabsf(dx) / w), a = s_asin[(int)(n * 128)];
            int k = (int)((dx < 0 ? -a : a) * 64 + c->p[2] + 128.5f);
            float v = s_shine[k < 0 ? 0 : k > 256 ? 256 : k] * t;
            if (h < 3 || (h > 73 && h < 78)) v = v * 0.7f + 0.28f;
            if (stone) v = v * 0.35f + (h < 113 ? 0.25f : 0);
            v *= in;
            float q = c->alpha / 32.0f, R = fminf(1, v * 1.02f) * q, G = fminf(1, v * 0.92f + v * v * 0.12f) * q, B = fminf(1, v * 0.62f + v * v * 0.45f) * q;
            fb[y * SCR + x] = stone ? dither(190 * R, 175 * G, 160 * B, x, y) : dither(255 * R, 214 * G, 150 * B, x, y);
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
    if (c->type == CLOTH || c->type == GLOW) { paint_map(fb, c, r); return; }
    if (c->type == HALO) { paint_halo(fb, c, r); return; }
    if (c->type == LAMP) { paint_lamp(fb, c, r); return; }
    if (c->type == CUP) { paint_cup(fb, c, r); return; }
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
    int total = 0, all = 0, due = 0;
    for (int k = 0; k < s_nr; k++) all += area(s_r[k]);
    for (int k = 0; k < s_nr; k++)
        for (int y = s_r[k].y0; y < s_r[k].y1; y += 16) {  // strips keep the work in the cache
            rect_t r = {s_r[k].x0, y, s_r[k].x1, y + 16 < s_r[k].y1 ? y + 16 : s_r[k].y1};
            for (int j = r.y0; j < r.y1; j++) memset(&fb[j * SCR + r.x0], 0, (r.x1 - r.x0) * 2);
            for (int i = 0; i < s_n; i++) paint(fb, &s_now[i], r);
            total += area(r);
            due += area(r);
            if (gfx_breathe && all > 40000 && due > 7680) { gfx_breathe(); due = 0; }  // leaves the memory to the display for a moment
        }
    s_old[b].n = s_n;
    s_old[b].valid = true;
    for (int i = 0; i < s_n; i++) {
        s_old[b].c[i].hash = s_now[i].hash;
        s_old[b].c[i].x0 = s_now[i].x0; s_old[b].c[i].y0 = s_now[i].y0; s_old[b].c[i].x1 = s_now[i].x1; s_old[b].c[i].y1 = s_now[i].y1;
    }
    return total;
}
