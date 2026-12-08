#pragma once
// Display driver setup for the Elecrow CrowPanel 7.0" ESP32-S3 HMI (V3.0).
// Pin map and panel timing come from Elecrow's official V3.0 PlatformIO example.

#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>

constexpr int SCREEN_W = 800;
constexpr int SCREEN_H = 480;
constexpr int BACKLIGHT_PIN = 2;
constexpr int I2C_SDA = 19;
constexpr int I2C_SCL = 20;

class LGFX : public lgfx::LGFX_Device {
public:
    lgfx::Bus_RGB bus;
    lgfx::Panel_RGB panel;

    LGFX() {
        auto b = bus.config();
        b.panel = &panel;
        b.pin_d0 = GPIO_NUM_15;  b.pin_d1 = GPIO_NUM_7;   b.pin_d2 = GPIO_NUM_6;   b.pin_d3 = GPIO_NUM_5;
        b.pin_d4 = GPIO_NUM_4;   b.pin_d5 = GPIO_NUM_9;   b.pin_d6 = GPIO_NUM_46;  b.pin_d7 = GPIO_NUM_3;
        b.pin_d8 = GPIO_NUM_8;   b.pin_d9 = GPIO_NUM_16;  b.pin_d10 = GPIO_NUM_1;  b.pin_d11 = GPIO_NUM_14;
        b.pin_d12 = GPIO_NUM_21; b.pin_d13 = GPIO_NUM_47; b.pin_d14 = GPIO_NUM_48; b.pin_d15 = GPIO_NUM_45;
        b.pin_henable = GPIO_NUM_41;
        b.pin_vsync = GPIO_NUM_40;
        b.pin_hsync = GPIO_NUM_39;
        b.pin_pclk = GPIO_NUM_0;
        b.freq_write = 13000000;   // ~27 Hz refresh. Elecrow uses 15-24 MHz, but with Wi-Fi + LVGL sharing PSRAM, 15 still flickered while scrolling
        b.hsync_polarity = 0; b.hsync_front_porch = 40; b.hsync_pulse_width = 48; b.hsync_back_porch = 40;
        b.vsync_polarity = 0; b.vsync_front_porch = 1;  b.vsync_pulse_width = 31; b.vsync_back_porch = 13;
        b.pclk_active_neg = 1; b.de_idle_high = 0; b.pclk_idle_high = 0;
        bus.config(b);

        auto p = panel.config();
        p.memory_width = SCREEN_W;  p.memory_height = SCREEN_H;
        p.panel_width = SCREEN_W;   p.panel_height = SCREEN_H;
        p.offset_x = 0; p.offset_y = 0;
        panel.config(p);

        panel.setBus(&bus);
        setPanel(&panel);
    }
};

extern LGFX lcd;
