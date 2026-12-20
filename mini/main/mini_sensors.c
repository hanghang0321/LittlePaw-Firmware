// BQ25185 with both 100k/100k dividers. ADC calibration is read-only.
#include "mini_sensors.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>

static adc_oneshot_unit_handle_t unit;
static adc_cali_handle_t curve;
static const char *TAG="MiniV";
static bool ready;

esp_err_t mini_sensors_init(void)
{
    if (ready) return ESP_OK;
    const gpio_config_t status = {
        .pin_bit_mask=(1ULL<<GPIO_NUM_5)|(1ULL<<GPIO_NUM_6),
        .mode=GPIO_MODE_INPUT  // Both signals have external 10k pull-ups.
    };
    ESP_RETURN_ON_ERROR(gpio_config(&status),TAG,"charge status");
    const adc_oneshot_unit_init_cfg_t u={.unit_id=ADC_UNIT_1};
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&u,&unit),TAG,"ADC1");
    const adc_oneshot_chan_cfg_t ch={.bitwidth=ADC_BITWIDTH_DEFAULT,.atten=ADC_ATTEN_DB_12};
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(unit,ADC_CHANNEL_0,&ch),TAG,"SYS");
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(unit,ADC_CHANNEL_1,&ch),TAG,"VBUS");
    // ESP32-S3 curve fitting is per unit and attenuation. Both channels have the same settings.
    adc_cali_curve_fitting_config_t cal={
        .unit_id=ADC_UNIT_1,.chan=ADC_CHANNEL_0,
        .atten=ADC_ATTEN_DB_12,.bitwidth=ADC_BITWIDTH_DEFAULT
    };
    ESP_RETURN_ON_ERROR(adc_cali_create_scheme_curve_fitting(&cal,&curve),TAG,"factory calibration");
    vTaskDelay(pdMS_TO_TICKS(60)); // 50k x 100nF is 5 ms.
    ready=true;
    return ESP_OK;
}

static bool read_divider(adc_channel_t ch, int *mv)
{
    int a[17],raw=0,mid=0;
    for(int i=-2; i<17; ++i) {
        if (adc_oneshot_read(unit,ch,&raw)!=ESP_OK) return false;
        if (i<0) continue;
        int j=i;
        while(j>0 && a[j-1]>raw) { a[j]=a[j-1]; --j; }
        a[j]=raw;
    }
    if (adc_cali_raw_to_voltage(curve,a[8],&mid)!=ESP_OK) return false;
    *mv=2*mid;
    return true;
}

mini_sample_t mini_sensors_read(void)
{
    mini_sample_t v={.sys_mv=-1,.vbus_mv=-1};
    v.stat=((unsigned)gpio_get_level(GPIO_NUM_5)<<1)|(unsigned)gpio_get_level(GPIO_NUM_6);
    v.valid=ready && read_divider(ADC_CHANNEL_0,&v.sys_mv) && read_divider(ADC_CHANNEL_1,&v.vbus_mv);
    return v;
}

void mini_sensors_print(const mini_sample_t *v)
{
    printf("PWR SYS=%d mV VBUS=%d mV VALID=%u USB=%d STAT=%u%u %s\n",
           v->sys_mv,v->vbus_mv,(unsigned)v->valid,v->valid?(int)usb_supply(v):-1,
           v->stat>>1,v->stat&1,charge_label(v->stat));
    fflush(stdout);
}
