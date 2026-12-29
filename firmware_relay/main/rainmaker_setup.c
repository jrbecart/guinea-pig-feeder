#include "rainmaker_setup.h"

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include <esp_rmaker_core.h>
#include <esp_rmaker_standard_types.h>
#include <esp_rmaker_standard_params.h>
#include <esp_rmaker_schedule.h>
#include <esp_rmaker_console.h>

#include "espnow_protocol.h"
#include "relay_control.h"
#include "scheduler.h"
#include "espnow_comm.h"

static const char *TAG = "rainmaker";

static esp_rmaker_device_t *s_device = NULL;

static const char *trigger_param_names[NUM_RELAYS] = {
    "Trigger Relay 1", "Trigger Relay 2", "Trigger Relay 3"
};
static const char *schedule_param_names[NUM_RELAYS] = {
    "Schedule 1", "Schedule 2", "Schedule 3"
};
static const char *next_trigger_param_names[NUM_RELAYS] = {
    "Next Trigger 1", "Next Trigger 2", "Next Trigger 3"
};

/* Render a schedule as the user-facing string: "HH:MM" or "HH:MM +N".
 * Single source of truth — boot-time init and post-write refresh both use it,
 * so the displayed value can't drift from the armed gate. */
static void format_schedule_str(uint8_t hour, uint8_t minute, uint8_t day_offset,
                                 char *buf, size_t buf_size)
{
    if (day_offset > 0) {
        snprintf(buf, buf_size, "%02d:%02d +%d", hour, minute, day_offset);
    } else {
        snprintf(buf, buf_size, "%02d:%02d", hour, minute);
    }
}

static void format_next_trigger(uint8_t sched_hour, uint8_t sched_min,
                                 int64_t first_fire_after,
                                 char *buf, size_t buf_size)
{
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);

    /* Calculate seconds until next natural trigger */
    int now_secs = timeinfo.tm_hour * 3600 + timeinfo.tm_min * 60 + timeinfo.tm_sec;
    int sched_secs = sched_hour * 3600 + sched_min * 60;
    int64_t diff = sched_secs - now_secs;
    if (diff <= 0) {
        diff += 24 * 3600;  /* next day */
    }

    /* If a first-fire-after gate is set, push diff out to that gate. */
    if (first_fire_after > 0) {
        int64_t gated = first_fire_after - (int64_t)now;
        if (gated > diff) diff = gated;
    }

    int64_t days  = diff / (24 * 3600);
    int64_t hours = (diff % (24 * 3600)) / 3600;
    int64_t mins  = (diff % 3600) / 60;
    if (days > 0) {
        snprintf(buf, buf_size, "in %lldd %lldh %02lldm",
                 (long long)days, (long long)hours, (long long)mins);
    } else {
        snprintf(buf, buf_size, "in %lldh %02lldm", (long long)hours, (long long)mins);
    }
}

/* Parse "HH:MM" or "HH:MM +N" (also accepts "HH:MM+N"). Returns true on success. */
static bool parse_schedule_str(const char *s, int *h, int *m, int *day_offset)
{
    *day_offset = 0;
    if (sscanf(s, "%d:%d", h, m) != 2) return false;
    if (*h < 0 || *h > 23 || *m < 0 || *m > 59) return false;

    const char *plus = strchr(s, '+');
    if (plus) {
        int off = 0;
        if (sscanf(plus + 1, "%d", &off) == 1 && off >= 0 && off <= 30) {
            *day_offset = off;
        }
    }
    return true;
}

static esp_err_t write_cb(const esp_rmaker_device_t *device,
                           const esp_rmaker_param_t *param,
                           const esp_rmaker_param_val_t val,
                           void *priv_data,
                           esp_rmaker_write_ctx_t *ctx)
{
    const char *name = esp_rmaker_param_get_name(param);

    /* Check trigger buttons */
    for (int i = 0; i < NUM_RELAYS; i++) {
        if (strcmp(name, trigger_param_names[i]) == 0 && val.val.b) {
            ESP_LOGI(TAG, "RainMaker: manual trigger relay %d", i);
            relay_pulse(i);

            time_t now;
            time(&now);
            scheduler_set_last_triggered(i, (int64_t)now);

            /* Reset button to false */
            esp_rmaker_param_update_and_report(
                esp_rmaker_device_get_param_by_name(s_device, trigger_param_names[i]),
                esp_rmaker_bool(false));

            espnow_broadcast_state();
            rainmaker_update_params();
            return ESP_OK;
        }
    }

    /* Check schedule params */
    for (int i = 0; i < NUM_RELAYS; i++) {
        if (strcmp(name, schedule_param_names[i]) == 0 && val.val.s) {
            int h, m, day_offset;
            if (parse_schedule_str(val.val.s, &h, &m, &day_offset)) {
                ESP_LOGI(TAG, "RainMaker: set relay %d schedule to %02d:%02d +%d",
                         i, h, m, day_offset);
                scheduler_set(i, (uint8_t)h, (uint8_t)m, (uint8_t)day_offset);

                /* rainmaker_update_params() below re-renders the schedule
                 * string from scheduler state, so there's nothing to normalize
                 * here — keeping it in one place is what stops the displayed
                 * value from drifting away from the armed gate. */
                espnow_broadcast_state();
                rainmaker_update_params();
            } else {
                ESP_LOGW(TAG, "Invalid schedule format: %s (expected HH:MM or HH:MM +N)",
                         val.val.s);
            }
            return ESP_OK;
        }
    }

    ESP_LOGW(TAG, "Unknown param write: %s", name);
    return ESP_OK;
}

