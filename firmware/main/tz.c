#include "tz.h"
#include <stdlib.h>
#include "race.h"

civil_t tz_civil(int64_t s) {
    int64_t z = s / 86400, r = s % 86400;
    if (r < 0) { r += 86400; z--; }
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int doe = (int)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    civil_t c = {.d = doy - (153 * mp + 2) / 5 + 1, .m = mp < 10 ? mp + 3 : mp - 9, .hh = (int)r / 3600, .mm = (int)r / 60 % 60, .ss = (int)r % 60};
    c.y = (int)(yoe + era * 400) + (c.m <= 2);
    return c;
}
static const char *name(const char *p) {
    if (*p == '<') { while (*p && *p != '>') p++; return *p ? p + 1 : p; }
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) p++;
    return p;
}
static const char *hms(const char *p, int *out) {
    int sign = 1, v = 0, unit = 3600;
    if (*p == '-' || *p == '+') sign = *p++ == '-' ? -1 : 1;
    for (;; p++) {
        char *e;
        v += (int)strtol(p, &e, 10) * unit;
        p = e;
        unit /= 60;
        if (*p != ':' || !unit) break;
    }
    *out = sign * v;
    return p;
}
static const char *rule(const char *p, int year, int64_t *local) {  // ",M3.5.0/2": month, week (5 is the last), weekday
    int v[3] = {1, 1, 0}, t = 7200;
    if (*p == ',') p++;
    if (*p == 'M') p++;
    for (int i = 0; i < 3; i++) { char *e; v[i] = (int)strtol(p, &e, 10); p = *e == '.' ? e + 1 : e; }
    if (*p == '/') p = hms(p + 1, &t);
    int64_t first = days_from_civil(year, v[0], 1), next = v[0] == 12 ? days_from_civil(year + 1, 1, 1) : days_from_civil(year, v[0] + 1, 1);
    int wd = (int)((first + 4) % 7);  // 1 January 1970 was a Thursday
    int64_t day = first + (v[2] - wd + 7) % 7 + (v[1] - 1) * 7;
    while (day >= next) day -= 7;
    *local = day * 86400 + t;
    return p;
}
int tz_offset(const char *p, int64_t utc) {
    int std, dst;
    p = hms(name(p), &std);
    std = -std;
    if (!*p) return std;
    p = name(p);
    if (*p && *p != ',') { p = hms(p, &dst); dst = -dst; } else dst = std + 3600;
    if (*p != ',') return std;
    int64_t a, b;
    int y = tz_civil(utc + std).y;
    p = rule(p, y, &a);
    rule(p, y, &b);
    a -= std; b -= dst;
    return (a < b ? utc >= a && utc < b : utc >= a || utc < b) ? dst : std;
}
