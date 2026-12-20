#pragma once
#include "mini_rules.h"
#include "esp_err.h"
esp_err_t mini_sensors_init(void);
mini_sample_t mini_sensors_read(void);
void mini_sensors_print(const mini_sample_t *v);
