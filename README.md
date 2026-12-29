# Guinea Pig Automatic Feeder

Two ESP32 devices controlling 3 refrigerated salad-box doors on a daily schedule, with remote control via ESP RainMaker.

## Hardware

- **LilyGo T-Relay (ESP32 + 4 relays)** — drives 3 door mechanisms (relay 4 unused)
  - Relays on GPIO 21, 19, 18 (500 ms pulse to open)
  - No built-in USB — needs USB-to-TTL adapter (CH9102 etc.)
- **ESP32-2432S028** ("Cheap Yellow Display" / CYD) — touchscreen UI
  - 320×240 ILI9341 (ILI9341_2 variant) + XPT2046 touch
  - Built-in CH340 USB-to-serial

## Architecture

```
┌─────────────────┐                ┌──────────────────┐
│  CYD Touchscreen │                │   T-Relay (ESP32) │
│  (PIO + Arduino) │ ◀── ESP-NOW ──▶│   (ESP-IDF)       │
│  + LVGL UI       │                │   + RainMaker     │
└─────────────────┘                └──────────────────┘
        │                                     │
        └─────────────── WiFi ────────────────┘
                          │
                          ▼
                ┌──────────────────┐
                │  RainMaker Cloud │ ◀── Android app
                └──────────────────┘
```

- **WiFi** for both: NTP time sync, RainMaker (relay only)
- **ESP-NOW** between relay and screen for low-latency local commands
- **Schedules** stored in NVS on relay; screen displays state received via ESP-NOW

## Repository Layout

```
common/espnow_protocol/    Shared ESP-NOW message types (used by both firmwares)
firmware_relay/            ESP-IDF firmware for T-Relay (RainMaker, scheduler, relays)
firmware_screen_pio/       PlatformIO+Arduino firmware for CYD (LVGL UI, touch)
firmware_screen/           Old ESP-IDF screen firmware (kept for reference)
```

---

## Setup

### Prerequisites

- Linux/WSL2 (build environment)
- Python 3.10+
- For T-Relay: ESP-IDF v5.4
- For CYD: PlatformIO Core (`pio` CLI) or VS Code with PlatformIO extension
- USB-to-TTL adapter for T-Relay flashing
- WSL2 only: `usbipd-win` to forward USB devices

### 1. Install ESP-IDF (for T-Relay only)

```bash
mkdir -p ~/esp && cd ~/esp
git clone -b v5.4 --recursive https://github.com/espressif/esp-idf.git
cd esp-idf && ./install.sh esp32
echo '. ~/esp/esp-idf/export.sh' >> ~/.bashrc
```

(See [ESP-IDF docs](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/) for full setup.)

### 2. WiFi Credentials

Both firmwares look for `wifi_credentials.h` (gitignored). Create one in each project:

```bash
cat > firmware_relay/main/wifi_credentials.h <<EOF
#pragma once
#define CONFIG_WIFI_SSID "YourSSID"
#define CONFIG_WIFI_PASSWORD "YourPassword"
EOF

cat > firmware_screen_pio/include/wifi_credentials.h <<EOF
#pragma once
#define CONFIG_WIFI_SSID "YourSSID"
#define CONFIG_WIFI_PASSWORD "YourPassword"
EOF
```

### 3. ESP-NOW MAC Pairing

Each device needs the other's MAC in `common/espnow_protocol/include/espnow_protocol.h`:

```c
#define RELAY_ESP_MAC  {0x02, 0x00, 0x00, 0x00, 0x00, 0x01}  // T-Relay
#define SCREEN_ESP_MAC {0x02, 0x00, 0x00, 0x00, 0x00, 0x02}  // CYD
```

The values above are placeholders: replace them with your own boards' addresses, in this file and in
`firmware_screen_pio/include/espnow_protocol.h`, or the two boards won't talk to each other.

