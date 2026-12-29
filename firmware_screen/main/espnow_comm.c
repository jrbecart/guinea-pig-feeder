#include "espnow_comm.h"

#include <string.h>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_wifi.h"

#include "espnow_protocol.h"
#include "ui.h"

static const char *TAG = "espnow_screen";

static uint8_t s_relay_mac[] = RELAY_ESP_MAC;

static void on_data_recv(const esp_now_recv_info_t *info,
                          const uint8_t *data, int data_len)
{
    if (data_len < 1) return;

    const espnow_message_t *msg = (const espnow_message_t *)data;

    switch (msg->msg_type) {
    case MSG_STATE_UPDATE:
        ESP_LOGI(TAG, "Received state update from relay ESP");
        ui_update_state(&msg->payload.state);
        break;

    case MSG_ACK:
        ESP_LOGI(TAG, "Received ACK for msg type 0x%02x", msg->payload.ack_for_type);
        /* Could flash a button or show visual feedback */
        break;

    default:
        ESP_LOGW(TAG, "Unknown ESP-NOW message type: 0x%02x", msg->msg_type);
        break;
    }
}

esp_err_t espnow_comm_init(void)
{
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_data_recv));

    /* Add relay ESP as peer */
    esp_now_peer_info_t peer = {
        .channel = 0,  /* Use current WiFi channel */
        .ifidx = WIFI_IF_STA,
        .encrypt = false,
    };
    memcpy(peer.peer_addr, s_relay_mac, 6);
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));

    ESP_LOGI(TAG, "ESP-NOW initialized, relay peer added");
    return ESP_OK;
}

void espnow_send_trigger(uint8_t relay_index)
{
    espnow_message_t msg;
    espnow_build_trigger(&msg, relay_index);

    esp_err_t err = esp_now_send(s_relay_mac, (uint8_t *)&msg, sizeof(msg));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to send trigger: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Sent trigger for relay %d", relay_index);
    }
}

void espnow_send_schedule(uint8_t relay_index, uint8_t hour, uint8_t minute)
{
    espnow_message_t msg;
    espnow_build_schedule(&msg, relay_index, hour, minute, 0);

    esp_err_t err = esp_now_send(s_relay_mac, (uint8_t *)&msg, sizeof(msg));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to send schedule: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Sent schedule for relay %d: %02d:%02d", relay_index, hour, minute);
    }
}
