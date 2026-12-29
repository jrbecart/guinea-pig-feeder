#include "espnow_comm.h"

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "espnow_protocol.h"
#include "relay_control.h"
#include "scheduler.h"
#include "wifi_init.h"
#include "rainmaker_setup.h"

static const char *TAG = "espnow_relay";

static uint8_t s_screen_mac[] = SCREEN_ESP_MAC;

#define STATE_BROADCAST_INTERVAL_US (10 * 1000 * 1000)  /* 10 seconds */

static esp_timer_handle_t s_broadcast_timer = NULL;

static void on_data_recv(const esp_now_recv_info_t *info,
                          const uint8_t *data, int data_len)
{
    if (data_len < 1) return;

    const espnow_message_t *msg = (const espnow_message_t *)data;

    switch (msg->msg_type) {
    case MSG_MANUAL_TRIGGER: {
        uint8_t idx = msg->payload.trigger.relay_index;
        if (idx < NUM_RELAYS) {
            ESP_LOGI(TAG, "ESP-NOW: manual trigger relay %d", idx);
            relay_pulse(idx);

            time_t now;
            time(&now);
            scheduler_set_last_triggered(idx, (int64_t)now);

            /* Send ACK */
            espnow_message_t ack;
            espnow_build_ack(&ack, MSG_MANUAL_TRIGGER);
            esp_now_send(s_screen_mac, (uint8_t *)&ack, sizeof(ack));

            espnow_broadcast_state();
            rainmaker_update_params();
        }
        break;
    }
    case MSG_SCHEDULE_SET: {
        uint8_t idx = msg->payload.schedule.relay_index;
        uint8_t h = msg->payload.schedule.hour;
        uint8_t m = msg->payload.schedule.minute;
        uint8_t off = msg->payload.schedule.day_offset;
        if (idx < NUM_RELAYS) {
            ESP_LOGI(TAG, "ESP-NOW: set relay %d schedule to %02d:%02d +%d", idx, h, m, off);
            scheduler_set(idx, h, m, off);

            /* Send ACK */
            espnow_message_t ack;
            espnow_build_ack(&ack, MSG_SCHEDULE_SET);
            esp_now_send(s_screen_mac, (uint8_t *)&ack, sizeof(ack));

            espnow_broadcast_state();
            rainmaker_update_params();
        }
        break;
    }
    default:
        ESP_LOGW(TAG, "Unknown ESP-NOW message type: 0x%02x", msg->msg_type);
        break;
    }
}

static void broadcast_timer_cb(void *arg)
{
    espnow_broadcast_state();
}

esp_err_t espnow_comm_init(void)
{
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_data_recv));

    /* Add screen ESP as peer */
    esp_now_peer_info_t peer = {
        .channel = 0,  /* Use current WiFi channel */
        .ifidx = WIFI_IF_STA,
        .encrypt = false,
    };
    memcpy(peer.peer_addr, s_screen_mac, 6);
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));

    ESP_LOGI(TAG, "ESP-NOW initialized, screen peer added");

    /* Start periodic state broadcast timer */
    esp_timer_create_args_t timer_args = {
        .callback = broadcast_timer_cb,
        .name = "espnow_broadcast",
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_broadcast_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_broadcast_timer, STATE_BROADCAST_INTERVAL_US));

    return ESP_OK;
}

void espnow_broadcast_state(void)
{
    espnow_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_type = MSG_STATE_UPDATE;

    scheduler_fill_state(&msg.payload.state);
    msg.payload.state.wifi_connected = wifi_is_connected() ? 1 : 0;
    msg.payload.state.rainmaker_connected = 1;  /* TODO: track actual RainMaker state */

    esp_err_t err = esp_now_send(s_screen_mac, (uint8_t *)&msg, sizeof(msg));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to send state broadcast: %s", esp_err_to_name(err));
    }
}
