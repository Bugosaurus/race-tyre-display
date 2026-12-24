// Waveshare ESP32-S3-Touch-LCD-2.1. Pins and start-up order follow the maker's example code.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
typedef struct { bool exio_ok, touch_ok, temp_ok; } board_state_t;
esp_err_t board_init(board_state_t *st, uint16_t **fb0, uint16_t **fb1);
void board_present(uint16_t *fb);              // shows fb, waits until the other buffer is free
bool board_touch(int *x, int *y);              // true while a finger is down
void board_backlight(int percent);
bool board_temp(float *celsius);
void board_light(float part);                  // 0..1 as the eye sees it
bool board_clock_get(int64_t *utc_s);          // false if the clock chip has lost the time
bool board_clock_set(int64_t utc_s);
