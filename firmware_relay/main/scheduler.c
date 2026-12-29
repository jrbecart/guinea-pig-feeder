#include "scheduler.h"

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "relay_control.h"
#include "espnow_comm.h"
#include "rainmaker_setup.h"

static const char *TAG = "scheduler";

#define NVS_NAMESPACE "feeder_sched"
#define SCHEDULER_CHECK_INTERVAL_S 30

/* Any epoch below this means NTP has not synced yet (an unsynced ESP32 starts
 * at 1970). 1735689600 = 2025-01-01, safely before this firmware existed. */
#define TIME_VALID_THRESHOLD 1735689600LL

/* How many unsynced checks between "still waiting for time" log lines. */
#define TIME_WAIT_LOG_EVERY 20

/* Default schedules: Dinner 1, Breakfast, Dinner 2 */
static const schedule_time_t default_schedules[NUM_RELAYS] = {
    { .hour = 17, .minute = 0  },  /* Relay 0: Dinner 1 (5pm) */
    { .hour = 8,  .minute = 0  },  /* Relay 1: Breakfast (8am) */
    { .hour = 17, .minute = 0  },  /* Relay 2: Dinner 2 (5pm) */
};

static schedule_time_t s_schedules[NUM_RELAYS];
static int64_t s_last_triggered[NUM_RELAYS] = {0};
static int s_last_triggered_day[NUM_RELAYS] = {-1, -1, -1};  /* day-of-year guard */
static int64_t s_first_fire_after[NUM_RELAYS] = {0};  /* suppress fires before this epoch */

/* Compute today's HH:MM as an epoch (may already be in the past today). */
static time_t compute_today_at(uint8_t hour, uint8_t minute)
{
    time_t now;
    time(&now);
    struct tm tm_target;
    localtime_r(&now, &tm_target);
    tm_target.tm_hour = hour;
    tm_target.tm_min = minute;
    tm_target.tm_sec = 0;
    return mktime(&tm_target);
}

bool scheduler_time_is_valid(void)
{
    time_t now;
    time(&now);
    return (int64_t)now > TIME_VALID_THRESHOLD;
}

uint8_t scheduler_get_day_offset_remaining(uint8_t relay_index)
{
    if (relay_index >= NUM_RELAYS) return 0;

    int64_t ffa = s_first_fire_after[relay_index];
    if (ffa <= 0 || !scheduler_time_is_valid()) return 0;

    /* scheduler_set() stored: today_at_hhmm + N*86400 - 1. Recomputing
     * today_at_hhmm against *today* turns that back into the number of days
     * still remaining, so the value counts down and survives reboots. */
    int64_t today_at = (int64_t)compute_today_at(s_schedules[relay_index].hour,
                                                 s_schedules[relay_index].minute);
    int64_t delta = ffa + 1 - today_at;
    if (delta <= 0) return 0;

    int64_t days = (delta + 86399) / 86400;  /* ceil, tolerates DST drift */
    if (days > 255) days = 255;
    return (uint8_t)days;
}

static void load_from_nvs(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);

    for (int i = 0; i < NUM_RELAYS; i++) {
        char key_h[12], key_m[12], key_ffa[12];
        snprintf(key_h, sizeof(key_h), "sched_h%d", i);
        snprintf(key_m, sizeof(key_m), "sched_m%d", i);
        snprintf(key_ffa, sizeof(key_ffa), "ffa_%d", i);

        uint8_t h = default_schedules[i].hour;
        uint8_t m = default_schedules[i].minute;
        int64_t ffa = 0;

        if (err == ESP_OK) {
            nvs_get_u8(handle, key_h, &h);
            nvs_get_u8(handle, key_m, &m);
            nvs_get_i64(handle, key_ffa, &ffa);
        }

        s_schedules[i].hour = h;
        s_schedules[i].minute = m;
        s_first_fire_after[i] = ffa;

        if (ffa > 0) {
            ESP_LOGI(TAG, "Relay %d schedule: %02d:%02d (first fire after epoch %lld)",
                     i, h, m, (long long)ffa);
        } else {
            ESP_LOGI(TAG, "Relay %d schedule: %02d:%02d (daily)", i, h, m);
        }
    }

    if (err == ESP_OK) {
        nvs_close(handle);
    }
}

esp_err_t scheduler_init(void)
{
    load_from_nvs();
    return ESP_OK;
}

