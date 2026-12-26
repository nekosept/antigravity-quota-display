#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <Wire.h>
#include <lvgl.h>

#include "display_cfg.h"
#include "ui.h"

namespace {

static constexpr uint32_t STALE_THRESHOLD_MS    = 180000; // 3 minutes
static constexpr uint32_t AUTO_SLEEP_TIMEOUT_MS = 45000;  // 45s no PC heartbeat -> screen off
static constexpr uint32_t TOUCH_PEEK_MS         = 15000;  // 15s peek on touch while sleeping
static constexpr uint8_t  BRIGHTNESS_STEPS[]    = {100, 75, 45, 20};
static constexpr size_t   BRIGHTNESS_COUNT      = sizeof(BRIGHTNESS_STEPS) / sizeof(BRIGHTNESS_STEPS[0]);

Arduino_DataBus *s_bus = nullptr;
Arduino_ESP32RGBPanel *s_rgbpanel = nullptr;
Arduino_RGB_Display *s_gfx = nullptr;

lv_disp_draw_buf_t s_draw_buf;
lv_disp_drv_t s_disp_drv;
lv_disp_t *s_disp = nullptr;

Preferences s_prefs;
uint8_t s_rot_idx = 0; // 0..3 -> 0, 90, 180, 270
uint8_t s_bri_idx = 1; // default 75%

// Screen power state
bool s_screen_asleep = false;
bool s_swallow_touch_until_release = false;
uint32_t s_last_serial_rx_ms = 0;
uint32_t s_peek_until_ms = 0;

// GT911 Touch (I2C SDA=19, SCL=45)
uint8_t s_gt_addr = 0;
bool s_touch_down = false;
int16_t s_touch_x = 0;
int16_t s_touch_y = 0;

// Serial line buffer (NDJSON)
static constexpr size_t LINE_BUF_SZ = 4096;
char s_line_buf[LINE_BUF_SZ];
size_t s_line_len = 0;

QuotaState s_state = {};

void set_backlight_pct(uint8_t pct) {
    if (pct > 100) pct = 100;
    ledcWrite(PIN_BL, (uint32_t)pct * 255u / 100u);
    ui_set_brightness_label(pct);
}

void enter_screen_sleep(const char *reason) {
    if (!s_screen_asleep) {
        s_screen_asleep = true;
        s_peek_until_ms = 0;
        ledcWrite(PIN_BL, 0);
        Serial.printf("{\"event\":\"sleep\",\"reason\":\"%s\"}\n", reason);
    }
}

void wake_screen(const char *reason, bool from_pc) {
    if (from_pc) {
        s_peek_until_ms = 0;
    }
    if (s_screen_asleep) {
        s_screen_asleep = false;
        set_backlight_pct(BRIGHTNESS_STEPS[s_bri_idx]);
        Serial.printf("{\"event\":\"wake\",\"reason\":\"%s\"}\n", reason);
    }
}

bool gt_read(uint16_t reg, uint8_t *buf, size_t len) {
    Wire.beginTransmission(s_gt_addr);
    Wire.write((uint8_t)(reg >> 8));
    Wire.write((uint8_t)(reg & 0xFF));
    if (Wire.endTransmission(true) != 0) return false;
    if (Wire.requestFrom((uint16_t)s_gt_addr, (size_t)len, true) != len) return false;
    for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
    return true;
}

bool gt_write8(uint16_t reg, uint8_t val) {
    Wire.beginTransmission(s_gt_addr);
    Wire.write((uint8_t)(reg >> 8));
    Wire.write((uint8_t)(reg & 0xFF));
    Wire.write(val);
    return Wire.endTransmission(true) == 0;
}

void gt_init() {
    Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
    Wire.setClock(400000);
    const uint8_t addrs[] = {0x5D, 0x14};
    for (uint8_t a : addrs) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission(true) == 0) {
            s_gt_addr = a;
            break;
        }
    }
    if (s_gt_addr) {
        Serial.printf("{\"event\":\"touch_ok\",\"addr\":\"0x%02X\"}\n", s_gt_addr);
    } else {
        Serial.println("{\"event\":\"touch_missing\"}");
    }
}

void gt_poll() {
    if (!s_gt_addr) return;
    uint8_t status = 0;
    if (!gt_read(0x814E, &status, 1)) return;
    if (!(status & 0x80)) return;
    uint8_t pts = status & 0x0F;
    if (pts > 0 && pts <= 5) {
        uint8_t p[4];
        if (gt_read(0x8150, p, 4)) {
            s_touch_x = (int16_t)(p[0] | (p[1] << 8));
            s_touch_y = (int16_t)(p[2] | (p[3] << 8));
            s_touch_down = true;
        }
    } else {
        s_touch_down = false;
    }
    gt_write8(0x814E, 0);
}

