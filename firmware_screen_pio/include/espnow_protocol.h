#pragma once

#include <stdint.h>
#include <string.h>

#define NUM_RELAYS 3

/* ---- MAC addresses (update after reading from each board) ---- */
/* Run esp_wifi_get_mac(WIFI_IF_STA, mac) on each board to get these */
#define RELAY_ESP_MAC  {0x02, 0x00, 0x00, 0x00, 0x00, 0x01}  // T-Relay MAC
#define SCREEN_ESP_MAC {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}  // TODO: set after first boot

/* ---- Message types ---- */
typedef enum {
    MSG_MANUAL_TRIGGER = 0x01,  /* Screen -> Relay: trigger relay N now */
    MSG_SCHEDULE_SET   = 0x02,  /* Screen -> Relay: set HH:MM for relay N */
    MSG_STATE_UPDATE   = 0x03,  /* Relay -> Screen: full state broadcast */
    MSG_ACK            = 0x04,  /* Relay -> Screen: acknowledge a command */
} espnow_msg_type_t;

/* ---- Payloads ---- */

/* Screen -> Relay: manual trigger */
typedef struct {
    uint8_t relay_index;  /* 0, 1, or 2 */
} msg_manual_trigger_t;

/* Screen -> Relay: set schedule */
typedef struct {
    uint8_t relay_index;  /* 0, 1, or 2 */
    uint8_t hour;         /* 0-23 */
    uint8_t minute;       /* 0-59 */
    uint8_t day_offset;   /* 0 = daily, N>0 = skip today + next N-1 days for first fire */
} msg_schedule_set_t;

/* Relay -> Screen: periodic state broadcast */
typedef struct {
    uint8_t  schedule_hour[NUM_RELAYS];
    uint8_t  schedule_minute[NUM_RELAYS];
    int64_t  last_triggered[NUM_RELAYS];   /* epoch seconds, 0 = never */
    int64_t  first_fire_after[NUM_RELAYS]; /* epoch seconds; 0 = no gate (daily) */
    uint8_t  wifi_connected;
    uint8_t  rainmaker_connected;
} msg_state_update_t;

/* ---- Envelope ---- */
typedef struct {
    uint8_t msg_type;  /* espnow_msg_type_t */
    union {
        msg_manual_trigger_t trigger;
        msg_schedule_set_t   schedule;
        msg_state_update_t   state;
        uint8_t              ack_for_type;  /* MSG_ACK: which msg type was acked */
    } payload;
} espnow_message_t;

/* ---- Helper functions ---- */

/**
 * Build a manual trigger message.
 */
static inline void espnow_build_trigger(espnow_message_t *msg, uint8_t relay_index)
{
    memset(msg, 0, sizeof(*msg));
    msg->msg_type = MSG_MANUAL_TRIGGER;
    msg->payload.trigger.relay_index = relay_index;
}

/**
 * Build a schedule set message.
 */
static inline void espnow_build_schedule(espnow_message_t *msg,
                                          uint8_t relay_index,
                                          uint8_t hour,
                                          uint8_t minute,
                                          uint8_t day_offset)
{
    memset(msg, 0, sizeof(*msg));
    msg->msg_type = MSG_SCHEDULE_SET;
    msg->payload.schedule.relay_index = relay_index;
    msg->payload.schedule.hour = hour;
    msg->payload.schedule.minute = minute;
    msg->payload.schedule.day_offset = day_offset;
}

/**
 * Build an ACK message.
 */
static inline void espnow_build_ack(espnow_message_t *msg, uint8_t acked_type)
{
    memset(msg, 0, sizeof(*msg));
    msg->msg_type = MSG_ACK;
    msg->payload.ack_for_type = acked_type;
}
