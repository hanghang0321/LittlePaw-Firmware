#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "board_audio.h"
#include "mini_power.h"
#include "indicator.h"
#include "link.h"
#include "portal.h"
#include "voice.h"

void app_main(void)
{
    ESP_ERROR_CHECK(board_audio_hold_mute());
    ESP_ERROR_CHECK(mini_power_early());
    static device_config_t cfg;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    indicator_start();
    ESP_ERROR_CHECK(portal_connect(&cfg));
    indicator_set(CONNECTING);
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    if (strncmp(cfg.url, "wss://", 6) == 0) {
        // LAN-only setups need neither DNS nor a time server. For TLS the
        // client keeps retrying while waiting for a valid certificate clock.
        esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp));
        if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(8000)) != ESP_OK) {
            ESP_LOGW("voice", "waiting for network time for TLS");
        }
    }
    ESP_ERROR_CHECK(board_audio_init(CONFIG_PICO_VOLUME, CONFIG_PICO_MIC_DB, CONFIG_PICO_REF_DB));
    link_start(&cfg);
    voice_start();
}
