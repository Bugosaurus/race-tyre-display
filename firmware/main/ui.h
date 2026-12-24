// Shared by the pages and the menu: settings, texts, colours and text that fits
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gfx.h"
#include "race.h"
#define C 240.0f
#define RING 214.0f
#define TRACK RGB(29, 29, 31)
#define RED RGB(255, 59, 47)
#define INK RGB(244, 241, 234)
#define DIM RGB(109, 106, 100)
#define FAINT RGB(58, 57, 54)
#define YEL RGB(255, 212, 0)
#define GOLD RGB(217, 180, 74)
#define SKY RGB(79, 179, 255)  // the favourite driver, away from red (lead) and yellow (overtake)
#define GRN RGB(25, 195, 125)

enum { NIGHT_DIM, NIGHT_DARK, NIGHT_NONE };
enum { FREQ_RARE, FREQ_NORMAL, FREQ_TAP };
enum { SPEED_CALM, SPEED_NORMAL, SPEED_FAST };
enum { SRC_AUTO, SRC_JOLPICA, SRC_OPENF1 };
#define SET_VERSION 1
typedef struct set { uint8_t version, lang, h24, bright, night, from, to, pages, freq, speed, source, auto_update; char fav[5], tz[32]; uint8_t ready; uint16_t season; uint32_t hide; } set_t;  // ready: the first questions are answered. pages: one bit per page. hide: one bit per round of that season
extern set_t SET;
void set_defaults(set_t *s);
bool race_on(const race_ref_t *r);            // may this race be replayed by itself?
void race_switch(const race_ref_t *r, bool on);
void set_check(set_t *s);  // whatever was stored, only sensible values stay

const char *ui_text(int key);
// Fills the places in a text: tf(b, sizeof b, T_lap, "adbd", 3, 58). Letter, then d, 2 (two digits) or s
const char *tf(char *b, int cap, int key, const char *spec, ...);
extern float ui_safe;  // text stays inside this radius
extern int ui_cut;     // counts texts that had to be shortened, for the test
extern char ui_cut_last[64];
void txt(const char *s, float x, float y, int step, uint16_t col, int w, align_t al);
void mid(const char *s, float y, int step, uint16_t col, int w);
float fit(const char *s, float x, float y, float max, int size, uint16_t col, int w, align_t al);
extern const int SCALE[5];
uint16_t mix(uint16_t col, float a);  // towards black
const char *ui_rule(void);            // rule of the chosen time zone
void ui_time(char *b, int cap, int64_t utc_s);
void ui_date(char *b, int cap, int y, int m, int d);

static inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static inline float in_out(float p) { return p < 0.5f ? 4 * p * p * p : 1 - powf(-2 * p + 2, 3) / 2; }
static inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
