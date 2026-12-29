#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_sntp.h>
#include <time.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <lvgl.h>

extern "C" {
#include "espnow_protocol.h"
}

/* ---- WiFi credentials (gitignored file in project root) ---- */
#if __has_include("wifi_credentials.h")
#include "wifi_credentials.h"
#endif
#ifndef CONFIG_WIFI_SSID
#define CONFIG_WIFI_SSID "YOUR_SSID"
#endif
#ifndef CONFIG_WIFI_PASSWORD
#define CONFIG_WIFI_PASSWORD "YOUR_PASSWORD"
#endif

/* ---- CYD touch pins (separate SPI bus) ---- */
#define XPT2046_IRQ  36
#define XPT2046_MOSI 32
#define XPT2046_MISO 39
#define XPT2046_CLK  25
#define XPT2046_CS   33

#define SCREEN_W 320
#define SCREEN_H 240

SPIClass touchSpi = SPIClass(VSPI);
XPT2046_Touchscreen touchscreen(XPT2046_CS, XPT2046_IRQ);
/* Wider initial bounds for the CYD touch panel */
uint16_t tsMinX = 300, tsMaxX = 3900, tsMinY = 300, tsMaxY = 3900;

/* Our own TFT_eSPI instance for hardware rotation */
TFT_eSPI tft = TFT_eSPI();

/* Custom LVGL flush callback using our tft instance */
static void disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  tft.startWrite();
  tft.setAddrWindow(area->x1, area->y1, w, h);
  tft.pushColors((uint16_t *)px_map, w * h, true);
  tft.endWrite();
  lv_display_flush_ready(disp);
}

/* ---- LVGL ---- */
static uint8_t draw_buf[SCREEN_W * 30 * 2];
static uint32_t lastTick = 0;

/* ---- Feeder UI handles ---- */
static lv_obj_t *lbl_clock;
static lv_obj_t *lbl_date;
static lv_obj_t *lbl_schedule[NUM_RELAYS];
static lv_obj_t *lbl_countdown[NUM_RELAYS];
static lv_obj_t *btn_feed[NUM_RELAYS];
static lv_obj_t *lbl_status;

static const char *feeder_names[NUM_RELAYS] = { "Dinner 1", "Breakfast", "Dinner 2" };

/* ---- ESP-NOW state ---- */
static uint8_t relay_mac[] = RELAY_ESP_MAC;
static msg_state_update_t latest_state = {
  .schedule_hour   = {7, 12, 18},
  .schedule_minute = {0, 0, 0},
  .last_triggered  = {0, 0, 0},
  .wifi_connected  = 0,
  .rainmaker_connected = 0,
};
static volatile bool state_dirty = false;

/* ---- Touch read callback ---- */
static void touchpad_read(lv_indev_t *indev, lv_indev_data_t *data) {
  if (touchscreen.touched()) {
    TS_Point p = touchscreen.getPoint();
    /* Auto-expand calibration bounds */
    if (p.x < tsMinX) tsMinX = p.x;
    if (p.x > tsMaxX) tsMaxX = p.x;
    if (p.y < tsMinY) tsMinY = p.y;
    if (p.y > tsMaxY) tsMaxY = p.y;
    int16_t x = map(p.x, tsMinX, tsMaxX, 0, SCREEN_W - 1);
    int16_t y = map(p.y, tsMinY, tsMaxY, 0, SCREEN_H - 1);
    /* Constrain to screen bounds */
    if (x < 0) x = 0; if (x >= SCREEN_W) x = SCREEN_W - 1;
    if (y < 0) y = 0; if (y >= SCREEN_H) y = SCREEN_H - 1;
    data->point.x = x;
    data->point.y = y;
    data->state = LV_INDEV_STATE_PRESSED;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

/* ---- ESP-NOW callbacks ---- */
static void on_data_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len < 1) return;
  const espnow_message_t *msg = (const espnow_message_t *)data;
  switch (msg->msg_type) {
    case MSG_STATE_UPDATE:
      memcpy((void *)&latest_state, &msg->payload.state, sizeof(latest_state));
      state_dirty = true;
      break;
    case MSG_ACK:
      Serial.printf("ACK for type 0x%02x\n", msg->payload.ack_for_type);
      break;
  }
}

static void send_trigger(uint8_t relay_index) {
  espnow_message_t msg;
  espnow_build_trigger(&msg, relay_index);
  esp_err_t err = esp_now_send(relay_mac, (uint8_t *)&msg, sizeof(msg));
  Serial.printf("Send trigger %d: %s\n", relay_index, esp_err_to_name(err));
}