esp_err_t rainmaker_setup(void)
{
    /* Initialize RainMaker */
    esp_rmaker_config_t rmaker_cfg = {
        .enable_time_sync = false,  /* We handle NTP ourselves */
    };
    esp_rmaker_node_t *node = esp_rmaker_node_init(&rmaker_cfg, "Guinea Pig Feeder", "Feeder");
    if (!node) {
        ESP_LOGE(TAG, "Failed to init RainMaker node");
        return ESP_FAIL;
    }

    /* Create device */
    s_device = esp_rmaker_device_create("Guinea Feeder", NULL, NULL);
    if (!s_device) {
        ESP_LOGE(TAG, "Failed to create device");
        return ESP_FAIL;
    }
    esp_rmaker_device_add_cb(s_device, write_cb, NULL);

    /* Add trigger buttons (momentary push-button UI) */
    for (int i = 0; i < NUM_RELAYS; i++) {
        esp_rmaker_param_t *p = esp_rmaker_param_create(
            trigger_param_names[i], NULL,
            esp_rmaker_bool(false),
            PROP_FLAG_READ | PROP_FLAG_WRITE);
        esp_rmaker_param_add_ui_type(p, ESP_RMAKER_UI_TRIGGER);
        esp_rmaker_device_add_param(s_device, p);
    }

    /* Add schedule params (string, read/write).
     * Format: "HH:MM" for daily, or "HH:MM +N" to skip today and the next N-1 days
     * (first fire is N days past the next natural occurrence). */
    for (int i = 0; i < NUM_RELAYS; i++) {
        schedule_time_t sched = scheduler_get(i);
        /* Reconstruct any armed "+N" gate so a reboot doesn't silently show a
         * plain daily schedule while the delay is still in effect. If the clock
         * isn't synced yet this returns 0; the scheduler task pushes the
         * corrected value once NTP lands. */
        char time_str[32];
        format_schedule_str(sched.hour, sched.minute,
                            scheduler_get_day_offset_remaining(i),
                            time_str, sizeof(time_str));

        esp_rmaker_param_t *p = esp_rmaker_param_create(
            schedule_param_names[i], NULL,
            esp_rmaker_str(time_str),
            PROP_FLAG_READ | PROP_FLAG_WRITE);
        esp_rmaker_param_add_ui_type(p, ESP_RMAKER_UI_TEXT);
        esp_rmaker_device_add_param(s_device, p);
    }

    /* Add next-trigger params (string, read-only) */
    for (int i = 0; i < NUM_RELAYS; i++) {
        esp_rmaker_param_t *p = esp_rmaker_param_create(
            next_trigger_param_names[i], NULL,
            esp_rmaker_str("--"),
            PROP_FLAG_READ);
        esp_rmaker_param_add_ui_type(p, ESP_RMAKER_UI_TEXT);
        esp_rmaker_device_add_param(s_device, p);
    }

    esp_rmaker_node_add_device(node, s_device);

    /* Enable OTA */
    esp_rmaker_ota_enable_default();

    /* Enable timezone service */
    esp_rmaker_timezone_service_enable();

    /* Enable RainMaker's built-in schedule service.
     * Adds a "Schedules" tab in the app where users can create
     * triggers (e.g., "Trigger Relay 1 = true at 17:00 every day"). */
    esp_rmaker_schedule_enable();

    /* Enable interactive console (provides 'add-user' command via serial
     * for one-time user-node mapping). */
    esp_rmaker_console_init();

    /* Start RainMaker */
    esp_err_t err = esp_rmaker_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start RainMaker: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "RainMaker started");
    return ESP_OK;
}

void rainmaker_update_params(void)
{
    if (!s_device) return;

    for (int i = 0; i < NUM_RELAYS; i++) {
        schedule_time_t sched = scheduler_get(i);
        int64_t ffa = scheduler_get_first_fire_after(i);

        /* Re-render the schedule string from scheduler state. Safe to rewrite
         * now that the "+N" suffix is reconstructed rather than remembered,
         * so it stays correct across reboots and counts down as days pass. */
        char sched_str[32];
        format_schedule_str(sched.hour, sched.minute,
                            scheduler_get_day_offset_remaining(i),
                            sched_str, sizeof(sched_str));
        esp_rmaker_param_update_and_report(
            esp_rmaker_device_get_param_by_name(s_device, schedule_param_names[i]),
            esp_rmaker_str(sched_str));

        char countdown[40];
        format_next_trigger(sched.hour, sched.minute, ffa, countdown, sizeof(countdown));
        esp_rmaker_param_update_and_report(
            esp_rmaker_device_get_param_by_name(s_device, next_trigger_param_names[i]),
            esp_rmaker_str(countdown));
    }
}
