#include "board.h"
#include <math.h>
#include <string.h>
#include <time.h>
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "driver/temperature_sensor.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "board";
#define RES 480
#define EX_LCD_RST 0x01    // EXIO1
#define EX_TOUCH_RST 0x02  // EXIO2
#define EX_LCD_CS 0x04     // EXIO3
#define EX_SD_CS 0x08      // EXIO4
// EXIO5 to 7 are interrupt lines of the motion sensor and clock, EXIO8 is the buzzer (0 = quiet)
#define EX_INPUTS 0x70

static i2c_master_dev_handle_t s_exio, s_touch, s_clock;
static esp_lcd_panel_handle_t s_panel;
static SemaphoreHandle_t s_frame;
static temperature_sensor_handle_t s_temp;
static uint8_t s_out = EX_LCD_RST | EX_TOUCH_RST | EX_LCD_CS | EX_SD_CS;

static esp_err_t exio_reg(uint8_t reg, uint8_t v) {
    uint8_t b[2] = {reg, v};
    return i2c_master_transmit(s_exio, b, 2, 50);
}
static esp_err_t exio_set(uint8_t bit, bool on) {
    s_out = on ? s_out | bit : s_out & ~bit;
    return exio_reg(0x01, s_out);
}

// Start-up commands for the ST7701S display chip: command, number of values, values
static const uint8_t LCD_INIT[] = {
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x10,
    0xC0, 2, 0x3B, 0x00,
    0xC1, 2, 0x0B, 0x02,
    0xC2, 2, 0x07, 0x02,
    0xCC, 1, 0x10,
    0xCD, 1, 0x08,
    0xB0, 16, 0x00, 0x11, 0x16, 0x0e, 0x11, 0x06, 0x05, 0x09, 0x08, 0x21, 0x06, 0x13, 0x10, 0x29, 0x31, 0x18,
    0xB1, 16, 0x00, 0x11, 0x16, 0x0e, 0x11, 0x07, 0x05, 0x09, 0x09, 0x21, 0x05, 0x13, 0x11, 0x2a, 0x31, 0x18,
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x11,
    0xB0, 1, 0x6d,
    0xB1, 1, 0x37,
    0xB2, 1, 0x81,
    0xB3, 1, 0x80,
    0xB5, 1, 0x43,
    0xB7, 1, 0x85,
    0xB8, 1, 0x20,
    0xC1, 1, 0x78,
    0xC2, 1, 0x78,
    0xD0, 1, 0x88,
    0xE0, 3, 0x00, 0x00, 0x02,
    0xE1, 11, 0x03, 0xA0, 0x00, 0x00, 0x04, 0xA0, 0x00, 0x00, 0x00, 0x20, 0x20,
    0xE2, 13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xE3, 4, 0x00, 0x00, 0x11, 0x00,
    0xE4, 2, 0x22, 0x00,
    0xE5, 16, 0x05, 0xEC, 0xA0, 0xA0, 0x07, 0xEE, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xE6, 4, 0x00, 0x00, 0x11, 0x00,
    0xE7, 2, 0x22, 0x00,
    0xE8, 16, 0x06, 0xED, 0xA0, 0xA0, 0x08, 0xEF, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xEB, 7, 0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00,
    0xED, 16, 0xFF, 0xFF, 0xFF, 0xBA, 0x0A, 0xBF, 0x45, 0xFF, 0xFF, 0x54, 0xFB, 0xA0, 0xAB, 0xFF, 0xFF, 0xFF,
    0xEF, 6, 0x10, 0x0D, 0x04, 0x08, 0x3F, 0x1F,
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x13,
    0xEF, 1, 0x08,
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x00,
    0x36, 1, 0x00,
    0x3A, 1, 0x66,
};
static esp_err_t lcd_send(spi_device_handle_t d, int is_data, uint8_t v) {
    spi_transaction_t t = {.cmd = is_data, .addr = v};
    return spi_device_polling_transmit(d, &t);
}
static esp_err_t lcd_commands(void) {
    spi_bus_config_t bus = {.mosi_io_num = 1, .miso_io_num = -1, .sclk_io_num = 2, .quadwp_io_num = -1, .quadhd_io_num = -1};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED), TAG, "SPI");
    spi_device_interface_config_t cfg = {.command_bits = 1, .address_bits = 8, .clock_speed_hz = 4000000, .spics_io_num = -1, .queue_size = 1};
    spi_device_handle_t d;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &cfg, &d), TAG, "SPI device");
    ESP_RETURN_ON_ERROR(exio_set(EX_LCD_CS, false), TAG, "LCD CS");
    vTaskDelay(pdMS_TO_TICKS(10));
    for (size_t i = 0; i < sizeof LCD_INIT;) {
        ESP_RETURN_ON_ERROR(lcd_send(d, 0, LCD_INIT[i]), TAG, "LCD command");
        int n = LCD_INIT[i + 1];
        i += 2;
        while (n--) ESP_RETURN_ON_ERROR(lcd_send(d, 1, LCD_INIT[i++]), TAG, "LCD value");
    }
    lcd_send(d, 0, 0x11);  // sleep out
    vTaskDelay(pdMS_TO_TICKS(480));
    lcd_send(d, 0, 0x20);  // inversion off
    vTaskDelay(pdMS_TO_TICKS(120));
    lcd_send(d, 0, 0x29);  // display on
    ESP_RETURN_ON_ERROR(exio_set(EX_LCD_CS, true), TAG, "LCD CS");
    spi_bus_remove_device(d);
    return spi_bus_free(SPI2_HOST);
}
static bool on_frame(esp_lcd_panel_handle_t p, const esp_lcd_rgb_panel_event_data_t *e, void *ctx) {
    BaseType_t hp = pdFALSE;
    xSemaphoreGiveFromISR(s_frame, &hp);
    return hp == pdTRUE;
}
static esp_err_t lcd_panel(uint16_t **fb0, uint16_t **fb1) {
    esp_lcd_rgb_panel_config_t cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {.pclk_hz = 18000000, .h_res = RES, .v_res = RES,
                    .hsync_pulse_width = 8, .hsync_back_porch = 10, .hsync_front_porch = 50,
                    .vsync_pulse_width = 3, .vsync_back_porch = 8, .vsync_front_porch = 8},
        .data_width = 16,
        .num_fbs = 2,
        .bounce_buffer_size_px = 20 * RES,  // enough reserve while the radio is busy
        .hsync_gpio_num = 38, .vsync_gpio_num = 39, .de_gpio_num = 40, .pclk_gpio_num = 41,
        .disp_gpio_num = -1,
        .data_gpio_nums = {5, 45, 48, 47, 21, 14, 13, 12, 11, 10, 9, 46, 3, 8, 18, 17},  // B0..4 G0..5 R0..4
        .flags.fb_in_psram = true,
    };
    s_frame = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_frame, ESP_ERR_NO_MEM, TAG, "Semaphore");
    ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, &s_panel), TAG, "RGB panel");
    esp_lcd_rgb_panel_event_callbacks_t cb = {.on_bounce_frame_finish = on_frame};
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_register_event_callbacks(s_panel, &cb, NULL), TAG, "Callback");
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_get_frame_buffer(s_panel, 2, (void **)fb0, (void **)fb1), TAG, "Frame buffers");
    memset(*fb0, 0, RES * RES * 2);
    memset(*fb1, 0, RES * RES * 2);
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "Reset");
    return esp_lcd_panel_init(s_panel);
}
void board_present(uint16_t *fb) {
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, RES, RES, fb);
    xSemaphoreTake(s_frame, 0);  // drop an old signal, only the next one counts
    xSemaphoreTake(s_frame, pdMS_TO_TICKS(100));
}

