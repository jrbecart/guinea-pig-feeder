#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * Initialize WiFi in STA mode with hardcoded credentials and start connecting.
 *
 * Does NOT block: association and NTP sync run in the background, and the
 * connection is retried forever. Callers must not assume there is a network
 * when this returns — use wifi_is_connected() / wifi_wait_connected().
 */
esp_err_t wifi_init(void);

/**
 * Block up to timeout_ms for WiFi to connect.
 * @return true if connected, false on timeout.
 */
bool wifi_wait_connected(uint32_t timeout_ms);

/**
 * Get the current WiFi channel (valid only after connection).
 */
uint8_t wifi_get_channel(void);

/**
 * Returns true if WiFi is connected.
 */
bool wifi_is_connected(void);