esp_err_t scheduler_set(uint8_t relay_index, uint8_t hour, uint8_t minute,
                        uint8_t day_offset)
{
    if (relay_index >= NUM_RELAYS || hour > 23 || minute > 59) {
        return ESP_ERR_INVALID_ARG;
    }

    s_schedules[relay_index].hour = hour;
    s_schedules[relay_index].minute = minute;

    /* Reset the day guard so the new schedule can match */
    s_last_triggered_day[relay_index] = -1;

    int64_t first_fire_after = 0;
    if (day_offset > 0) {
        /* +N means "first fire is N days from today at HH:MM".
         * +1 = tomorrow at HH:MM, +2 = day after, etc. — regardless of whether
         * today's HH:MM has already passed. */
        time_t today_at_hhmm = compute_today_at(hour, minute);
        first_fire_after = (int64_t)today_at_hhmm + (int64_t)day_offset * 24 * 3600;
        /* Subtract 1 second so the comparison `now >= first_fire_after` is inclusive
         * of the target minute when the check task wakes at exactly HH:MM:00. */
        first_fire_after -= 1;
    }
    s_first_fire_after[relay_index] = first_fire_after;

    /* Persist to NVS */
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        char key_h[12], key_m[12], key_ffa[12];
        snprintf(key_h, sizeof(key_h), "sched_h%d", relay_index);
        snprintf(key_m, sizeof(key_m), "sched_m%d", relay_index);
        snprintf(key_ffa, sizeof(key_ffa), "ffa_%d", relay_index);
        nvs_set_u8(handle, key_h, hour);
        nvs_set_u8(handle, key_m, minute);
        nvs_set_i64(handle, key_ffa, first_fire_after);
        nvs_commit(handle);
        nvs_close(handle);
    }

    if (day_offset > 0) {
        ESP_LOGI(TAG, "Relay %d schedule updated to %02d:%02d +%dd (first fire epoch %lld)",
                 relay_index, hour, minute, day_offset, (long long)first_fire_after);
    } else {
        ESP_LOGI(TAG, "Relay %d schedule updated to %02d:%02d (daily)",
                 relay_index, hour, minute);
    }
    return ESP_OK;
}

schedule_time_t scheduler_get(uint8_t relay_index)
{
    if (relay_index >= NUM_RELAYS) {
        return (schedule_time_t){0, 0};
    }
    return s_schedules[relay_index];
}

int64_t scheduler_get_last_triggered(uint8_t relay_index)
{
    if (relay_index >= NUM_RELAYS) return 0;
    return s_last_triggered[relay_index];
}

void scheduler_set_last_triggered(uint8_t relay_index, int64_t epoch)
{
    if (relay_index < NUM_RELAYS) {
        s_last_triggered[relay_index] = epoch;
    }
}

int64_t scheduler_get_first_fire_after(uint8_t relay_index)
{
    if (relay_index >= NUM_RELAYS) return 0;
    return s_first_fire_after[relay_index];
}

void scheduler_fill_state(msg_state_update_t *state)
{
    for (int i = 0; i < NUM_RELAYS; i++) {
        state->schedule_hour[i] = s_schedules[i].hour;
        state->schedule_minute[i] = s_schedules[i].minute;
        state->last_triggered[i] = s_last_triggered[i];
        state->first_fire_after[i] = s_first_fire_after[i];
    }
}

static void scheduler_task(void *arg)
{
    ESP_LOGI(TAG, "Scheduler task started (check every %ds)", SCHEDULER_CHECK_INTERVAL_S);

    bool time_was_valid = false;
    int unsynced_checks = 0;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(SCHEDULER_CHECK_INTERVAL_S * 1000));

        /* Never fire against an unsynced clock — it would trigger at an
         * arbitrary wall-clock time. Wait instead; the task stays alive so
         * feeding resumes by itself whenever the network comes back. */
        if (!scheduler_time_is_valid()) {
            if (unsynced_checks % TIME_WAIT_LOG_EVERY == 0) {
                ESP_LOGW(TAG, "Clock not synced yet — scheduled feeds are on hold "
                              "(manual triggers still work)");
            }
            unsynced_checks++;
            time_was_valid = false;
            continue;
        }

        if (!time_was_valid) {
            time_was_valid = true;
            unsynced_checks = 0;
            ESP_LOGI(TAG, "Clock synced — scheduler active");
            /* Now that the clock is good, the "+N" day offsets and countdowns
             * can be computed properly. Push the corrected values out. */
            rainmaker_update_params();
            espnow_broadcast_state();
        }

        time_t now;
        struct tm timeinfo;
        time(&now);
        localtime_r(&now, &timeinfo);

        for (int i = 0; i < NUM_RELAYS; i++) {
            if (timeinfo.tm_hour == s_schedules[i].hour &&
                timeinfo.tm_min == s_schedules[i].minute &&
                timeinfo.tm_yday != s_last_triggered_day[i] &&
                (int64_t)now >= s_first_fire_after[i]) {

                ESP_LOGI(TAG, "Scheduled trigger for relay %d at %02d:%02d",
                         i, s_schedules[i].hour, s_schedules[i].minute);

                relay_pulse(i);
                s_last_triggered[i] = (int64_t)now;
                s_last_triggered_day[i] = timeinfo.tm_yday;

                /* Clear the offset gate now that the delayed fire happened;
                 * subsequent daily fires are not restricted. */
                if (s_first_fire_after[i] != 0) {
                    s_first_fire_after[i] = 0;
                    nvs_handle_t handle;
                    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
                        char key_ffa[12];
                        snprintf(key_ffa, sizeof(key_ffa), "ffa_%d", i);
                        nvs_set_i64(handle, key_ffa, 0);
                        nvs_commit(handle);
                        nvs_close(handle);
                    }
                }

                /* Broadcast state update via ESP-NOW */
                espnow_broadcast_state();
            }
        }
    }
}

void scheduler_start_task(void)
{
    xTaskCreate(scheduler_task, "scheduler", 4096, NULL, 5, NULL);
}
