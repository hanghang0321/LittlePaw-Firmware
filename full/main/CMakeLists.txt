idf_component_register(
    SRCS "main.c" "portal.c" "board_audio.c" "voice.c" "endpoint.c" "link.c" "indicator.c" "ring.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "index.html"
    PRIV_REQUIRES esp_driver_i2c esp_driver_i2s esp_wifi esp_netif esp_event esp_http_server
                  nvs_flash esp_driver_gpio esp_driver_rmt esp_timer lwip mbedtls
)
