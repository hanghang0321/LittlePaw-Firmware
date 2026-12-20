#pragma once

#include "device_config.h"
#include "esp_err.h"

// Call once after initializing NVS, esp-netif and the default event loop.
// Blocks until the station has an IP. Keeps Wi-Fi reconnect and BOOT monitoring active.
esp_err_t portal_connect(device_config_t *cfg);
