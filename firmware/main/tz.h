// Local time from the rule of a time zone, for example "CET-1CEST,M3.5.0,M10.5.0/3"
#pragma once
#include <stdint.h>
typedef struct { int y, m, d, hh, mm, ss; } civil_t;
int tz_offset(const char *rule, int64_t utc_s);  // seconds to add to UTC, summer time included
civil_t tz_civil(int64_t s);