void board_backlight(int percent) {
    percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 8191 * percent / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}
void board_light(float part) {
    part = part < 0 ? 0 : part > 1 ? 1 : part;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (uint32_t)(8191 * powf(part, 2.2f) + 0.5f));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}
static esp_err_t backlight_init(void) {
    ledc_timer_config_t t = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_13_BIT, .timer_num = LEDC_TIMER_0, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK};
    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), TAG, "Backlight timer");
    ledc_channel_config_t c = {.gpio_num = 6, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0};
    return ledc_channel_config(&c);
}

bool board_touch(int *x, int *y) {
    uint8_t reg = 0x02, d[5];
    if (!s_touch || i2c_master_transmit_receive(s_touch, &reg, 1, d, sizeof d, 20) != ESP_OK) return false;
    int n = d[0] & 0x0F;
    if (n < 1 || n > 2) return false;
    *x = (d[1] & 0x0F) << 8 | d[2];
    *y = (d[3] & 0x0F) << 8 | d[4];
    return true;
}
// Clock chip PCF85063: seven registers from 0x04, two digits each, holds UTC
static int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static uint8_t to_bcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }
bool board_clock_get(int64_t *utc) {
    uint8_t reg = 0x04, d[7];
    if (i2c_master_transmit_receive(s_clock, &reg, 1, d, 7, 50) != ESP_OK || d[0] & 0x80) return false;  // top bit: it has stopped once
    int y = 2000 + bcd(d[6]), m = bcd(d[5] & 0x1F), day = bcd(d[3] & 0x3F);
    if (m < 1 || m > 12 || day < 1 || day > 31) return false;
    int64_t a = (14 - m) / 12, yy = y + 4800 - a, mm = m + 12 * a - 3;  // day number since 1970
    int64_t days = day + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045 - 2440588;
    *utc = days * 86400 + bcd(d[2] & 0x3F) * 3600 + bcd(d[1] & 0x7F) * 60 + bcd(d[0] & 0x7F);
    return true;
}
bool board_clock_set(int64_t utc) {
    time_t t = (time_t)utc;
    struct tm g;
    gmtime_r(&t, &g);
    uint8_t mode[2] = {0x00, 0x01};  // running, 24 hours, crystal load as in the maker's example
    uint8_t b[8] = {0x04, to_bcd(g.tm_sec), to_bcd(g.tm_min), to_bcd(g.tm_hour), to_bcd(g.tm_mday), (uint8_t)g.tm_wday, to_bcd(g.tm_mon + 1), to_bcd(g.tm_year % 100)};
    return i2c_master_transmit(s_clock, mode, 2, 50) == ESP_OK && i2c_master_transmit(s_clock, b, 8, 50) == ESP_OK;
}
bool board_temp(float *c) { return s_temp && temperature_sensor_get_celsius(s_temp, c) == ESP_OK; }

