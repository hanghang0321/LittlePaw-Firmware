idf_component_register(
    SRCS "mini_sensors.c" "mini_power.c" "main.c" "portal.c" "board_audio.c" "voice.c" "endpoint.c" "link.c" "indicator.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "index.html"
    PRIV_REQUIRES esp_driver_i2c esp_driver_i2s esp_wifi esp_netif esp_event esp_http_server
                  nvs_flash esp_driver_gpio esp_adc esp_timer esp_system lwip mbedtls
)
