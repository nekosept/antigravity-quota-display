#pragma once

#include <Arduino.h>
#include <Arduino_GFX_Library.h>

// Guition ESP32-S3-4848S040 (4.0" 480x480 ST7701S RGB + GT911 I2C Touch)
static constexpr int16_t SCR_W = 480;
static constexpr int16_t SCR_H = 480;

static constexpr int PIN_BL        = 38;
static constexpr int PIN_TOUCH_SDA = 19;
static constexpr int PIN_TOUCH_SCL = 45;

#ifndef BOUNCE_BUFFER_PX
#define BOUNCE_BUFFER_PX 9600
#endif

#ifndef PCLK_HZ
#define PCLK_HZ 10000000
#endif

// 3-wire SPI for ST7701S panel initialization
inline Arduino_DataBus *create_panel_bus() {
    return new Arduino_SWSPI(
        GFX_NOT_DEFINED /* DC */,
        39 /* CS */,
        48 /* SCK */,
        47 /* MOSI */,
        GFX_NOT_DEFINED /* MISO */
    );
}

// 16-bit RGB565 parallel interface
inline Arduino_ESP32RGBPanel *create_rgb_panel() {
    return new Arduino_ESP32RGBPanel(
        18 /* DE */, 17 /* VSYNC */, 16 /* HSYNC */, 21 /* PCLK */,
        11 /* R0 */, 12 /* R1 */, 13 /* R2 */, 14 /* R3 */, 0 /* R4 */,
        8 /* G0 */, 20 /* G1 */, 3 /* G2 */, 46 /* G3 */, 9 /* G4 */, 10 /* G5 */,
        4 /* B0 */, 5 /* B1 */, 6 /* B2 */, 7 /* B3 */, 15 /* B4 */,
        1 /* hsync_polarity */, 10 /* hsync_front_porch */, 8 /* hsync_pulse_width */, 50 /* hsync_back_porch */,
        1 /* vsync_polarity */, 10 /* vsync_front_porch */, 8 /* vsync_pulse_width */, 20 /* vsync_back_porch */,
        0 /* pclk_active_neg */, PCLK_HZ /* prefer_speed */, false /* useBigEndian */,
        0 /* de_idle_high */, 0 /* pclk_idle_high */, BOUNCE_BUFFER_PX /* bounce_buffer_size_px */
    );
}

inline Arduino_RGB_Display *create_display(Arduino_ESP32RGBPanel *rgbpanel, Arduino_DataBus *bus) {
    return new Arduino_RGB_Display(
        SCR_W, SCR_H, rgbpanel, 0 /* rotation handled by LVGL sw_rotate */, true /* auto_flush */,
        bus, GFX_NOT_DEFINED /* RST */, st7701_type9_init_operations, sizeof(st7701_type9_init_operations)
    );
}
