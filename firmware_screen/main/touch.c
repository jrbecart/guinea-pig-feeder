#include "touch.h"

#include "esp_log.h"
#include "driver/spi_master.h"
#include "esp_lcd_touch_xpt2046.h"  /* from atanisoft/esp_lcd_touch_xpt2046 */

static const char *TAG = "touch";

/* ESP32-2432S028 touch pins — SEPARATE SPI bus (VSPI / SPI3) */
#define TOUCH_SPI_HOST  SPI3_HOST
#define TOUCH_PIN_MOSI  GPIO_NUM_32
#define TOUCH_PIN_MISO  GPIO_NUM_39
#define TOUCH_PIN_SCLK  GPIO_NUM_25
#define TOUCH_PIN_CS    GPIO_NUM_33
#define TOUCH_PIN_IRQ   GPIO_NUM_36

esp_err_t touchpad_init(esp_lcd_touch_handle_t *touch_handle)
{
    ESP_LOGI(TAG, "Initializing touch SPI bus (SPI3)");

    spi_bus_config_t tp_bus_cfg = {
        .mosi_io_num = TOUCH_PIN_MOSI,
        .miso_io_num = TOUCH_PIN_MISO,
        .sclk_io_num = TOUCH_PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 0,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(TOUCH_SPI_HOST, &tp_bus_cfg, SPI_DMA_CH_AUTO));

    ESP_LOGI(TAG, "Initializing XPT2046 touch controller");

    esp_lcd_panel_io_handle_t tp_io_handle = NULL;
    esp_lcd_panel_io_spi_config_t tp_io_config = ESP_LCD_TOUCH_IO_SPI_XPT2046_CONFIG(TOUCH_PIN_CS);
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(TOUCH_SPI_HOST, &tp_io_config, &tp_io_handle));

    esp_lcd_touch_config_t tp_cfg = {
        .x_max = 320,
        .y_max = 240,
        .rst_gpio_num = -1,
        .int_gpio_num = -1,
        .flags = {
            .swap_xy = 1,
            .mirror_x = 1,
            .mirror_y = 1,
        },
    };

    ESP_ERROR_CHECK(esp_lcd_touch_new_spi_xpt2046(tp_io_handle, &tp_cfg, touch_handle));

    ESP_LOGI(TAG, "Touch controller initialized");
    return ESP_OK;
}
