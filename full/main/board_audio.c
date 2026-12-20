#include "board_audio.h"

#include <math.h>
#include <stdbool.h>

#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board_audio";
static i2s_chan_handle_t tx, rx;

enum {
    SAMPLE_RATE = 16000,
    BLOCK = 80, // 5 ms per DMA buffer
    TCA_OUTPUT_1 = 0x03,
    TCA_CONFIG_1 = 0x07,
};

// EXIO8 is TCA9555 port 1 bit 0. Preserve the keys and the other peripherals.
static esp_err_t set_exio8(i2c_master_dev_handle_t io, uint8_t reg, bool high)
{
    uint8_t value;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(io, &reg, 1, &value, 1, 100), TAG, "TCA9555 read");
    const uint8_t data[] = {reg, (value & 0xfe) | high};
    return i2c_master_transmit(io, data, sizeof(data), 100);
}

static esp_err_t start_i2s(void)
{
    // Both codecs share 4.096 MHz MCLK, 1.024 MHz BCLK and 16 kHz WS.
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan.dma_desc_num = 4;
    chan.dma_frame_num = BLOCK;
    chan.auto_clear = true; // Silence on underrun, never repeat an old speech frame.
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan, &tx, &rx), TAG, "duplex I2S");
    const i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = GPIO_NUM_12, .bclk = GPIO_NUM_13, .ws = GPIO_NUM_14,
            .din = GPIO_NUM_15,  // ES7210 ASDOUT
            .dout = GPIO_NUM_16, // ES8311 DSDIN
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &cfg), TAG, "TX format");
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(rx, &cfg), TAG, "RX format");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(tx), TAG, "TX enable");
    return i2s_channel_enable(rx);
}

static esp_err_t start_codecs(i2c_master_bus_handle_t bus, int volume, int mic_db, int ref_db)
{
    // Use esp_codec_dev for codec control only. Reconfiguring either DMA channel
    // independently for the ADC's 4x16 or DAC's 2x32 format would disrupt the other.
    audio_codec_i2c_cfg_t ctrl = {.bus_handle = bus, .addr = ES7210_CODEC_DEFAULT_ADDR};
    es7210_codec_cfg_t adc_cfg = {
        .ctrl_if = audio_codec_new_i2c_ctrl(&ctrl),
        .mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2 | ES7210_SEL_MIC3,
    };
    const audio_codec_if_t *adc = es7210_codec_new(&adc_cfg);
    ESP_RETURN_ON_FALSE(adc, ESP_FAIL, TAG, "ES7210 init");
    esp_codec_dev_sample_info_t fmt = {.sample_rate = SAMPLE_RATE, .channel = 4, .bits_per_sample = 16};
    ESP_RETURN_ON_ERROR(adc->set_fs(adc, &fmt), TAG, "ES7210 TDM");
    ESP_RETURN_ON_ERROR(adc->enable(adc, true), TAG, "ES7210 enable");
    ESP_RETURN_ON_ERROR(adc->set_mic_channel_gain(adc, ES7210_SEL_MIC1 | ES7210_SEL_MIC2, mic_db),
                        TAG, "microphone gain");
    ESP_RETURN_ON_ERROR(adc->set_mic_channel_gain(adc, ES7210_SEL_MIC3, ref_db), TAG, "reference gain");

    ctrl.addr = ES8311_CODEC_DEFAULT_ADDR;
    es8311_codec_cfg_t dac_cfg = {
        .ctrl_if = audio_codec_new_i2c_ctrl(&ctrl),
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = -1, // Controlled through EXIO8.
        .use_mclk = true,
        .no_dac_ref = true, // Physical loopback is on the ES7210.
        .hw_gain = {.pa_voltage = 3.3f, .codec_dac_voltage = 3.3f},
    };
    const audio_codec_if_t *dac = es8311_codec_new(&dac_cfg);
    ESP_RETURN_ON_FALSE(dac, ESP_FAIL, TAG, "ES8311 init");
    fmt.channel = 2;
    fmt.bits_per_sample = 32;
    ESP_RETURN_ON_ERROR(dac->set_fs(dac, &fmt), TAG, "ES8311 I2S");
    ESP_RETURN_ON_ERROR(dac->enable(dac, true), TAG, "ES8311 enable");
    // Clear stale word-length bits left by 16-bit firmware on a warm reset.
    ESP_RETURN_ON_ERROR(dac->set_reg(dac, 0x09, 0x10), TAG, "ES8311 32-bit Philips");
    return dac->set_vol(dac, (volume - 100) * 0.5f);
}

