#pragma once
#include <stdbool.h>
#include "esp_err.h"

esp_err_t mini_power_early(void);
esp_err_t mini_power_monitor(void);
int mini_led_override(void);
bool mini_exiting(void);
bool mini_portal_claim(void);
bool mini_request_setup(void);
