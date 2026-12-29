#pragma once

#include "esp_err.h"
#include "esp_lcd_types.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "espnow_protocol.h"

/**
 * Initialize LVGL, attach display and touch drivers, create the UI.
 */
esp_err_t ui_init(esp_lcd_panel_handle_t panel, esp_lcd_panel_io_handle_t io,
                  esp_lcd_touch_handle_t touch);

/**
 * Update the UI with new state from the relay ESP.
 * Thread-safe: copies data and sets a flag for the LVGL task to pick up.
 */
void ui_update_state(const msg_state_update_t *state);

/**
 * Flash a button briefly to indicate ACK received.
 */
void ui_flash_ack(uint8_t relay_index);
