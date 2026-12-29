#pragma once

#include "esp_err.h"

/**
 * Initialize ESP-NOW on the relay side.
 * Must be called after WiFi is connected (channel is locked).
 */
esp_err_t espnow_comm_init(void);

/**
 * Broadcast current state to the screen ESP.
 * Called after relay triggers, schedule changes, and periodically.
 */
void espnow_broadcast_state(void);
