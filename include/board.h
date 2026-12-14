#pragma once
// What the CrowPanel app needs from the hardware. Each board implements it in
// src/crowpanel/board_*.cpp:
//   7" CrowPanel  (ESP32-S3, 800x480 RGB panel)        board_s3.cpp
//   9" CrowPanel Advance (ESP32-P4, 1024x600 MIPI-DSI)  board_p4.cpp   (BOARD_P4=1)
#include <stdint.h>

#if BOARD_P4
constexpr int SCREEN_W = 1024;
constexpr int SCREEN_H = 600;
#define UI_LARGE 1
#else
constexpr int SCREEN_W = 800;
constexpr int SCREEN_H = 480;
#define UI_LARGE 0
#endif

void boardInit();                         // display, touch and backlight, ready to draw
uint8_t *boardFrameBuffer(int index);     // two full-screen RGB565 buffers for LVGL
void boardPresent(uint8_t *fb);           // show this buffer; returns once the other may be drawn
bool boardTouch(int16_t &x, int16_t &y);  // true while pressed, with screen coordinates
void boardBacklight(uint8_t percent);
void boardDisplayResync();              // 7": re-align the RGB panel if it has slipped (no-op on the 9")
void boardBeforeWifi();                   // board-specific Wi-Fi setup before WiFi.mode()
