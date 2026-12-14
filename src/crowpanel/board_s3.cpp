// 7" CrowPanel (ESP32-S3): RGB panel through LovyanGFX, GT911 touch behind a PCA9557 expander.
#if !BOARD_P4
#include <Arduino.h>
#include "board_s3_lgfx.h"

LGFX lcd;
#include "touch_s3.h"   // Elecrow's GT911 + PCA9557 helper (uses lcd and Wire1)

void boardInit() {
    // Same order as Elecrow's V3.0 example: expander/touch reset first, then the RGB panel.
    Wire1.begin(I2C_SDA, I2C_SCL);
    Wire1.setClock(400000);
    touch_init();
    if (!lcd.begin()) Serial.println("lcd.begin() failed");
    delay(200);
    Wire1.end();
    delay(10);
    Wire1.begin(I2C_SDA, I2C_SCL);
    Wire1.setClock(400000);
    touch_probe();
    ledcAttach(BACKLIGHT_PIN, 5000, 8);
}

uint8_t *boardFrameBuffer(int index) { return (uint8_t *)lcd.bus.getFrameBuffer(index); }

void boardPresent(uint8_t *fb) { lcd.bus.presentFrameBuffer(fb); }

void boardDisplayResync() { lcd.bus.resync(); }

bool boardTouch(int16_t &x, int16_t &y) {
    if (!touch_touched()) return false;
    x = touch_last_x;
    y = touch_last_y;
    return true;
}

void boardBacklight(uint8_t percent) { ledcWrite(BACKLIGHT_PIN, percent * 255 / 100); }

void boardBeforeWifi() {}
#endif