/* ---- Button callback ---- */
static void feed_btn_cb(lv_event_t *e) {
  uint8_t idx = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  Serial.printf("Feed button %d pressed\n", idx);
  send_trigger(idx);
}


/* ---- Clock + countdown timer ---- */
static void clock_tick(lv_timer_t *t) {
  time_t now;
  struct tm ti;
  time(&now);
  localtime_r(&now, &ti);

  char buf[32];
  snprintf(buf, sizeof(buf), "%02d:%02d:%02d", ti.tm_hour, ti.tm_min, ti.tm_sec);
  lv_label_set_text(lbl_clock, buf);

  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday);
  lv_label_set_text(lbl_date, buf);

  int now_secs = ti.tm_hour * 3600 + ti.tm_min * 60 + ti.tm_sec;

  for (int i = 0; i < NUM_RELAYS; i++) {
    int64_t ffa = latest_state.first_fire_after[i];
    if (ffa > 0) {
      snprintf(buf, sizeof(buf), "%02d:%02d +",
               latest_state.schedule_hour[i], latest_state.schedule_minute[i]);
    } else {
      snprintf(buf, sizeof(buf), "%02d:%02d",
               latest_state.schedule_hour[i], latest_state.schedule_minute[i]);
    }
    lv_label_set_text(lbl_schedule[i], buf);

    int sched_secs = latest_state.schedule_hour[i] * 3600 + latest_state.schedule_minute[i] * 60;
    int64_t diff = sched_secs - now_secs;
    if (diff <= 0) diff += 24 * 3600;
    if (ffa > 0) {
      int64_t gated = ffa - (int64_t)now;
      if (gated > diff) diff = gated;
    }
    int64_t days  = diff / (24 * 3600);
    int64_t hours = (diff % (24 * 3600)) / 3600;
    int64_t mins  = (diff % 3600) / 60;
    if (days > 0) {
      snprintf(buf, sizeof(buf), "in %lldd %lldh %02lldm",
               (long long)days, (long long)hours, (long long)mins);
    } else {
      snprintf(buf, sizeof(buf), "in %lldh %02lldm",
               (long long)hours, (long long)mins);
    }
    lv_label_set_text(lbl_countdown[i], buf);
  }

  lv_label_set_text(lbl_status, latest_state.wifi_connected ? "Status: Connected" : "Status: Waiting...");
}

