#include "indicator.h"

#include <stdatomic.h>
#include <string.h>
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static atomic_int state = CONNECTING;

void indicator_set(light_t next)
{
    // A late voice update must not hide a disconnect. Connecting and READY
    // are explicitly set by the network code when service returns.
    if (next == CONNECTING || next == SETUP_AP || next == READY || next == OFFLINE) {
        atomic_store(&state, next);
    } else {
        int current = atomic_load(&state);
        if (current != OFFLINE && current != (int)next) {
            atomic_compare_exchange_strong(&state, &current, next);
        }
    }
}

static void lights(void *unused)
{
    // The entire seven-pixel WS2812 frame fits in RMT RAM on the ESP32-S3.
    rmt_channel_handle_t channel = NULL;
    rmt_encoder_handle_t encoder = NULL;
    const rmt_tx_channel_config_t tx = {
        .gpio_num = GPIO_NUM_38, .clk_src = RMT_CLK_SRC_APB, .resolution_hz = 80000000,
        .mem_block_symbols = 192, .trans_queue_depth = 1,
    };
    const rmt_bytes_encoder_config_t bytes = {
        .bit0 = {.level0 = 1, .duration0 = 27, .duration1 = 77},
        .bit1 = {.level0 = 1, .duration0 = 54, .duration1 = 50},
        .flags.msb_first = 1,
    };
    if (rmt_new_tx_channel(&tx, &channel) != ESP_OK ||
        rmt_new_bytes_encoder(&bytes, &encoder) != ESP_OK || rmt_enable(channel) != ESP_OK) {
        ESP_LOGW("lights", "status ring unavailable");
        if (encoder) {
            rmt_del_encoder(encoder);
        }
        if (channel) {
            rmt_del_channel(channel);
        }
        vTaskDelete(NULL);
        return;
    }
    const rmt_transmit_config_t cfg = {.flags.queue_nonblocking = 1};
    ring_frame_t frame, sent = {{UINT8_MAX}};
    uint32_t started = 0;
    int previous = -1;
    for (;;) {
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        int current = atomic_load(&state);
        if (current != previous) {
            started = now;
            previous = current;
        }
        ring_render(current, now - started, frame);
        // Keep the RMT payload intact until completion. Skip a busy frame
        // rather than queueing stale animations, and skip identical frames.
        if (memcmp(frame, sent, sizeof(frame)) && rmt_tx_wait_all_done(channel, 0) == ESP_OK) {
            memcpy(sent, frame, sizeof(sent));
            if (rmt_transmit(channel, encoder, sent, sizeof(sent), &cfg) != ESP_OK) {
                sent[0][0] = UINT8_MAX; // retry on next refresh
            }
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

void indicator_start(void)
{
    if (xTaskCreatePinnedToCore(lights, "lights", 3072, NULL, 2, NULL, 0) != pdPASS) {
        ESP_LOGW("lights", "status ring task unavailable");
    }
}
