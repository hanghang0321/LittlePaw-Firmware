#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// Call before any network setup. R31 keeps the amplifier muted during reset.
esp_err_t board_audio_hold_mute(void);
void board_audio_quiet(void);
void board_audio_power_down(void);

// Mini playback level is capped at 90. Zero keeps the amplifier disabled.
esp_err_t board_audio_init(int volume, int mic_gain_db, int ref_gain_db);

// Blocking, 16 kHz, signed 16-bit PCM. One reader and one writer can run concurrently.
// Allocate 3 * frames samples for the interleaved mic 1, mic 2, DAC reference.
esp_err_t board_audio_read(int16_t *mmr, size_t frames);
esp_err_t board_audio_write(const int16_t *mono, size_t frames);
