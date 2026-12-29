# 🐹 Guinea Pig Automatic Feeder

> A dual-ESP32 IoT system to automatically open refrigerated salad-box doors on a daily schedule, with manual override from a touchscreen or phone app.

---

## The Problem

Three guinea pigs. Three refrigerated boxes of salad. Three meals a day.
Need: doors open on a fixed schedule, ideally with a way to feed early on demand.

## The Solution

Two ESP32 boards working together:

```
                                              ┌────────┐    ┌──────────────┐
                                              │  Wall  │ ─▶ │  USB battery │
                                              │ outlet │    │  bank (UPS)  │
                                              └────────┘    └──────┬───────┘
                                                                   │ powers
                                                                   ▼
┌──────────────────────┐                    ┌──────────────────────┐
│   CYD Touchscreen    │                    │     T-Relay (4CH)    │
│  3 columns + Feed    │ ◀── ESP-NOW ─────▶ │   3 momentary pulses │
│  Now buttons + clock │                    │   on a daily schedule│
└──────────────────────┘                    └──────────┬───────────┘
            │                                          │
            └────────── shared WiFi (NTP) ─────────────┤
                                                       │
                                                       ▼
                                            ┌──────────────────────┐
                                            │   ESP RainMaker      │ ◀── Phone app
                                            │   cloud + scheduler  │
                                            └──────────────────────┘

  Camera (front-mounted)  ─▶  remote monitoring + live captions
```

---

## Hardware

| Board / Device | Role | Why |
|----------------|------|-----|
| **LilyGo T-Relay 4CH** (ESP32) | Drives 3 doors with 500 ms relay pulses | Pre-built relay board, simple wiring |
| **ESP32-2432S028** (Cheap Yellow Display) | Touchscreen UI: clock, schedule, Feed Now buttons | Cheap (~$15), built-in 320×240 ILI9341 + XPT2046 touch |
| **USB battery bank** (pass-through) | Powers the T-Relay; wall charger plugs into the bank | Bridges short power outages without missing scheduled feedings |
| **Camera** (in front of the boxes) | Remote monitoring + live captions of feeding events | Confirms doors actually opened and the guinea pigs ate |

---

## Stack

- **Relay firmware**: ESP-IDF v5.4 + ESP RainMaker (cloud)
- **Screen firmware**: PlatformIO + Arduino + TFT_eSPI + LVGL 9.2
- **Inter-device**: ESP-NOW (low-latency peer-to-peer)
- **Cloud**: ESP RainMaker public service (Espressif-hosted)

---

## Features

### Local control
- 3 colored **FEED NOW** buttons on the touchscreen
- Live clock in landscape view
- "Next trigger in Xh Ym" countdown per feeder
- Status footer

### Remote control (RainMaker app)
- 3 momentary trigger push-buttons (Trigger Relay 1/2/3)
- 3 schedule fields with **per-relay day offset**: `HH:MM` (daily) or `HH:MM +N` (first fire N days from today, then daily)
- Built-in **Schedules tab** with proper time-picker UI for advanced rules
- **Cloud OTA updates** via the RainMaker dashboard — bump `version.txt`, upload, push

### "Away mode"
Each relay's `+N` offset is independent, so you can pre-program a trip without disturbing the daily pattern. Example, leaving after today's dinner:

| Relay | Schedule | First fire |
|---|---|---|
| Breakfast | `08:00 +1` | tomorrow 08:00 |
| Dinner    | `17:00 +1` | tomorrow 17:00 |
| Breakfast | `08:00 +2` | day after 08:00 |

After each delayed fire, that relay's gate auto-clears and it resumes daily — so when you're back home, the pattern is already restored.

### Reliability
- **Schedules persist in NVS** — if WiFi or cloud goes down, doors still open on time
- **Local NTP sync** — accurate clock even with intermittent WiFi
- **Status LED** (GPIO 25) blinks while waiting for WiFi, solid when connected — instant visual diagnostic
- **USB battery-bank pass-through power** — wall outlet charges the bank, the bank powers the T-Relay; if the wall power drops, the bank carries the relay through outages without missing feedings
- ESP-NOW link continues working between screen and relay even if WiFi drops temporarily

### Monitoring
- **Front-mounted camera** for remote monitoring with live captions — see the doors open in real time and verify the guinea pigs are eating
- Combined with the RainMaker app's trigger history, you can confirm any feeding event end-to-end

---

## Architecture

### Relay firmware (`firmware_relay/`)

```
main.c              ─── boot orchestration
wifi_init.c         ─── WiFi STA + NTP + LED state hooks
relay_control.c     ─── GPIO pulse + status-LED FreeRTOS task
scheduler.c         ─── NVS-backed daily times + 30s check loop
rainmaker_setup.c   ─── RainMaker device, params, schedule service, console
espnow_comm.c       ─── ESP-NOW peer (relay <-> screen)
```

### Screen firmware (`firmware_screen_pio/`)

```
src/main.cpp        ─── all-in-one Arduino sketch:
                          - WiFi + NTP
                          - TFT_eSPI display init (hardware rotation)
                          - XPT2046 touch on separate VSPI bus
                          - LVGL 9.2 UI (3 columns, header, footer)
                          - ESP-NOW peer + recv callback
include/lv_conf.h   ─── minimal LVGL config
include/espnow_protocol.h ─── shared message types (copied from common/)
```

### Shared protocol (`common/espnow_protocol/`)

- `MSG_MANUAL_TRIGGER` — screen → relay
- `MSG_SCHEDULE_SET` — screen → relay
- `MSG_STATE_UPDATE` — relay → screen (broadcast every 10 s)
- `MSG_ACK` — bidirectional

---

## Lessons Learned (the hard way)

| Pitfall | Symptom | Fix |
|--------|---------|-----|
| ESP-IDF `esp_lcd` on the CYD's ILI9341_2 chip | Mirrored text, split addressing, unreliable hit-testing | Switched to PIO+Arduino+TFT_eSPI |
| `lvgl_port` overrides panel orientation flags | Mirror calls in `display_init()` had no effect | Set rotation flags in `lvgl_port_display_cfg.rotation` instead |
| Phone app doesn't see device | Claim ≠ user-node mapping | `esp-rainmaker-cli test --addnode <id>` + `add-user ...` typed in serial |
| First ESP-NOW packet works, others lost | Arduino default WiFi power save drops packets | `WiFi.setSleep(false)` after `WiFi.mode(WIFI_STA)` |
| Status LED flashes once at boot, then off | LED is **active LOW** on the T-Relay | Drive GPIO 25 LOW to light, HIGH to extinguish |
| Relay reboots every 10 seconds | USB power bank auto-shutoff / brownout | Use a wall USB charger |

---

## Numbers

- **Code**: ~1,500 LOC across both firmwares (excluding generated/managed components)
- **Flash usage**: relay 1.1 MB / screen 1.1 MB (room to spare)
- **Build time**: ESP-IDF ~1 min, PIO ~30 s incremental
- **Latency**: ESP-NOW button-to-relay ~10 ms; cloud → relay ~500 ms
- **Days spent debugging the CYD display**: too many

---

## Future Ideas

- Move screen firmware to ESPHome → first-class Home Assistant integration
- Add per-feeder portion-size sensor (load cell / IR break-beam)
- Schedule presets ("weekday vs weekend")
- Battery backup with brownout-safe reboot

---

**Repo**: <https://github.com/Jrbecart/guinea-pig-feeder> · **License**: MIT
