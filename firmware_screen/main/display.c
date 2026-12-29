#include "display.h"

#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_ili9341.h"

static const char *TAG = "display";

#define LCD_SPI_HOST    SPI2_HOST
#define LCD_PIN_MOSI    GPIO_NUM_13
#define LCD_PIN_MISO    GPIO_NUM_12
#define LCD_PIN_SCLK    GPIO_NUM_14
#define LCD_PIN_CS      GPIO_NUM_15
#define LCD_PIN_DC      GPIO_NUM_2
#define LCD_PIN_BL      GPIO_NUM_21
#define LCD_H_RES       320
#define LCD_V_RES       240
#define LCD_SPI_FREQ_HZ (40 * 1000 * 1000)

esp_err_t display_init(esp_lcd_panel_handle_t *panel_handle,
                       esp_lcd_panel_io_handle_t *io_handle_out)
{
    ESP_LOGI(TAG, "Initializing SPI bus for display");

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = LCD_PIN_MOSI,
        .miso_io_num = LCD_PIN_MISO,
        .sclk_io_num = LCD_PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_V_RES * 2 / 10,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = LCD_PIN_DC,
        .cs_gpio_num = LCD_PIN_CS,
        .pclk_hz = LCD_SPI_FREQ_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(LCD_SPI_HOST, &io_config, &io_handle));

    /* Use STANDARD ESP-IDF init - it handles all setup commands properly */
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = -1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9341(io_handle, &panel_config, panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(*panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(*panel_handle));

    /* No color inversion */
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(*panel_handle, false));

    /* Set landscape orientation HERE */
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(*panel_handle, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(*panel_handle, true, false));

    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(*panel_handle, true));

    *io_handle_out = io_handle;

    /* Backlight on */
    gpio_config_t bl_cfg = {
        .pin_bit_mask = (1ULL << LCD_PIN_BL),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&bl_cfg);
    gpio_set_level(LCD_PIN_BL, 1);

    ESP_LOGI(TAG, "Display init done");
    return ESP_OK;
}
