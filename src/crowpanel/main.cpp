// F1 Desk Display — main entry.
// Core 1 (this loop) runs the screen and touch through LVGL; core 0 runs the network task
// (f1data.cpp) that fetches standings, results, news, live timing and updates.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <lvgl.h>
#include "board.h"
#include "app_state.h"
#include "settings.h"
#include "f1data.h"
#include "ui.h"
#include "bootinfo.h"

AppState app;

static uint32_t tickGet() { return millis(); }

// DIRECT mode: LVGL redraws only the changed areas straight into the back buffer (and copies
// them into the other buffer after a swap), so a small change no longer rewrites all 768 KB of
// PSRAM. Swap buffers once per refresh, on the last area.
static void flushCb(lv_display_t *disp, const lv_area_t *, uint8_t *px) {
    if (lv_display_flush_is_last(disp)) boardPresent(px);
    lv_display_flush_ready(disp);
}

static void touchCb(lv_indev_t *, lv_indev_data_t *data) {
    int16_t x, y;
    data->state = LV_INDEV_STATE_RELEASED;
    if (boardTouch(x, y)) {
        data->state = LV_INDEV_STATE_PRESSED;
        data->point.x = x;
        data->point.y = y;
    }
}

static bool haveSavedWifi() {
    wifi_config_t conf;
    if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0]) return true;
    String ssid, pass;
    return wifiRecall(ssid, pass);
}

static void logMemory() {
    Serial.printf("[mem] internal free %u (largest %u, lowest %u), PSRAM free %u\n",
                  heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

void setup() {
    Serial.begin(115200);
    app.lock = xSemaphoreCreateMutex();
    app.otaPercent = -1;
    settingsLoad();
    applyTimeZone();
    bootInfoInit();

    boardInit();
    lv_init();
    lv_tick_set_cb(tickGet);

    lv_display_t *disp = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, flushCb);
    lv_display_set_buffers(disp, boardFrameBuffer(0), boardFrameBuffer(1),
                           SCREEN_W * SCREEN_H * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_indev_t *tp = lv_indev_create();
    lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(tp, touchCb);

    uiApplyBrightness();
    uiInit();

    boardBeforeWifi();
    WiFi.mode(WIFI_STA);
#if BOARD_P4
    {   // Wi-Fi runs on the ESP32-C6; its firmware must be compatible with ours.
        uint32_t hm, hn, hp, sm, sn, sp;
        hostedGetHostVersion(&hm, &hn, &hp);
        hostedGetSlaveVersion(&sm, &sn, &sp);
        Serial.printf("[wifi] ESP-Hosted: P4 %u.%u.%u, C6 %u.%u.%u\n", hm, hn, hp, sm, sn, sp);
    }
#endif
    WiFi.setAutoReconnect(true);
    if (haveSavedWifi()) wifiBeginSaved();
    else uiShowWifiSetup("Welcome! Pick your home Wi-Fi to get started.");

    startTimeSync();
    netTaskStart();
    logMemory();
}

void loop() {
    static uint32_t wifiLostAt = 0;
    static bool promptedWifi = false;

    // If the saved network can't be reached for a while (moved house, new router), offer setup.
    if (WiFi.status() == WL_CONNECTED) {
        wifiLostAt = 0;
        promptedWifi = false;
        static bool copied = false;   // once per start: keep our own copy of the network in use
        if (!copied) {
            copied = true;
            wifi_config_t conf;
            if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0])
                wifiRemember((const char *)conf.sta.ssid, (const char *)conf.sta.password);
        }
    } else if (haveSavedWifi()) {
        if (!wifiLostAt) wifiLostAt = millis();
        if (!promptedWifi && millis() - wifiLostAt > 45000) {
            promptedWifi = true;
            uiShowWifiSetup("Can't reach the saved Wi-Fi. Pick a network, or tap back to keep waiting.");
        }
    }

    bootInfoTick();
    static uint32_t resyncAt = 0;
    if (millis() - resyncAt >= 1000) { resyncAt = millis(); boardDisplayResync(); }
    static uint32_t memLogAt = 0;
    if (millis() - memLogAt > 300000) { memLogAt = millis(); logMemory(); }
    uiTick();
    lv_timer_handler();
    delay(5);
}
