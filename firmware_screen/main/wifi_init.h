#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * Initialize WiFi in STA mode and start SNTP time sync.
 * Blocks until IP is obtained.
 */
esp_err_t wifi_init(void);

/**
 * Get the current WiFi channel (valid only after connection).
 */
uint8_t wifi_get_channel(void);

/**
 * Returns true if WiFi is connected.
 */
bool wifi_is_connected(void);