void lv_flush_cb(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    uint32_t w = (uint32_t)(area->x2 - area->x1 + 1);
    uint32_t h = (uint32_t)(area->y2 - area->y1 + 1);
    s_gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
    lv_disp_flush_ready(disp);
}

void lv_touch_read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data) {
    (void)drv;
    gt_poll();
    if (s_touch_down) {
        if (s_screen_asleep) {
            // Wake screen temporarily on tap without clicking UI buttons
            s_swallow_touch_until_release = true;
            s_peek_until_ms = millis() + TOUCH_PEEK_MS;
            wake_screen("touch_peek", false);
            data->state = LV_INDEV_STATE_REL;
            return;
        }
        if (s_swallow_touch_until_release) {
            data->state = LV_INDEV_STATE_REL;
            return;
        }
        if (s_peek_until_ms != 0) {
            s_peek_until_ms = millis() + TOUCH_PEEK_MS;
        }
        data->state = LV_INDEV_STATE_PR;
        data->point.x = constrain(s_touch_x, 0, SCR_W - 1);
        data->point.y = constrain(s_touch_y, 0, SCR_H - 1);
    } else {
        s_swallow_touch_until_release = false;
        data->state = LV_INDEV_STATE_REL;
    }
}

void apply_rotation(uint8_t idx, bool persist) {
    s_rot_idx = idx % 4;
    if (s_disp) {
        lv_disp_set_rotation(s_disp, (lv_disp_rot_t)s_rot_idx);
    }
    if (persist) {
        s_prefs.putUChar("rot", s_rot_idx);
    }
    Serial.printf("{\"event\":\"rot\",\"deg\":%u}\n", (unsigned)(s_rot_idx * 90));
}

void handle_rotate_btn() {
    apply_rotation((s_rot_idx + 1) % 4, true);
}

void handle_brightness_btn() {
    s_bri_idx = (s_bri_idx + 1) % BRIGHTNESS_COUNT;
    set_backlight_pct(BRIGHTNESS_STEPS[s_bri_idx]);
    s_prefs.putUChar("bri", s_bri_idx);
    Serial.printf("{\"event\":\"bri\",\"pct\":%u}\n", (unsigned)BRIGHTNESS_STEPS[s_bri_idx]);
}

void handle_serial_json(const char *line) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, line);
    if (err) {
        Serial.printf("{\"event\":\"json_err\",\"err\":\"%s\"}\n", err.c_str());
        return;
    }

    const char *type = doc["type"] | "quota";
    if (!doc["clock_sec"].isNull()) {
        int32_t cs = doc["clock_sec"].as<int32_t>();
        s_state.clock_sec = ((cs % 86400) + 86400) % 86400;
        s_state.has_clock = true;
    }
    if (!doc["date"].isNull()) {
        strlcpy(s_state.date_str, doc["date"] | "", sizeof(s_state.date_str));
    }

    if (strcmp(type, "sleep") == 0) {
        ui_update_clock(s_state);
        // Mark rx timestamp expired so touch-peek goes back to sleep after 15s
        s_last_serial_rx_ms = millis() - AUTO_SLEEP_TIMEOUT_MS;
        enter_screen_sleep("pc_cmd");
        Serial.println("{\"event\":\"ack_sleep\"}");
        return;
    }

    // Any non-sleep frame from PC wakes the display and resets watchdog
    s_last_serial_rx_ms = millis();
    wake_screen("pc_rx", true);

    if (strcmp(type, "wake") == 0) {
        if (s_state.has_data) {
            s_state.last_rx_ms = millis();
        }
        ui_update_clock(s_state);
        Serial.println("{\"event\":\"ack_wake\"}");
        return;
    }

    if (strcmp(type, "ping") == 0) {
        if (s_state.has_data) {
            s_state.last_rx_ms = millis();
        }
        ui_update_clock(s_state);
        Serial.println("{\"event\":\"pong\"}");
        return;
    }

    if (strcmp(type, "config") == 0) {
        if (!doc["rot"].isNull()) {
            apply_rotation((uint8_t)(doc["rot"].as<int>() % 4), true);
        }
        if (!doc["bri"].isNull()) {
            int pct = constrain(doc["bri"].as<int>(), 10, 100);
            set_backlight_pct((uint8_t)pct);
        }
        return;
    }

    if (strcmp(type, "error") == 0) {
        s_state.has_error = true;
        strlcpy(s_state.error_msg, doc["msg"] | "Unknown PC error", sizeof(s_state.error_msg));
        s_state.last_rx_ms = millis();
        ui_apply_quota(s_state);
        Serial.println("{\"event\":\"ack_error\"}");
        return;
    }

    // type == "quota"
    s_state.has_data = true;
    s_state.has_error = false;
    s_state.error_msg[0] = '\0';
    s_state.last_rx_ms = millis();
    strlcpy(s_state.plan, doc["plan"] | "", sizeof(s_state.plan));
    strlcpy(s_state.credits, doc["credits"] | "", sizeof(s_state.credits));

    JsonArray items = doc["items"].as<JsonArray>();
    size_t count = 0;
    if (!items.isNull()) {
        for (JsonObject obj : items) {
            if (count >= MAX_QUOTA_ITEMS) break;
            QuotaItem &dst = s_state.items[count++];
            strlcpy(dst.name, obj["name"] | "Model", sizeof(dst.name));
            strlcpy(dst.window, obj["window"] | "", sizeof(dst.window));
            strlcpy(dst.reset_label, obj["reset_label"] | "", sizeof(dst.reset_label));
            dst.pct = obj["pct"].isNull() ? -1 : constrain(obj["pct"].as<int>(), 0, 100);
            dst.reset_sec = obj["reset_sec"].isNull() ? -1 : obj["reset_sec"].as<int32_t>();
        }
    }
    s_state.item_count = count;
    ui_apply_quota(s_state);
    Serial.printf("{\"event\":\"ack\",\"items\":%u}\n", (unsigned)count);
}