/* ---- Build the UI ---- */
static void build_ui() {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x1a1a2e), 0);

  /* Header */
  lv_obj_t *header = lv_obj_create(scr);
  lv_obj_set_size(header, SCREEN_W, 30);
  lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_bg_color(header, lv_color_hex(0x16213e), 0);
  lv_obj_set_style_border_width(header, 0, 0);
  lv_obj_set_style_radius(header, 0, 0);
  lv_obj_set_style_pad_all(header, 4, 0);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *title = lv_label_create(header);
  lv_label_set_text(title, "Guinea Feeder");
  lv_obj_set_style_text_color(title, lv_color_hex(0xe94560), 0);
  lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);

  lbl_date = lv_label_create(header);
  lv_label_set_text(lbl_date, "----/--/--");
  lv_obj_set_style_text_color(lbl_date, lv_color_hex(0xaaaaaa), 0);
  lv_obj_align(lbl_date, LV_ALIGN_CENTER, 0, 0);

  lbl_clock = lv_label_create(header);
  lv_label_set_text(lbl_clock, "--:--:--");
  lv_obj_set_style_text_color(lbl_clock, lv_color_hex(0xffffff), 0);
  lv_obj_align(lbl_clock, LV_ALIGN_RIGHT_MID, 0, 0);

  /* 3 columns */
  static const uint32_t col_colors[NUM_RELAYS] = {0xf5a623, 0x4ecdc4, 0xe94560};
  int col_w = SCREEN_W / NUM_RELAYS;
  int col_h = 180;

  for (int i = 0; i < NUM_RELAYS; i++) {
    int cx = i * col_w + 2;

    /* Background card (non-clickable, no children to avoid intercepting) */
    lv_obj_t *col = lv_obj_create(scr);
    lv_obj_set_size(col, col_w - 4, col_h);
    lv_obj_set_pos(col, cx, 32);
    lv_obj_set_style_bg_color(col, lv_color_hex(0x0f3460), 0);
    lv_obj_set_style_border_color(col, lv_color_hex(col_colors[i]), 0);
    lv_obj_set_style_border_width(col, 2, 0);
    lv_obj_set_style_radius(col, 6, 0);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_CLICKABLE);

    /* Labels positioned directly on screen, on top of card */
    lv_obj_t *name = lv_label_create(scr);
    lv_label_set_text(name, feeder_names[i]);
    lv_obj_set_style_text_color(name, lv_color_hex(col_colors[i]), 0);
    lv_obj_set_pos(name, cx + 12, 42);

    lbl_schedule[i] = lv_label_create(scr);
    lv_label_set_text(lbl_schedule[i], "--:--");
    lv_obj_set_style_text_color(lbl_schedule[i], lv_color_hex(0xffffff), 0);
    lv_obj_set_style_text_font(lbl_schedule[i], &lv_font_montserrat_18, 0);
    lv_obj_set_pos(lbl_schedule[i], cx + 24, 70);

    lbl_countdown[i] = lv_label_create(scr);
    lv_label_set_text(lbl_countdown[i], "in --h --m");
    lv_obj_set_style_text_color(lbl_countdown[i], lv_color_hex(0xaaaaaa), 0);
    lv_obj_set_pos(lbl_countdown[i], cx + 14, 110);

    /* Button on screen at fixed position */
    btn_feed[i] = lv_button_create(scr);
    lv_obj_set_size(btn_feed[i], col_w - 24, 36);
    lv_obj_set_pos(btn_feed[i], cx + 12, 165);
    lv_obj_set_style_bg_color(btn_feed[i], lv_color_hex(col_colors[i]), 0);
    lv_obj_set_style_radius(btn_feed[i], 6, 0);
    lv_obj_add_flag(btn_feed[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn_feed[i], feed_btn_cb, LV_EVENT_PRESSED, (void *)(uintptr_t)i);

    lv_obj_t *btn_lbl = lv_label_create(btn_feed[i]);
    lv_label_set_text(btn_lbl, "FEED NOW");
    lv_obj_set_style_text_color(btn_lbl, lv_color_hex(0xffffff), 0);
    lv_obj_center(btn_lbl);
  }


  /* Footer */
  lv_obj_t *footer = lv_obj_create(scr);
  lv_obj_set_size(footer, SCREEN_W, 24);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_color(footer, lv_color_hex(0x4ecdc4), 0);
  lv_obj_set_style_border_width(footer, 0, 0);
  lv_obj_set_style_radius(footer, 0, 0);
  lv_obj_set_style_pad_all(footer, 2, 0);
  lv_obj_clear_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  lbl_status = lv_label_create(footer);
  lv_label_set_text(lbl_status, "Status: Waiting...");
  lv_obj_set_style_text_color(lbl_status, lv_color_hex(0x000000), 0);
  lv_obj_center(lbl_status);

  lv_timer_create(clock_tick, 1000, NULL);
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("=== Guinea Feeder Screen (Arduino+TFT_eSPI) ===");

  /* WiFi */
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  /* Disable power save — required for reliable ESP-NOW */
  WiFi.begin(CONFIG_WIFI_SSID, CONFIG_WIFI_PASSWORD);
  Serial.print("WiFi connecting");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.printf("\nIP: %s\n", WiFi.localIP().toString().c_str());

  /* NTP */
  configTzTime("EST5EDT,M3.2.0,M11.1.0", "pool.ntp.org", "time.google.com");

  /* Touch on VSPI */
  touchSpi.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
  touchscreen.begin(touchSpi);
  touchscreen.setRotation(1);  /* Landscape */

  /* TFT_eSPI hardware setup */
  tft.init();
  tft.setRotation(1);  /* Landscape, hardware rotation */
  tft.fillScreen(TFT_BLACK);

  /* LVGL with manual display setup (no software rotation) */
  lv_init();
  lv_display_t *disp = lv_display_create(SCREEN_W, SCREEN_H);
  lv_display_set_flush_cb(disp, disp_flush);
  lv_display_set_buffers(disp, draw_buf, NULL, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchpad_read);

  build_ui();

  /* ESP-NOW (must be after WiFi) */
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
  } else {
    esp_now_register_recv_cb(on_data_recv);
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, relay_mac, 6);
    peer.channel = 0;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    esp_now_add_peer(&peer);
    Serial.println("ESP-NOW initialized, relay peer added");
  }

  Serial.println("Init complete");
  lastTick = millis();
}

void loop() {
  uint32_t now = millis();
  lv_tick_inc(now - lastTick);
  lastTick = now;
  lv_timer_handler();
  delay(5);
}
