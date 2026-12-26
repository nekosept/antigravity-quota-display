#pragma once

#include <Arduino.h>
#include <lvgl.h>

static constexpr size_t MAX_QUOTA_ITEMS = 6;

struct QuotaItem {
    char name[32];
    char window[16];
    char reset_label[24];
    int  pct;          // 0..100, or -1 if unknown
    int32_t reset_sec; // >=0 seconds remaining, or -1 if unknown
};

struct QuotaState {
    bool has_data;
    bool has_error;
    bool has_clock;
    int32_t clock_sec; // 0..86399 seconds since local midnight
    char date_str[24]; // e.g. "2026-12-23\nWED"
    char plan[32];
    char credits[24];
    char error_msg[96];
    uint32_t last_rx_ms;
    size_t item_count;
    QuotaItem items[MAX_QUOTA_ITEMS];
};

typedef void (*UiActionCallback)();

void ui_init(UiActionCallback on_rotate, UiActionCallback on_brightness);
void ui_set_brightness_label(uint8_t pct);
void ui_update_clock(const QuotaState &state);
void ui_apply_quota(const QuotaState &state);
void ui_tick_1s(QuotaState &state, uint32_t stale_threshold_ms);
