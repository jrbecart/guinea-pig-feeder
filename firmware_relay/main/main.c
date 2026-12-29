#include <stdio.h>

#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_event.h"

#include "wifi_init.h"
#include "relay_control.h"
#include "scheduler.h"
#include "rainmaker_setup.h"
#include "espnow_comm.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "=== Guinea Pig Feeder - Relay Controller ===");

    /* Initialize NVS */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* Create default event loop */
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    /* Initialize relay GPIOs */
    ESP_ERROR_CHECK(relay_init());

    /* Load schedules from NVS */
    ESP_ERROR_CHECK(scheduler_init());

    /* Start WiFi. Non-blocking: everything below comes up regardless of whether
     * the network is reachable, so a router outage or a changed SSID can no
     * longer stop the feeder from running. */
    ESP_ERROR_CHECK(wifi_init());

    /* ESP-NOW needs WiFi started but not associated (the screen peer uses
     * channel 0 = follow the STA channel), so the screen's FEED NOW button
     * keeps working while the uplink is down. */
    ESP_ERROR_CHECK(espnow_comm_init());

    /* Start the scheduler task. It holds off firing until the clock is synced
     * and resumes on its own once it is. */
    scheduler_start_task();

    /* RainMaker last: it is the only genuinely cloud-dependent piece, and it
     * connects by itself whenever the network returns. */
    esp_err_t rmaker_ret = rainmaker_setup();
    if (rmaker_ret != ESP_OK) {
        ESP_LOGW(TAG, "RainMaker init failed (%s) — running without cloud control",
                 esp_err_to_name(rmaker_ret));
    }

    ESP_LOGI(TAG, "Initialization complete. Feeder is running.");
}
