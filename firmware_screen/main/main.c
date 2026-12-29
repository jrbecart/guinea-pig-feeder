#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

#include "wifi_init.h"
#include "display.h"
#include "touch.h"
#include "ui.h"
#include "espnow_comm.h"

static const char *TAG = "main";

#define DISP_TEST 0  /* 1 = run color test pattern, 0 = run real UI */

static void test_pattern(esp_lcd_panel_handle_t panel)
{
    /* 320 pixels x 2 bytes = 640 bytes per row */
    uint8_t *row = malloc(320 * 2);
    if (!row) return;

    /* Raw byte pairs sent directly. Each pair is one RGB565 pixel.
     * On the wire ILI9341 expects HIGH byte first.
     * RED  = 11111 000000 00000 = 0xF800 -> bytes [0xF8, 0x00]
     * GREEN= 00000 111111 00000 = 0x07E0 -> bytes [0x07, 0xE0]
     * BLUE = 00000 000000 11111 = 0x001F -> bytes [0x00, 0x1F]
     */
    struct { uint8_t hi, lo; const char *name; } colors[] = {
        {0xF8, 0x00, "RED   (0xF800 BE)"},
        {0x00, 0xF8, "RED   (0x00F8 LE)"},
        {0x07, 0xE0, "GREEN (0x07E0 BE)"},
        {0xE0, 0x07, "GREEN (0xE007 LE)"},
        {0x00, 0x1F, "BLUE  (0x001F BE)"},
        {0x1F, 0x00, "BLUE  (0x1F00 LE)"},
        {0xFF, 0xFF, "WHITE (0xFFFF)"},
        {0x00, 0x00, "BLACK (0x0000)"},
    };
    int n = sizeof(colors) / sizeof(colors[0]);

    while (1) {
        for (int c = 0; c < n; c++) {
            ESP_LOGI(TAG, "Test color: %s", colors[c].name);
            for (int x = 0; x < 320; x++) {
                row[x*2]   = colors[c].hi;
                row[x*2+1] = colors[c].lo;
            }
            for (int y = 0; y < 240; y++) {
                esp_lcd_panel_draw_bitmap(panel, 0, y, 320, y + 1, row);
            }
            vTaskDelay(pdMS_TO_TICKS(3000));
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== Guinea Pig Feeder - Screen Controller ===");

    /* Initialize NVS */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* Create default event loop */
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    /* Connect WiFi and sync time */
    ESP_ERROR_CHECK(wifi_init());

    /* Initialize display */
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t panel_io = NULL;
    ESP_ERROR_CHECK(display_init(&panel, &panel_io));

#if DISP_TEST
    ESP_LOGI(TAG, "Running display test pattern (no LVGL)");
    test_pattern(panel);  /* Never returns */
#endif

    /* Initialize touch */
    esp_lcd_touch_handle_t touch = NULL;
    ESP_ERROR_CHECK(touchpad_init(&touch));

    /* Initialize LVGL UI */
    ESP_ERROR_CHECK(ui_init(panel, panel_io, touch));

    /* Initialize ESP-NOW (after WiFi channel is locked) */
    ESP_ERROR_CHECK(espnow_comm_init());

    ESP_LOGI(TAG, "Initialization complete. Screen is running.");
}
