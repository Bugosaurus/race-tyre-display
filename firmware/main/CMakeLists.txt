idf_component_register(SRCS "main.c" "app.c" "menu.c" "ui.c" "tz.c" "gfx.c" "race.c" "net.c" "board.c" INCLUDE_DIRS "."
    PRIV_REQUIRES esp_lcd esp_driver_i2c esp_driver_spi esp_driver_ledc esp_driver_tsens esp_psram esp_timer esp_rom
                  esp_wifi esp_netif esp_event nvs_flash lwip esp_http_client esp_https_ota app_update esp_partition esp_app_format mbedtls
    EMBED_FILES "../assets/font.bin" "../assets/font_more.bin" "../assets/demo.json" "../assets/season.jsonl")
string(TIMESTAMP BUILD_TIME "%s" UTC)
file(STRINGS "../version.txt" NUMBER LIMIT_COUNT 1)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BUILD_TIME=${BUILD_TIME}LL VERSION="v${NUMBER}")