esp_err_t board_init(board_state_t *st, uint16_t **fb0, uint16_t **fb1) {
    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "Backlight");  // dark until there is a picture
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bc = {.i2c_port = 0, .sda_io_num = 15, .scl_io_num = 7, .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bc, &bus), TAG, "I2C");
    i2c_device_config_t dc = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x20, .scl_speed_hz = 400000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &s_exio), TAG, "Expander");
    dc.device_address = 0x15;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &s_touch), TAG, "Touch");
    dc.device_address = 0x51;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &s_clock), TAG, "Clock");

    // Set the levels first, then switch to output, so the buzzer stays quiet
    st->exio_ok = exio_reg(0x01, s_out) == ESP_OK && exio_reg(0x03, EX_INPUTS) == ESP_OK;
    if (!st->exio_ok) ESP_LOGE(TAG, "Port expander does not answer, the display cannot start");
    exio_set(EX_LCD_RST | EX_TOUCH_RST, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    exio_set(EX_LCD_RST | EX_TOUCH_RST, true);
    vTaskDelay(pdMS_TO_TICKS(60));
    uint8_t reg = 0x01, id = 0;
    st->touch_ok = i2c_master_transmit_receive(s_touch, &reg, 1, &id, 1, 50) == ESP_OK;
    // A sleeping touch chip does not answer. That is not a fault, so keep the log quiet
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    ESP_RETURN_ON_ERROR(lcd_commands(), TAG, "Display start");
    ESP_RETURN_ON_ERROR(lcd_panel(fb0, fb1), TAG, "Display output");

    temperature_sensor_config_t tc = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    st->temp_ok = temperature_sensor_install(&tc, &s_temp) == ESP_OK && temperature_sensor_enable(s_temp) == ESP_OK;
    return ESP_OK;
}
