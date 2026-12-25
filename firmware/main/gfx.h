// Small drawing layer for a black 480 x 480 screen. Every frame lists what should be on the screen; gfx_flush()
// compares that with what this frame buffer already shows and repaints only the parts that differ.
// Plain C, so it also runs on a PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define SCR 480
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
typedef enum { LEFT, CENTER, RIGHT } align_t;
bool gfx_init(const uint8_t *font_file, uint32_t len);
bool gfx_more(const uint8_t *font_file, uint32_t len);  // further letters, asked when the first file does not have one
extern int gfx_missing;                                 // letters no file has and texts cut off, for the test
void gfx_begin(void);
void gfx_alpha(float a);  // 0..1, for everything that follows
void gfx_disc(float x, float y, float r, uint16_t col);
void gfx_line(float x0, float y0, float x1, float y1, float w, uint16_t col);
void gfx_stroke(float x0, float y0, float x1, float y1, float w, uint16_t col);  // a line with round ends
void gfx_box(float x, float y, float w, float h, float r, uint16_t col);           // round corners
void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t col);
// Pictures worked out on the device. They cover what is below, so they come first
void gfx_flag(int64_t ms, float a);              // chequered flag in slow wind, dark in the middle
void gfx_halo(float on);                         // the ring in yellow with its light around it, 0 to 1
void gfx_glow(int n);                            // red light of the first n columns of start lights
void gfx_lamp(int i, bool on);                   // one of the ten start lights: column i / 2, upper or lower
void gfx_cup(float x, float y, float turn);      // the trophy, 97 high, x is its middle. turn moves the lights on it
void gfx_clip(int y0, int y1);  // only between these lines, for everything that follows
int gfx_count(void);            // number of shapes in this frame, 256 is the limit
void gfx_arc(float cx, float cy, float r, float w, float from, float to, uint16_t col);  // turns, clockwise from the top
float gfx_text_width(int weight, int size, const char *s);
void gfx_text(int weight, int size, float x, float y, align_t al, const char *s, uint16_t col);  // y is the middle of the line
int gfx_flush(int buffer, uint16_t *fb);  // returns the number of repainted pixels
void gfx_forget(void);                    // the next frame repaints everything
extern void (*gfx_breathe)(void);         // called during large repaints, so that the display output keeps its share of the memory
