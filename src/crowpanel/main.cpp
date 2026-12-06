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

LGFX lcd;
#include "touch.h"   // Elecrow's GT911 + PCA9557 helper (uses lcd and Wire1)

AppState app;

static uint32_t tickGet() { return millis(); }

static void flushCb(lv_display_t *disp, const lv_area_t *, uint8_t *px) {
    lcd.bus.presentFrameBuffer(px);
    lv_display_flush_ready(disp);
}

static void touchCb(lv_indev_t *, lv_indev_data_t *data) {
    data->state = LV_INDEV_STATE_RELEASED;
    if (touch_touched()) {
        data->state = LV_INDEV_STATE_PRESSED;
        data->point.x = touch_last_x;
        data->point.y = touch_last_y;
    }
}

static bool haveSavedWifi() {
    wifi_config_t conf;
    return esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0];
}

void setup() {
    Serial.begin(115200);
    app.lock = xSemaphoreCreateMutex();
    app.otaPercent = -1;
    settingsLoad();
    applyTimeZone();

    // Display + touch bring-up, same order as Elecrow's example.
    Wire1.begin(I2C_SDA, I2C_SCL);
    Wire1.setClock(400000);
    if (!lcd.begin()) Serial.println("lcd.begin() failed");
    delay(200);
    Wire1.end();
    delay(10);
    Wire1.begin(I2C_SDA, I2C_SCL);
    Wire1.setClock(400000);

    lv_init();
    lv_tick_set_cb(tickGet);
    touch_init();

    lv_display_t *disp = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, flushCb);
    lv_display_set_buffers(disp, lcd.bus.getFrameBuffer(0), lcd.bus.getFrameBuffer(1),
                           SCREEN_W * SCREEN_H * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_indev_t *tp = lv_indev_create();
    lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(tp, touchCb);

    ledcAttach(BACKLIGHT_PIN, 5000, 8);
    uiApplyBrightness();
    uiInit();

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    if (haveSavedWifi()) WiFi.begin();
    else uiShowWifiSetup("Welcome! Pick your home Wi-Fi to get started.");

    configTzTime(TIMEZONES[settings.tzIndex].posix, "pool.ntp.org", "time.google.com");
    netTaskStart();
}

void loop() {
    static uint32_t wifiLostAt = 0;
    static bool promptedWifi = false;

    // If the saved network can't be reached for a while (moved house, new router), offer setup.
    if (WiFi.status() == WL_CONNECTED) {
        wifiLostAt = 0;
        promptedWifi = false;
    } else if (haveSavedWifi()) {
        if (!wifiLostAt) wifiLostAt = millis();
        if (!promptedWifi && millis() - wifiLostAt > 45000) {
            promptedWifi = true;
            uiShowWifiSetup("Can't reach the saved Wi-Fi. Pick a network, or tap back to keep waiting.");
        }
    }

    uiTick();
    lv_timer_handler();
    delay(5);
}
