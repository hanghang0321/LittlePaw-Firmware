#include "indicator.h"
#include "mini_power.h"

#include <stdatomic.h>
#include "driver/gpio.h"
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

// One active-high green LED. Keep the original state and 40 ms task cadence.
static int mini_led(light_t state_now, uint32_t t)
{
    switch (state_now) {
    case READY:       return 1;
    case SETUP_AP:    return t % 1600 < 160 || (t % 1600 >= 320 && t % 1600 < 480);
    case CONNECTING:  return t % 1000 < 480;
    case LISTENING:   return t % 1200 < 1040;
    case THINKING:    return t % 400 < 200;
    case PLAYING:     return t % 640 < 480;
    case INTERRUPTED: return t < 320 ? t % 160 < 80 : t % 1200 < 1040;
    case REPLY_FAILED:return t < 2400 ? t % 240 < 120 : 1;
    case OFFLINE:     return t % 2400 < 120;
    default:          return 0;
    }
}

static void lights(void *unused)
{
    const gpio_config_t pin = {
        .pin_bit_mask = 1ULL << GPIO_NUM_38, .mode = GPIO_MODE_OUTPUT,
    };
    if (gpio_config(&pin) != ESP_OK) {
        ESP_LOGW("lights", "status LED unavailable");
        vTaskDelete(NULL);
        return;
    }
    uint32_t started = 0;
    int previous = -1;
    for (;;) {
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        int current = atomic_load(&state);
        if (current != previous) {
            started = now;
            previous = current;
        }
        int hint=mini_led_override();
        int on=hint==3 ? 0 : hint==2 ? now%160<80 : hint==1 ? now%640<320 :
               mini_led((light_t)current, now-started);
        (void)gpio_set_level(GPIO_NUM_38, on);
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

void indicator_start(void)
{
    if (xTaskCreatePinnedToCore(lights, "lights", 3072, NULL, 2, NULL, 0) != pdPASS) {
        ESP_LOGW("lights", "status LED task unavailable");
    }
}
