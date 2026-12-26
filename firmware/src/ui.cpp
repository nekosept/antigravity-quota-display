#include "ui.h"
#include "agy_logo.h"
#include <stdio.h>
#include <string.h>

namespace {

// Palette
static const lv_color_t COL_BG      = lv_color_hex(0x0B0F17);
static const lv_color_t COL_CARD    = lv_color_hex(0x141B29);
static const lv_color_t COL_CLOCK   = lv_color_hex(0x172033);
static const lv_color_t COL_BORDER  = lv_color_hex(0x243047);
static const lv_color_t COL_TEXT    = lv_color_hex(0xF1F5F9);
static const lv_color_t COL_MUTED   = lv_color_hex(0x94A3B8);
static const lv_color_t COL_TRACK   = lv_color_hex(0x1E293B);
static const lv_color_t COL_GREEN   = lv_color_hex(0x34D399);
static const lv_color_t COL_AMBER   = lv_color_hex(0xFBBF24);
static const lv_color_t COL_RED     = lv_color_hex(0xF87171);
static const lv_color_t COL_BLUE    = lv_color_hex(0x60A5FA);

UiActionCallback s_on_rotate = nullptr;
UiActionCallback s_on_brightness = nullptr;

lv_obj_t *s_status_dot = nullptr;
lv_obj_t *s_plan_lbl = nullptr;
lv_obj_t *s_bri_lbl = nullptr;
lv_obj_t *s_body = nullptr;
lv_obj_t *s_clock_card = nullptr;
lv_obj_t *s_clock_time_lbl = nullptr;
lv_obj_t *s_clock_date_lbl = nullptr;
lv_obj_t *s_standby_card = nullptr;
lv_obj_t *s_standby_title = nullptr;
lv_obj_t *s_standby_sub = nullptr;
lv_obj_t *s_footer_left = nullptr;
lv_obj_t *s_footer_right = nullptr;

struct CardWidgets {
    lv_obj_t *card;
    lv_obj_t *name_lbl;
    lv_obj_t *win_lbl;
    lv_obj_t *pct_lbl;
    lv_obj_t *bar;
    lv_obj_t *reset_lbl;
};

CardWidgets s_cards[MAX_QUOTA_ITEMS];

lv_color_t color_for_pct(int pct) {
    if (pct < 0) return COL_BLUE;
    if (pct >= 50) return COL_GREEN;
    if (pct >= 20) return COL_AMBER;
    return COL_RED;
}

void format_countdown(int32_t sec, const char *fallback, char *out, size_t out_sz) {
    if (sec < 0) {
        if (fallback && fallback[0]) {
            snprintf(out, out_sz, "Reset: %s", fallback);
        } else {
            snprintf(out, out_sz, "Reset: --");
        }
        return;
    }
    if (sec == 0) {
        snprintf(out, out_sz, "Resetting soon");
        return;
    }
    int32_t d = sec / 86400;
    int32_t h = (sec % 86400) / 3600;
    int32_t m = (sec % 3600) / 60;
    int32_t s = sec % 60;
    if (d > 0) {
        snprintf(out, out_sz, "Resets in %ldd %ldh", (long)d, (long)h);
    } else if (h > 0) {
        snprintf(out, out_sz, "Resets in %ldh %02ldm", (long)h, (long)m);
    } else {
        snprintf(out, out_sz, "Resets in %ldm %02lds", (long)m, (long)s);
    }
}

void on_rot_clicked(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_on_rotate) {
        s_on_rotate();
    }
}

void on_bri_clicked(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_on_brightness) {
        s_on_brightness();
    }
}

