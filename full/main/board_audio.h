#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// Call once at boot. Volume is 0 (mute) to 100. ADC gains are in dB.
esp_err_t board_audio_init(int volume, int mic_gain_db, int ref_gain_db);

// Blocking, 16 kHz, signed 16-bit PCM. One reader and one writer can run concurrently.
// Allocate 3 * frames samples for the interleaved mic 1, mic 2, DAC reference.
esp_err_t board_audio_read(int16_t *mmr, size_t frames);
esp_err_t board_audio_write(const int16_t *mono, size_t frames);
