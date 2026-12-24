// Settings on the display itself. One rule: a tap takes effect at once, the button at the bottom takes you back.
#pragma once
#include "app.h"
typedef enum { MENU_OPEN, MENU_CLOSED, MENU_GOTO, MENU_RACE, MENU_OFF } menu_t;
void menu_open(int64_t up, int page);
void menu_setup(int64_t up);  // the questions of the first start; sets SET.ready at the end
// Lists one frame. race: in the race that is shown, as its place in the season; out with MENU_RACE the chosen one
menu_t menu_frame(int64_t up, int64_t now, float dt, touch_t t, const race_t *r, const season_t *s, int *page, int *race);
const char *race_place(const char *race, char *out, int cap);  // "Monaco Grand Prix" -> "Monaco"
void menu_home(void);  // for tests: the icon row starts at the first entry again
float menu_fade(int64_t up);  // every new screen comes up softly
int zone_count(void);
const char *zone_name(int i), *zone_rule(int i);
int zone_find(const char *name);
