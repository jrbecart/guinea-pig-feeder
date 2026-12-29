#include "relay_control.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "espnow_protocol.h"

static const char *TAG = "relay_ctrl";

/* LilyGo T-Relay 4CH GPIO mapping */
static const gpio_num_t relay_gpios[NUM_RELAYS] = {
    GPIO_NUM_21,  /* Relay 1 */
    GPIO_NUM_19,  /* Relay 2 */
    GPIO_NUM_18,  /* Relay 3 */
    /* GPIO_NUM_5 = Relay 4 (unused) */
};
#define STATUS_LED_GPIO  GPIO_NUM_25  /* Power-on status LED (active LOW) */
#define LED_ON()         gpio_set_level(STATUS_LED_GPIO, 0)
#define LED_OFF()        gpio_set_level(STATUS_LED_GPIO, 1)

static volatile bool s_wifi_connected = false;

static void status_led_task(void *arg)
{
    while (1) {
        if (s_wifi_connected) {
            LED_ON();
            vTaskDelay(pdMS_TO_TICKS(500));
        } else {
            /* Blink at 2 Hz while waiting for WiFi */
            LED_ON();
            vTaskDelay(pdMS_TO_TICKS(250));
            LED_OFF();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
}

void status_led_set_connected(bool connected)
{
    s_wifi_connected = connected;
}

esp_err_t relay_init(void)
{
    gpio_config_t io_conf = {
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
        .pin_bit_mask = 0,
    };

    for (int i = 0; i < NUM_RELAYS; i++) {
        io_conf.pin_bit_mask |= (1ULL << relay_gpios[i]);
    }
    io_conf.pin_bit_mask |= (1ULL << STATUS_LED_GPIO);

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure relay GPIOs: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Ensure all relays start LOW (off) */
    for (int i = 0; i < NUM_RELAYS; i++) {
        gpio_set_level(relay_gpios[i], 0);
    }
    /* Start with LED off; the task will blink it until WiFi connects */
    LED_OFF();

    /* Spawn status LED task */
    xTaskCreate(status_led_task, "status_led", 2048, NULL, 5, NULL);

    ESP_LOGI(TAG, "Relay GPIOs initialized (pins 21, 19, 18); status LED on GPIO %d",
             STATUS_LED_GPIO);
    return ESP_OK;
}

void relay_pulse(uint8_t index)
{
    if (index >= NUM_RELAYS) {
        ESP_LOGE(TAG, "Invalid relay index: %d", index);
        return;
    }

    ESP_LOGI(TAG, "Pulsing relay %d (GPIO %d) for %d ms",
             index, relay_gpios[index], RELAY_PULSE_MS);

    gpio_set_level(relay_gpios[index], 1);
    vTaskDelay(pdMS_TO_TICKS(RELAY_PULSE_MS));
    gpio_set_level(relay_gpios[index], 0);
}
