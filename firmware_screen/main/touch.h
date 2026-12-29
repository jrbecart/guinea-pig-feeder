#pragma once

#include "esp_err.h"
#include "esp_lcd_touch.h"

/**
 * Initialize XPT2046 touch controller on the shared SPI bus.
 * Must be called after display_init() (SPI bus already initialized).
 * Returns the touch handle for use with LVGL.
 */
esp_err_t touchpad_init(esp_lcd_touch_handle_t *touch_handle);
