// Wi-Fi, clock and updates on the board
#pragma once
#include <stdbool.h>
#include "ui.h"
void net_load_settings(set_t *s, bool clock_kept);  // also opens the storage
void net_start(void);
typedef enum { F_LATEST, F_SEASON, F_COUNT } file_t;
char *net_file(file_t f, size_t *len);  // a copy of the stored file, NULL if there is none; free it afterwards
bool net_new_data(void);                // true once after new files have arrived
void net_race(int64_t next_s, int64_t last_s);  // when the next race starts and the day of the last one, so that it asks at the right time
void net_healthy(void);            // the pages have been running fine for a while