Get MAC from each device's first boot serial log: look for `wifi:mode : sta (XX:XX:XX:XX:XX:XX)`.

---

## Build & Flash

### T-Relay (ESP-IDF)

Connect the USB-to-TTL adapter to the T-Relay's serial header (TX↔RX, RX↔TX, GND↔GND). Hold GPIO 0 to GND while powering on for download mode.

WSL2: forward the adapter via `usbipd attach --wsl --busid X-X --auto-attach` from PowerShell.

```bash
. ~/esp/esp-idf/export.sh
cd firmware_relay
idf.py set-target esp32
idf.py build
sudo chmod 666 /dev/ttyACM0   # if needed
idf.py -p /dev/ttyACM0 flash monitor
```

### CYD Screen (PIO+Arduino)

Plug CYD via USB-C. WSL2: attach via usbipd.

```bash
cd firmware_screen_pio
pio run                                              # build
pio run -t upload --upload-port /dev/ttyUSB0         # flash
pio device monitor -p /dev/ttyUSB0                   # monitor
```

---

## RainMaker Setup (T-Relay only)

The T-Relay reports state and accepts commands via ESP RainMaker cloud. Setup is one-time.

### Step 1: Install RainMaker CLI

```powershell
pip install esp-rainmaker-cli
```

### Step 2: Login

```powershell
esp-rainmaker-cli login
```

This opens a browser for Google/email login. **Use the same account you'll use on the Android app.**

### Step 3: Claim the device (CLI self-claim)

While the device is running and connected to WiFi, run:

```powershell
esp-rainmaker-cli claim --platform esp32 --mac <DEVICE_MAC> --addr COM<N>
```