esp_err_t board_audio_read(int16_t *mmr, size_t frames)
{
    static uint32_t words[BLOCK][2];
    while (frames) {
        size_t n = frames < BLOCK ? frames : BLOCK;
        size_t bytes = n * sizeof(words[0]), got = 0;
        ESP_RETURN_ON_ERROR(i2s_channel_read(rx, words, bytes, &got, 200), TAG, "I2S RX");
        if (got != bytes) {
            return ESP_ERR_INVALID_SIZE;
        }
        // ES7210 datasheet fig. 2e: TDM I2S serializes MIC1, MIC3, MIC2, MIC4.
        // Each 32-bit word starts with a mic. MIC3 taps OUTP/N before the PA.
        for (size_t i = 0; i < n; ++i) {
            *mmr++ = (int16_t)(words[i][0] >> 16);
            *mmr++ = (int16_t)(words[i][1] >> 16);
            *mmr++ = (int16_t)words[i][0];
        }
        frames -= n;
    }
    return ESP_OK;
}

esp_err_t board_audio_write(const int16_t *mono, size_t frames)
{
    static uint32_t words[BLOCK][2];
    while (frames) {
        size_t n = frames < BLOCK ? frames : BLOCK;
        for (size_t i = 0; i < n; ++i) {
            words[i][0] = words[i][1] = (uint32_t)(uint16_t)*mono++ << 16;
        }
        size_t bytes = n * sizeof(words[0]), sent = 0;
        ESP_RETURN_ON_ERROR(i2s_channel_write(tx, words, bytes, &sent, 200), TAG, "I2S TX");
        if (sent != bytes) {
            return ESP_ERR_INVALID_SIZE;
        }
        frames -= n;
    }
    return ESP_OK;
}

// With the PA off, the 1 kHz pilot should appear only on MIC3. Measure its
// amplitude in quadrature so an unknown codec group delay doesn't mask it.
static esp_err_t check_reference(void)
{
    static const int16_t sine[] = {
        0, 3135, 5793, 7568, 8192, 7568, 5793, 3135,
        0, -3135, -5793, -7568, -8192, -7568, -5793, -3135,
    };
    int16_t tone[BLOCK], mmr[BLOCK * 3];
    for (int i = 0; i < BLOCK; ++i) {
        tone[i] = sine[i % 16];
    }
    float re = 0, im = 0;
    for (int k = 0; k < 24; ++k) {
        ESP_RETURN_ON_ERROR(board_audio_write(tone, BLOCK), TAG, "pilot TX");
        ESP_RETURN_ON_ERROR(board_audio_read(mmr, BLOCK), TAG, "pilot RX");
        if (k < 16) {
            continue; // Let the converters settle and flush any preexisting DMA data.
        }
        for (int i = 0; i < BLOCK; ++i) {
            re += mmr[3 * i + 2] * tone[i];
            im += mmr[3 * i + 2] * sine[(i + 4) % 16];
        }
    }
    float peak = 2 * hypotf(re, im) / (8 * BLOCK * 8192.0f);
    int db = (int)(20 * log10f(fmaxf(peak, 1) / 32768));
    ESP_LOGI(TAG, "MIC3 loopback pilot: %d dBFS", db);
    if (db < -52 || db > -3) {
        ESP_LOGW(TAG, "Check MIC3 loopback, reference gain and DAC volume before testing AEC");
    }
    vTaskDelay(pdMS_TO_TICKS(60)); // Auto-clear all TX descriptors before unmuting.
    return ESP_OK;
}

esp_err_t board_audio_init(int volume, int mic_gain_db, int ref_gain_db)
{
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = GPIO_NUM_11, .scl_io_num = GPIO_NUM_10,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
    };
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&cfg, &bus), TAG, "I2C bus");
    const i2c_device_config_t io_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x20, .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t io;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &io_cfg, &io), TAG, "TCA9555");
    ESP_RETURN_ON_ERROR(set_exio8(io, TCA_OUTPUT_1, false), TAG, "PA off");
    ESP_RETURN_ON_ERROR(set_exio8(io, TCA_CONFIG_1, false), TAG, "PA direction");
    ESP_RETURN_ON_ERROR(start_i2s(), TAG, "I2S init");
    ESP_RETURN_ON_ERROR(start_codecs(bus, volume, mic_gain_db, ref_gain_db), TAG, "codec init");
    if (volume > 0) {
        ESP_RETURN_ON_ERROR(check_reference(), TAG, "loopback check");
        ESP_RETURN_ON_ERROR(set_exio8(io, TCA_OUTPUT_1, true), TAG, "PA on");
    }
    return ESP_OK;
}
