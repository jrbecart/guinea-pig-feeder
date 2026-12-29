#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "espnow_protocol.h"

typedef struct {
    uint8_t hour;
    uint8_t minute;
} schedule_time_t;

/**
 * Load schedules from NVS (or set defaults).
 */
esp_err_t scheduler_init(void);

/**
 * Set the daily trigger time for a relay and persist to NVS.
 *
 * day_offset: 0 = daily (fire today if HH:MM still ahead, else tomorrow).
 *             N>0 = first fire is exactly N days from today at HH:MM
 *                   (e.g. +1 = tomorrow, +2 = day after). After the first
 *                   fire, the schedule resumes daily.
 */
esp_err_t scheduler_set(uint8_t relay_index, uint8_t hour, uint8_t minute,
                        uint8_t day_offset);

/**
 * Get the schedule for a relay.
 */
schedule_time_t scheduler_get(uint8_t relay_index);

/**
 * Get the epoch time before which the next fire is suppressed
 * (0 = no restriction).
 */
int64_t scheduler_get_first_fire_after(uint8_t relay_index);

/**
 * Get the *remaining* day offset for a relay: how many days from today until
 * the first (delayed) fire. Returns 0 when no gate is armed, when the gate has
 * already elapsed, or when the clock has not been synced yet.
 *
 * This is the inverse of the day_offset passed to scheduler_set(), recomputed
 * against today — so it counts down as days pass and survives a reboot.
 */
uint8_t scheduler_get_day_offset_remaining(uint8_t relay_index);

/**
 * True once the clock has been synced (NTP). The scheduler refuses to fire
 * before this, since an unsynced ESP32 starts at the epoch and would otherwise
 * trigger at an arbitrary wall-clock time.
 */
bool scheduler_time_is_valid(void);

/**
 * Get the epoch time of the last trigger for a relay (0 = never).
 */
int64_t scheduler_get_last_triggered(uint8_t relay_index);

/**
 * Record that a relay was triggered now.
 */
void scheduler_set_last_triggered(uint8_t relay_index, int64_t epoch);

/**
 * Fill a state update message with current scheduler data.
 */
void scheduler_fill_state(msg_state_update_t *state);

/**
 * Start the scheduler FreeRTOS task (checks every 30s).
 */
void scheduler_start_task(void);