(Replace `<DEVICE_MAC>` with the relay's MAC, `COM<N>` with the serial port.)

This generates and writes claiming credentials to the device's `fctry` partition. The CLI saves a `.bin` file with the credentials.

If `esptool.py` fails to write the binary because of WSL/Windows file permissions, use `esptool.py` directly:

```powershell
esptool.py --chip esp32 --port COM<N> write_flash 0x3C0000 <path-to-claim-data>.bin
```

### Step 4: Reboot device

Power-cycle the relay. Watch the serial log:

```
I (xxxx) esp_mqtt_glue: MQTT Connected
I (xxxx) esp_rmaker_param: Reporting params (init): {...}
```

### Step 5: User-Node Mapping

The CLI claim associates the device with the cloud, but not yet with your user account. Map it:

```powershell
esp-rainmaker-cli test --addnode <NODE_ID>
```

(`<NODE_ID>` is the alphanumeric ID printed in serial log, e.g., `AbCdEfGhIjKlMnOpQrStUv`.)

CLI prints something like:
```
Use following command on node simulator or node CLI to confirm user node mapping:
 add-user Google_xxxxxx <secret-uuid>
RequestId for user node mapping request : ...
Checking User Node association status - Requested
Retrying...
```

**Immediately** paste the `add-user ...` line into the device's serial monitor. The device publishes the mapping over MQTT, the CLI sees confirmation, and exits.

### Step 6: Verify

```powershell
esp-rainmaker-cli getnodes
```

Should list your node ID. Open the **ESP RainMaker Android/iOS app**, log in with the same account, and the device "Guinea Feeder" appears with:

- 3 momentary trigger push-buttons (Trigger Relay 1/2/3)
- 3 schedule fields (`HH:MM` or `HH:MM +N`)
- 3 next-trigger countdowns
- A **Schedules** tab for time-picker-based scheduling

### Schedule format

The `Schedule N` text fields accept:

| Input | Meaning |
|---|---|
| `08:00` | Daily at 08:00 (default) |
| `17:00 +1` | First fire **tomorrow** at 17:00, then daily |
| `08:00 +2` | First fire **day after tomorrow** at 08:00, then daily |
| `HH:MM +N` | First fire **N days from today** at HH:MM, then daily |

Each relay's offset is **independent** — useful for an "away" preset, e.g. setting Breakfast `+1`, Dinner `+1`, second Breakfast `+2` after you've already fed today. After the gated fire actually happens, that relay resumes daily firing automatically.

### OTA updates

The relay firmware has RainMaker OTA built in.

1. Bump `firmware_relay/version.txt` (e.g. `0.2.1` → `0.2.2`) — RainMaker rejects an OTA job with the same version as what's running.
2. `idf.py reconfigure && idf.py build`
3. Sign in to the **developer console** at <https://dashboard.rainmaker.espressif.com>:
   - **Firmware Images** → *Upload Firmware* → `firmware_relay/build/guinea_feeder_relay.bin`
   - **OTA Jobs** → *Create OTA Job* → pick the image, target your node ID, enable *Force Push*, start
4. Watch the relay serial — `esp_rmaker_ota` logs the download/verify/reboot. The relay LED reboots through its blink-while-waiting-for-WiFi pattern after the update.

---

## Troubleshooting

### Relay: "Failed to initialise Node Id. Please perform claiming using RainMaker CLI"

Device hasn't been claimed yet. Run Step 3 above.

### Phone app: device not visible

Run `esp-rainmaker-cli getnodes` — if empty, do user-node mapping (Step 5). If listed, ensure phone app uses the same login (Google account, etc.).

### CYD display: orientation or color wrong

The CYD's ILI9341 is the alternative variant requiring `TFT_INVERSION_ON`. Settings in `firmware_screen_pio/platformio.ini`:
- `ILI9341_2_DRIVER`
- `TFT_INVERSION_ON`
- `TFT_eSPI` `setRotation(1)` for landscape

### ESP-NOW peer-to-peer not working

Both devices must be on the **same WiFi channel** (same AP). Verify both connect successfully. Then ensure each device has the other's MAC set in `common/espnow_protocol/include/espnow_protocol.h`.

### ESP-NOW: first send works, subsequent sends silently fail

Arduino WiFi defaults to power-save mode, which drops ESP-NOW packets when the radio sleeps. Disable it in the screen firmware right after `WiFi.mode(WIFI_STA)`:

```cpp
WiFi.setSleep(false);  /* required for reliable ESP-NOW */
```

### CYD display: nothing rendering / colors wrong / text mirrored

After lots of iteration, the only config that works on this CYD variant is the PIO+Arduino+TFT_eSPI combo in `firmware_screen_pio/`. We tried ESP-IDF's `esp_lcd` with every combination of `swap_xy`/`mirror_x`/`mirror_y`/`invert_color` and got partial results at best (split screen, mirrored text, color inversion). The ILI9341_2 driver in TFT_eSPI plus `setRotation(1)` plus `TFT_INVERSION_ON` build flag was the fix.

### `esp-rainmaker-cli login` opens browser but never returns

WSL2's localhost callback to `localhost:51081` is unreliable from a Windows-launched browser. **Run the CLI from Windows PowerShell instead**, then use the Windows side for `claim`, `test --addnode`, and `getnodes`. Only run the CLI in WSL if you have a CLI-compatible browser inside WSL.

### Cryptography library version error during ESP-IDF build

```bash
/home/$USER/.espressif/python_env/idf5.4_py3.14_env/bin/pip install "cryptography>=2.1.4,<45"
```

### Line-ending errors (`/usr/bin/env: 'bash\r': Permission denied`)

WSL git checkout with CRLF. Fix:
```bash
cd ~/esp/esp-idf
find . -name "*.sh" -exec sed -i 's/\r$//' {} +
git config --global core.autocrlf input
```

---

## Operation

- **Relay schedule defaults**: 17:00, 08:00, 17:00 (Dinner 1, Breakfast, Dinner 2)
- Schedules stored in NVS — survive reboots, configurable via:
  - Touch screen FEED NOW buttons (manual trigger)
  - RainMaker app trigger buttons (manual)
  - RainMaker schedule strings (`HH:MM` or `HH:MM +N`) or Schedules tab (visual time picker)
- **Per-relay day offset** (`+N`): first fire N days from today at HH:MM, then resumes daily — see [Schedule format](#schedule-format)
- **Trigger pulse**: 500 ms on the relay GPIO
- **Status LED** (GPIO 25, active LOW): blinks at 2 Hz while waiting for WiFi, solid-on when connected
- **Power**: use the USB connector with a wall charger. The DC+/DC- input requires ~7-12V (regulator dropout), and USB power banks tend to auto-shutoff or brownout the ESP32 during WiFi transmit spikes

## Sources / Reference

- [ESP RainMaker docs](https://docs.rainmaker.espressif.com/)
- [esp-rainmaker-cli](https://github.com/espressif/esp-rainmaker-cli)
- [LilyGo T-Relay](https://github.com/Xinyuan-LilyGO/LilyGo-T-Relay)
- [CYD reference (TFT_eSPI Arduino)](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display)
- [limpens/esp32-2432S028R](https://github.com/limpens/esp32-2432S028R) — the LVGL9 reference for CYD that helped us land the right config

## Lessons learned

A non-exhaustive list of things that wasted hours and what fixed them — in case you (or future-me) hit the same wall:

| Symptom | Root cause | Fix |
|---|---|---|
| Display: colors look wrong, text mirrored, address window split | Wrong config combination on ILI9341_2 variant | Use PIO+Arduino+TFT_eSPI with `ILI9341_2_DRIVER`, `TFT_INVERSION_ON`, hardware `setRotation(1)`, custom LVGL flush |
| Phone app doesn't show device but dashboard does | Claim ≠ user-node mapping | Run `esp-rainmaker-cli test --addnode <ID>`, then type `add-user ...` in serial |
| ESP-NOW first packet works, others lost | Arduino WiFi power-save drops packets | `WiFi.setSleep(false)` after `WiFi.mode(WIFI_STA)` |
| First scheduled trigger fires twice or never | NVS still had old schedule values from earlier defaults | `idf.py erase-flash` (will require re-claiming RainMaker) |
| ESP-IDF cmake fails with "cryptography ~2.1.4 not satisfied" | Auto-installed cryptography too new | `pip install "cryptography>=2.1.4,<45"` into the IDF venv |
| Cloned IDF won't run any script: `bash\r: No such file` | Git CRLF on Windows/WSL | `sed -i 's/\r$//'` on `*.sh` and `*.py`; `git config --global core.autocrlf input` |
| `pio run -t upload` fails "Unable to verify flash chip connection" | Upload baud too high or port held by monitor | Set `upload_speed = 460800` (or 115200) in `platformio.ini`; close any open monitors |
| Relay reboots in a loop on a USB power bank | Bank's auto-shutoff or sag during WiFi transmit | Use a wall USB charger instead of a power bank |
| Status LED flashes once at boot then dies | LED is wired active LOW; we drove it HIGH initially | `gpio_set_level(STATUS_LED_GPIO, 0)` to turn ON |
| RainMaker rejects OTA: "same version as currently running" | No `version.txt` — ESP-IDF baked in `git describe`, identical between builds | Add/bump `firmware_relay/version.txt`, `idf.py reconfigure && idf.py build` |
| OTA succeeds but device doesn't update | Force Push not enabled on the OTA Job | Re-create the OTA Job with *Force Push: Yes*, or wait for the device's next OTA poll |

## Security note

The ESP-NOW link between the two boards is not encrypted or authenticated, so someone within radio range who knows the
protocol could trigger a door. That is fine for salad; enable ESP-NOW encryption before reusing this for anything that matters.

## License

[MIT](LICENSE). The libraries it depends on (ESP-IDF, ESP RainMaker, LVGL, TFT_eSPI and others) keep their own licenses.
