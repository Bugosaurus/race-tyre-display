// Pages and behaviour, the same as in the simulator. Plain C, so it also runs on a PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "race.h"
#ifndef VERSION
#define VERSION "v0"  // the build sets it from version.txt
#endif
typedef struct { bool down; int x, y; } touch_t;
void app_init(const race_t *r, const season_t *s, int64_t up_ms);
void app_data(const race_t *r, const season_t *s, int64_t up_ms);  // new data while it runs; the old pointers are free afterwards
// Lists one frame. up_ms: time since start, now_ms: clock in ms UTC. Returns the light, 0..1
float app_frame(int64_t up_ms, int64_t now_ms, touch_t t);
enum { P_COUNT, P_REPLAY, P_PODIUM, P_WM, P_PAGES };
void app_boot(int64_t up_ms);            // the short picture after a start
void app_show(int page, int64_t up_ms);  // for tests: holds this page
int app_race(void);                      // its place in the season, -1: the main file
int app_page(void);                      // the page that is shown
void app_seek(float part);               // for tests: place in the replay
