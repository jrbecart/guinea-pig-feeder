#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#define RELAY_PULSE_MS 500

/**
 * Initialize relay GPIOs as outputs (LOW).
 */
esp_err_t relay_init(void);

/**
 * Pulse a relay HIGH for RELAY_PULSE_MS, then back LOW.
 * @param index Relay index (0, 1, or 2).
 */
void relay_pulse(uint8_t index);

/**
 * Switch the status LED from blinking to solid-on (call when WiFi connects).
 */
void status_led_set_connected(bool connected);
