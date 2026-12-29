#pragma once

#include "esp_err.h"
#include "esp_lcd_types.h"
#include "esp_lcd_panel_io.h"

/**
 * Initialize SPI bus, ILI9341 display panel, and backlight.
 */
esp_err_t display_init(esp_lcd_panel_handle_t *panel_handle,
                       esp_lcd_panel_io_handle_t *io_handle);
