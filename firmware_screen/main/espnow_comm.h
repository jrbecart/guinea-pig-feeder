#pragma once

#include "esp_err.h"
#include <stdint.h>

/**
 * Initialize ESP-NOW on the screen side.
 * Must be called after WiFi is connected (channel is locked).
 */
esp_err_t espnow_comm_init(void);

/**
 * Send a manual trigger command to the relay ESP.
 */
void espnow_send_trigger(uint8_t relay_index);

/**
 * Send a schedule change command to the relay ESP.
 */
void espnow_send_schedule(uint8_t relay_index, uint8_t hour, uint8_t minute);