lv_obj_t *make_header_btn(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, lv_obj_t **out_lbl) {
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 58, 34);
    lv_obj_set_style_bg_color(btn, COL_CARD, 0);
    lv_obj_set_style_bg_color(btn, COL_BORDER, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(btn, COL_BORDER, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_radius(btn, 8, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_color(lbl, COL_TEXT, 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(lbl);
    if (out_lbl) *out_lbl = lbl;
    return btn;
}

void build_clock_card() {
    s_clock_card = lv_obj_create(s_body);
    lv_obj_set_size(s_clock_card, LV_PCT(100), 104);
    lv_obj_set_style_bg_color(s_clock_card, COL_CLOCK, 0);
    lv_obj_set_style_border_color(s_clock_card, COL_BORDER, 0);
    lv_obj_set_style_border_width(s_clock_card, 1, 0);
    lv_obj_set_style_radius(s_clock_card, 16, 0);
    lv_obj_set_style_pad_hor(s_clock_card, 18, 0);
    lv_obj_set_style_pad_ver(s_clock_card, 8, 0);
    lv_obj_clear_flag(s_clock_card, LV_OBJ_FLAG_SCROLLABLE);

    s_clock_time_lbl = lv_label_create(s_clock_card);
    lv_label_set_text(s_clock_time_lbl, "--:--:--");
    lv_obj_set_style_text_color(s_clock_time_lbl, COL_TEXT, 0);
    lv_obj_set_style_text_font(s_clock_time_lbl, &lv_font_montserrat_48, 0);
    lv_obj_align(s_clock_time_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    s_clock_date_lbl = lv_label_create(s_clock_card);
    lv_label_set_text(s_clock_date_lbl, "CLOCK\nSYNCING");
    lv_obj_set_style_text_color(s_clock_date_lbl, COL_BLUE, 0);
    lv_obj_set_style_text_font(s_clock_date_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_align(s_clock_date_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_line_space(s_clock_date_lbl, 4, 0);
    lv_obj_align(s_clock_date_lbl, LV_ALIGN_RIGHT_MID, 0, 0);
}

void adjust_clock_card_size(size_t item_count) {
    if (!s_clock_card) return;
    if (item_count <= 2) {
        lv_obj_set_height(s_clock_card, 104);
        lv_obj_set_style_text_font(s_clock_time_lbl, &lv_font_montserrat_48, 0);
        lv_obj_set_style_text_font(s_clock_date_lbl, &lv_font_montserrat_16, 0);
    } else if (item_count == 3) {
        lv_obj_set_height(s_clock_card, 76);
        lv_obj_set_style_text_font(s_clock_time_lbl, &lv_font_montserrat_36, 0);
        lv_obj_set_style_text_font(s_clock_date_lbl, &lv_font_montserrat_14, 0);
    } else {
        lv_obj_set_height(s_clock_card, 56);
        lv_obj_set_style_text_font(s_clock_time_lbl, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_font(s_clock_date_lbl, &lv_font_montserrat_12, 0);
    }
}

void build_cards() {
    for (size_t i = 0; i < MAX_QUOTA_ITEMS; i++) {
        lv_obj_t *card = lv_obj_create(s_body);
        lv_obj_set_width(card, LV_PCT(100));
        lv_obj_set_height(card, 118);
        lv_obj_set_style_bg_color(card, COL_CARD, 0);
        lv_obj_set_style_border_color(card, COL_BORDER, 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_set_style_radius(card, 14, 0);
        lv_obj_set_style_pad_hor(card, 16, 0);
        lv_obj_set_style_pad_ver(card, 12, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *name_lbl = lv_label_create(card);
        lv_label_set_text(name_lbl, "Model");
        lv_obj_set_style_text_color(name_lbl, COL_TEXT, 0);
        lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_20, 0);
        lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name_lbl, 270);
        lv_obj_align(name_lbl, LV_ALIGN_TOP_LEFT, 0, 0);

        lv_obj_t *win_lbl = lv_label_create(card);
        lv_label_set_text(win_lbl, "");
        lv_obj_set_style_text_color(win_lbl, COL_MUTED, 0);
        lv_obj_set_style_text_font(win_lbl, &lv_font_montserrat_14, 0);
        lv_obj_align(win_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 2);

        lv_obj_t *pct_lbl = lv_label_create(card);
        lv_label_set_text(pct_lbl, "--%");
        lv_obj_set_style_text_color(pct_lbl, COL_GREEN, 0);
        lv_obj_set_style_text_font(pct_lbl, &lv_font_montserrat_28, 0);
        lv_obj_align(pct_lbl, LV_ALIGN_TOP_RIGHT, 0, -4);

        lv_obj_t *bar = lv_bar_create(card);
        lv_obj_set_size(bar, LV_PCT(100), 12);
        lv_bar_set_range(bar, 0, 100);
        lv_bar_set_value(bar, 0, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(bar, COL_TRACK, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(bar, 6, LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar, COL_GREEN, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(bar, 6, LV_PART_INDICATOR);
        lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -22);

        lv_obj_t *reset_lbl = lv_label_create(card);
        lv_label_set_text(reset_lbl, "Reset: --");
        lv_obj_set_style_text_color(reset_lbl, COL_MUTED, 0);
        lv_obj_set_style_text_font(reset_lbl, &lv_font_montserrat_14, 0);
        lv_obj_align(reset_lbl, LV_ALIGN_BOTTOM_RIGHT, 0, 2);

        lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);

        s_cards[i] = {card, name_lbl, win_lbl, pct_lbl, bar, reset_lbl};
    }
}

} // namespace

void ui_init(UiActionCallback on_rotate, UiActionCallback on_brightness) {
    s_on_rotate = on_rotate;
    s_on_brightness = on_brightness;

    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    // Header
    lv_obj_t *hdr = lv_obj_create(scr);
    lv_obj_set_size(hdr, 480, 52);
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 16, 0);
    lv_obj_set_style_pad_ver(hdr, 8, 0);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *logo = lv_img_create(hdr);
    lv_img_set_src(logo, &agy_logo_img);
    lv_obj_align(logo, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *title = lv_label_create(hdr);
    lv_label_set_text(title, "ANTIGRAVITY");
    lv_obj_set_style_text_color(title, COL_TEXT, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 44, 0);

    s_status_dot = lv_obj_create(hdr);
    lv_obj_set_size(s_status_dot, 10, 10);
    lv_obj_set_style_radius(s_status_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_status_dot, COL_AMBER, 0);
    lv_obj_set_style_border_width(s_status_dot, 0, 0);
    lv_obj_align(s_status_dot, LV_ALIGN_LEFT_MID, 198, 0);

    s_plan_lbl = lv_label_create(hdr);
    lv_label_set_text(s_plan_lbl, "");
    lv_obj_set_style_text_color(s_plan_lbl, COL_BLUE, 0);
    lv_obj_set_style_text_font(s_plan_lbl, &lv_font_montserrat_14, 0);
    lv_obj_align(s_plan_lbl, LV_ALIGN_LEFT_MID, 216, 1);

    lv_obj_t *bri_btn = make_header_btn(hdr, "75%", on_bri_clicked, &s_bri_lbl);
    lv_obj_align(bri_btn, LV_ALIGN_RIGHT_MID, 0, 0);

    lv_obj_t *rot_btn = make_header_btn(hdr, "ROT", on_rot_clicked, nullptr);
    lv_obj_align(rot_btn, LV_ALIGN_RIGHT_MID, -66, 0);

    // Body container (y=52..442 -> 390px)
    s_body = lv_obj_create(scr);
    lv_obj_set_size(s_body, 480, 390);
    lv_obj_align(s_body, LV_ALIGN_TOP_MID, 0, 52);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_body, 0, 0);
    lv_obj_set_style_pad_hor(s_body, 16, 0);
    lv_obj_set_style_pad_ver(s_body, 4, 0);
    lv_obj_set_style_pad_row(s_body, 12, 0);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);

    // Clock Hero Card at top of body
    build_clock_card();

    // Standby card
    s_standby_card = lv_obj_create(s_body);
    lv_obj_set_size(s_standby_card, LV_PCT(100), 210);
    lv_obj_set_style_bg_color(s_standby_card, COL_CARD, 0);
    lv_obj_set_style_border_color(s_standby_card, COL_BORDER, 0);
    lv_obj_set_style_border_width(s_standby_card, 1, 0);
    lv_obj_set_style_radius(s_standby_card, 16, 0);
    lv_obj_clear_flag(s_standby_card, LV_OBJ_FLAG_SCROLLABLE);

    s_standby_title = lv_label_create(s_standby_card);
    lv_label_set_text(s_standby_title, "Waiting for PC...");
    lv_obj_set_style_text_color(s_standby_title, COL_TEXT, 0);
    lv_obj_set_style_text_font(s_standby_title, &lv_font_montserrat_24, 0);
    lv_obj_align(s_standby_title, LV_ALIGN_CENTER, 0, -22);

    s_standby_sub = lv_label_create(s_standby_card);
    lv_label_set_text(s_standby_sub, "USB Serial 115200\nStart pc-sender/run_sender.bat");
    lv_obj_set_style_text_color(s_standby_sub, COL_MUTED, 0);
    lv_obj_set_style_text_font(s_standby_sub, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_align(s_standby_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_standby_sub, LV_ALIGN_CENTER, 0, 22);

    build_cards();

    // Footer (38px)
    lv_obj_t *ftr = lv_obj_create(scr);
    lv_obj_set_size(ftr, 480, 38);
    lv_obj_align(ftr, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(ftr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ftr, 0, 0);
    lv_obj_set_style_pad_hor(ftr, 18, 0);
    lv_obj_set_style_pad_ver(ftr, 4, 0);
    lv_obj_clear_flag(ftr, LV_OBJ_FLAG_SCROLLABLE);

    s_footer_left = lv_label_create(ftr);
    lv_label_set_text(s_footer_left, "Guition 4848S040");
    lv_obj_set_style_text_color(s_footer_left, COL_MUTED, 0);
    lv_obj_set_style_text_font(s_footer_left, &lv_font_montserrat_14, 0);
    lv_obj_align(s_footer_left, LV_ALIGN_LEFT_MID, 0, 0);

    s_footer_right = lv_label_create(ftr);
    lv_label_set_text(s_footer_right, "Not synced");
    lv_obj_set_style_text_color(s_footer_right, COL_MUTED, 0);
    lv_obj_set_style_text_font(s_footer_right, &lv_font_montserrat_14, 0);
    lv_obj_align(s_footer_right, LV_ALIGN_RIGHT_MID, 0, 0);
}

void ui_set_brightness_label(uint8_t pct) {
    if (!s_bri_lbl) return;
    char buf[12];
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)pct);
    lv_label_set_text(s_bri_lbl, buf);
}

void ui_update_clock(const QuotaState &state) {
    if (!s_clock_time_lbl || !s_clock_date_lbl) return;
    if (!state.has_clock) {
        lv_label_set_text(s_clock_time_lbl, "--:--:--");
        return;
    }
    int32_t sec = ((state.clock_sec % 86400) + 86400) % 86400;
    int32_t hh = sec / 3600;
    int32_t mm = (sec % 3600) / 60;
    int32_t ss = sec % 60;
    char tbuf[16];
    snprintf(tbuf, sizeof(tbuf), "%02ld:%02ld:%02ld", (long)hh, (long)mm, (long)ss);
    lv_label_set_text(s_clock_time_lbl, tbuf);

    if (state.date_str[0]) {
        lv_label_set_text(s_clock_date_lbl, state.date_str);
    }
}

void ui_apply_quota(const QuotaState &state) {
    ui_update_clock(state);

    if (state.plan[0]) {
        lv_label_set_text(s_plan_lbl, state.plan);
    } else {
        lv_label_set_text(s_plan_lbl, "");
    }

    if (state.has_error && state.item_count == 0) {
        adjust_clock_card_size(2);
        lv_obj_set_style_bg_color(s_status_dot, COL_RED, 0);
        lv_obj_clear_flag(s_standby_card, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_standby_title, "Quota Source Error");
        lv_label_set_text(s_standby_sub, state.error_msg[0] ? state.error_msg : "Check agy login on PC");
        for (size_t i = 0; i < MAX_QUOTA_ITEMS; i++) {
            lv_obj_add_flag(s_cards[i].card, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    if (!state.has_data || state.item_count == 0) {
        adjust_clock_card_size(2);
        lv_obj_set_style_bg_color(s_status_dot, COL_AMBER, 0);
        lv_obj_clear_flag(s_standby_card, LV_OBJ_FLAG_HIDDEN);
        for (size_t i = 0; i < MAX_QUOTA_ITEMS; i++) {
            lv_obj_add_flag(s_cards[i].card, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    lv_obj_add_flag(s_standby_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(s_status_dot, state.has_error ? COL_AMBER : COL_GREEN, 0);

    size_t count = state.item_count > MAX_QUOTA_ITEMS ? MAX_QUOTA_ITEMS : state.item_count;
    adjust_clock_card_size(count);

    int32_t clock_h = (count <= 2) ? 104 : (count == 3 ? 76 : 56);
    int32_t row_gap = (count <= 2) ? 12 : (count == 3 ? 10 : 6);
    lv_obj_set_style_pad_row(s_body, row_gap, 0);

    // Body inner height = 390 - 8 = 382px; subtract clock_h and gap below clock
    int32_t avail_h = 382 - clock_h - row_gap;
    int32_t card_h = (avail_h - (int32_t)(count - 1) * row_gap) / (int32_t)count;
    if (card_h > 126) card_h = 126;
    if (card_h < 52) card_h = 52;
    bool compact = (card_h < 82);

    for (size_t i = 0; i < MAX_QUOTA_ITEMS; i++) {
        if (i >= count) {
            lv_obj_add_flag(s_cards[i].card, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const QuotaItem &it = state.items[i];
        CardWidgets &cw = s_cards[i];
        lv_obj_clear_flag(cw.card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_height(cw.card, card_h);
        lv_obj_set_style_pad_ver(cw.card, compact ? 6 : 12, 0);

        lv_label_set_text(cw.name_lbl, it.name);
        lv_obj_set_style_text_font(cw.name_lbl, compact ? &lv_font_montserrat_16 : &lv_font_montserrat_20, 0);

        if (it.window[0]) {
            lv_label_set_text(cw.win_lbl, it.window);
            lv_obj_set_style_text_font(cw.win_lbl, compact ? &lv_font_montserrat_12 : &lv_font_montserrat_14, 0);
            lv_obj_clear_flag(cw.win_lbl, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(cw.win_lbl, LV_OBJ_FLAG_HIDDEN);
        }

        lv_color_t col = color_for_pct(it.pct);
        char pct_buf[12];
        if (it.pct >= 0) {
            snprintf(pct_buf, sizeof(pct_buf), "%d%%", it.pct);
            lv_bar_set_value(cw.bar, it.pct, LV_ANIM_OFF);
        } else {
            snprintf(pct_buf, sizeof(pct_buf), "--%%");
            lv_bar_set_value(cw.bar, 0, LV_ANIM_OFF);
        }
        lv_label_set_text(cw.pct_lbl, pct_buf);
        lv_obj_set_style_text_color(cw.pct_lbl, col, 0);
        lv_obj_set_style_text_font(cw.pct_lbl, compact ? &lv_font_montserrat_20 : &lv_font_montserrat_28, 0);

        lv_obj_set_style_bg_color(cw.bar, col, LV_PART_INDICATOR);
        lv_obj_set_height(cw.bar, compact ? 8 : 14);
        lv_obj_align(cw.bar, LV_ALIGN_BOTTOM_MID, 0, compact ? -16 : -24);

        char rst_buf[36];
        format_countdown(it.reset_sec, it.reset_label, rst_buf, sizeof(rst_buf));
        lv_label_set_text(cw.reset_lbl, rst_buf);
        lv_obj_set_style_text_font(cw.reset_lbl, compact ? &lv_font_montserrat_12 : &lv_font_montserrat_14, 0);
    }

    if (state.credits[0]) {
        char buf[40];
        snprintf(buf, sizeof(buf), "Credits: %s", state.credits);
        lv_label_set_text(s_footer_left, buf);
    } else if (state.has_error && state.error_msg[0]) {
        lv_label_set_text(s_footer_left, state.error_msg);
    } else {
        lv_label_set_text(s_footer_left, "USB Live");
    }
}

void ui_tick_1s(QuotaState &state, uint32_t stale_threshold_ms) {
    if (state.has_clock) {
        state.clock_sec = (state.clock_sec + 1) % 86400;
        ui_update_clock(state);
    }

    if (!state.has_data) return;

    for (size_t i = 0; i < state.item_count && i < MAX_QUOTA_ITEMS; i++) {
        if (state.items[i].reset_sec > 0) {
            state.items[i].reset_sec--;
            char rst_buf[36];
            format_countdown(state.items[i].reset_sec, state.items[i].reset_label, rst_buf, sizeof(rst_buf));
            lv_label_set_text(s_cards[i].reset_lbl, rst_buf);
        }
    }

    uint32_t age_ms = millis() - state.last_rx_ms;
    uint32_t age_s = age_ms / 1000;
    char buf[36];
    if (age_ms > stale_threshold_ms) {
        lv_obj_set_style_bg_color(s_status_dot, COL_AMBER, 0);
        if (age_s >= 3600) {
            snprintf(buf, sizeof(buf), "STALE %luh ago", (unsigned long)(age_s / 3600));
        } else {
            snprintf(buf, sizeof(buf), "STALE %lum ago", (unsigned long)(age_s / 60));
        }
    } else {
        lv_obj_set_style_bg_color(s_status_dot, state.has_error ? COL_AMBER : COL_GREEN, 0);
        if (age_s < 60) {
            snprintf(buf, sizeof(buf), "Synced %lus ago", (unsigned long)age_s);
        } else {
            snprintf(buf, sizeof(buf), "Synced %lum ago", (unsigned long)(age_s / 60));
        }
    }
    lv_label_set_text(s_footer_right, buf);
}