void serial_tick() {
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\n' || c == '\r') {
            if (s_line_len > 0) {
                s_line_buf[s_line_len] = '\0';
                if (s_line_buf[0] == '{') {
                    handle_serial_json(s_line_buf);
                }
                s_line_len = 0;
            }
        } else if (s_line_len < LINE_BUF_SZ - 1) {
            s_line_buf[s_line_len++] = c;
        } else {
            s_line_len = 0;
        }
    }
}

void check_auto_sleep(uint32_t now) {
    if (s_screen_asleep) return;

    if (s_peek_until_ms != 0) {
        if ((int32_t)(now - s_peek_until_ms) >= 0 &&
            (now - s_last_serial_rx_ms >= AUTO_SLEEP_TIMEOUT_MS)) {
            enter_screen_sleep("peek_done");
        }
        return;
    }

    if (now - s_last_serial_rx_ms >= AUTO_SLEEP_TIMEOUT_MS) {
        enter_screen_sleep("timeout");
    }
}

} // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println("{\"event\":\"boot\",\"board\":\"guition_4848s040\",\"fw\":\"1.0.0\"}");

    // Keep backlight off during panel init
    ledcAttach(PIN_BL, 1000, 8);
    ledcWrite(PIN_BL, 0);

    s_prefs.begin("agyquota", false);
    s_rot_idx = s_prefs.getUChar("rot", 0) % 4;
    s_bri_idx = s_prefs.getUChar("bri", 1) % BRIGHTNESS_COUNT;

    s_bus = create_panel_bus();
    s_rgbpanel = create_rgb_panel();
    s_gfx = create_display(s_rgbpanel, s_bus);

    if (!s_gfx->begin()) {
        Serial.println("{\"event\":\"display_err\"}");
    } else {
        s_gfx->fillScreen(RGB565_BLACK);
        Serial.println("{\"event\":\"display_ok\"}");
    }

    gt_init();

    lv_init();
    const uint32_t buf_pixels = (uint32_t)SCR_W * 48;
    lv_color_t *buf1 = (lv_color_t *)ps_malloc(buf_pixels * sizeof(lv_color_t));
    lv_color_t *buf2 = (lv_color_t *)ps_malloc(buf_pixels * sizeof(lv_color_t));
    lv_disp_draw_buf_init(&s_draw_buf, buf1, buf2, buf_pixels);

    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.hor_res = SCR_W;
    s_disp_drv.ver_res = SCR_H;
    s_disp_drv.flush_cb = lv_flush_cb;
    s_disp_drv.draw_buf = &s_draw_buf;
    s_disp_drv.sw_rotate = 1;
    s_disp_drv.rotated = (lv_disp_rot_t)s_rot_idx;
    s_disp = lv_disp_drv_register(&s_disp_drv);

    static lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = lv_touch_read_cb;
    lv_indev_drv_register(&indev_drv);

    ui_init(handle_rotate_btn, handle_brightness_btn);
    set_backlight_pct(BRIGHTNESS_STEPS[s_bri_idx]);
    s_last_serial_rx_ms = millis();

    Serial.println("{\"event\":\"ready\"}");
}

void loop() {
    static uint32_t last_1s_ms = 0;

    serial_tick();
    lv_timer_handler();

    uint32_t now = millis();
    if (now - last_1s_ms >= 1000) {
        last_1s_ms = now;
        ui_tick_1s(s_state, STALE_THRESHOLD_MS);
        check_auto_sleep(now);
    }

    delay(5);
}
