#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "device_config.h"

void link_start(const device_config_t *cfg);
bool link_connected(void);
bool link_playing(void);
bool link_begin(bool interrupted);
bool link_audio(const int16_t *data, size_t samples);
bool link_end(void);
