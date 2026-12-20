// Mini M1 only. GPIO0 is also a ROM boot strap. Never restart while it is low.
#include "mini_power.h"
#include "mini_sensors.h"
#include "board_audio.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdio.h>

static const char *TAG="Mini";
static atomic_int hint;
static atomic_bool exiting;
static bool sense_ok;
static uint32_t time_ms(void) { return (uint32_t)(esp_timer_get_time()/1000); }
static void delay_ms(unsigned n) { vTaskDelay(pdMS_TO_TICKS(n)); }
int mini_led_override(void) { return atomic_load(&hint); }
bool mini_exiting(void) { return atomic_load(&exiting); }

static void stop_mini(bool wifi, bool setup)
{
    atomic_store(&exiting,true);
    atomic_store(&hint,3);
    board_audio_quiet();
    board_audio_power_down();
    if (wifi) (void)esp_wifi_stop();
    (void)gpio_set_level(GPIO_NUM_38,0);
    if (setup) {
        // A second press must not turn an intentional setup request into ROM download.
        unsigned idle=0;
        while (idle<8) {
            delay_ms(20);
            idle=gpio_get_level(GPIO_NUM_0) ? idle+1 : 0;
        }
        esp_restart();
    }
    puts("MINI deep sleep. Press EN to start.");
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start();
}

esp_err_t mini_power_early(void)
{
    const gpio_config_t key={.pin_bit_mask=1ULL<<GPIO_NUM_0,.mode=GPIO_MODE_INPUT,
                             .pull_up_en=GPIO_PULLUP_ENABLE};
    ESP_RETURN_ON_ERROR(gpio_config(&key),TAG,"BOOT input");
    sense_ok=mini_sensors_init()==ESP_OK;
    if (!sense_ok) {
        ESP_LOGE(TAG,"ADC unavailable. Automatic voltage cutoff unavailable.");
        return ESP_OK;
    }
    // Qualify a depleted cell before starting radio, NVS updates or playback.
    low_timer_t low={0};
    mini_sample_t s=mini_sensors_read();
    mini_sensors_print(&s);
    while (under_voltage(&s)) {
        if (low_for_six_seconds(&low,&s,time_ms())) stop_mini(false,false);
        delay_ms(200);
        s=mini_sensors_read();
    }
    return ESP_OK;
}

static void supervise(void *arg)
{
    (void)arg;
    mini_key_t key={.released=time_ms()};
    low_timer_t low={0};
    uint32_t sample_time=time_ms()-500u, last_log=time_ms()-30000u;
    unsigned last_stat=4;
    int last_usb=-1;
    mini_action_t pending=MINI_KEEP;
    for (;;) {
        uint32_t now=time_ms();
        if (sense_ok && (uint32_t)(now-sample_time)>=500u) {
            sample_time=now;
            mini_sample_t s=mini_sensors_read();
            int usb=s.valid?(int)usb_supply(&s):-1;
            if (s.stat!=last_stat || usb!=last_usb || (uint32_t)(now-last_log)>=30000u) {
                last_stat=s.stat;
                last_usb=usb;
                last_log=now;
                mini_sensors_print(&s);
            }
            if (low_for_six_seconds(&low,&s,now)) {
                ESP_LOGW(TAG,"SYS below 3250mV without a valid USB supply for 6 s");
                pending=MINI_SLEEP; // Low supply takes precedence over writing a setup flag.
            }
        }
        if (pending==MINI_KEEP) {
            pending=key_action(&key,gpio_get_level(GPIO_NUM_0)==0,now);
            if (key.duration>=2500) {
                board_audio_quiet();
                atomic_store(&hint,key.duration>=6000 ? 2 : 1);
            }
        }
        if (pending!=MINI_KEEP) {
            board_audio_quiet();
            // Do not interrupt an in-flight NVS commit or the captive AP to STA handoff.
            if (mini_portal_claim()) {
                bool setup=pending==MINI_SETUP && mini_request_setup();
                stop_mini(true,setup);
            }
        }
        delay_ms(20);
    }
}

esp_err_t mini_power_monitor(void)
{
    return xTaskCreate(supervise,"mini_key",5120,NULL,5,NULL)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
