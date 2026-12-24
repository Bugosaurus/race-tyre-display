// The data file of the device: next race, last result, championship and the replay. Read from JSON, checked, then plain numbers.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define MAX_CARS 30
#define MAX_LAPS 100
#define MAX_EVENTS 48
typedef struct { char c[5], n[4]; int p, grid, gap_ms, down, out; } result_t;  // gap_ms, out: -1 if not set. grid: 0 if unknown
typedef struct { char c[5], n[4]; int p, pts, wins; } standing_t;
typedef enum { EV_START, EV_LEAD, EV_NEUTRAL, EV_OUT, EV_FASTEST, EV_FINISH } event_kind_t;
typedef struct { event_kind_t kind; int lap, gap_ms; char c[5], from[5], pit[5], time[12]; int32_t t; } event_t;
typedef struct { char c[5], n[4]; int p; bool retired; int laps; int32_t cum[MAX_LAPS]; uint32_t pit[(MAX_LAPS + 33) / 32]; } car_t;
typedef struct {
    int gen_y, gen_m, gen_d;  // day the file was made
    struct { bool valid, timed, tentative; char name[40]; int round; int64_t at; int y, m, d; } next;  // at: UTC seconds if timed
    struct { char name[40]; int round, y, m, d; char fast_c[5], fast_time[12]; } last;
    result_t result[MAX_CARS]; int nresult, nfinish;  // finishers first
    standing_t top[40]; int ntop, st_round, st_season;
    event_t ev[MAX_EVENTS]; int nev;
    car_t car[MAX_CARS]; int ncar, laps;
    bool neutral[MAX_LAPS + 2];
    int32_t t_end;
} race_t;
bool race_parse(race_t *r, const char *json, size_t len);
// All races of the season: one line per race, oldest first. The list points into the text, which has to stay
#define MAX_RACES 32
typedef struct { char name[40]; int round, y, m, d; const char *json; int len; } race_ref_t;
typedef struct { race_ref_t r[MAX_RACES]; int n; } season_t;
int season_index(season_t *s, const char *text, size_t len);
int64_t days_from_civil(int y, int m, int d);
