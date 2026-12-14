// 9" CrowPanel Advance (ESP32-P4, DHE04209D): 1024x600 IPS on MIPI-DSI (EK79007 controller),
// GT911 touch on its own I2C pins, Wi-Fi through the ESP32-C6 co-processor over SDIO.
// Pins, timing and the panel init sequence come from Elecrow's 9" (and identical 7") P4
// examples: github.com/Elecrow-RD/CrowPanel-Advanced-9inch-ESP32-P4-HMI-AI-Display-1024x600-IPS-Touch-Screen
#if BOARD_P4
#include <Arduino.h>
#include <Wire.h>
#include "touch_watchdog.h"
#include <WiFi.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_ldo_regulator.h>
#include <freertos/semphr.h>
#include "board.h"

// ---- pins
constexpr int LCD_RST = 41;
constexpr int BL_PWM = 31;
constexpr int BL_POWER = 29;          // per Elecrow's ESPHome config; held high
constexpr int TP_SDA = 45, TP_SCL = 46, TP_INT = 42, TP_RST = 40;
// ESP32-C6 over SDIO (board V1.1 and later: 4-bit bus)
constexpr int C6_CLK = 18, C6_CMD = 19, C6_D0 = 17, C6_D1 = 16, C6_D2 = 15, C6_D3 = 14, C6_RST = 32;

// ---- display
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t frameDone;
static void *fbs[2];

static bool IRAM_ATTR onRefreshDone(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t *, void *) {
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(frameDone, &woken);
    return woken == pdTRUE;
}

static void check(esp_err_t e, const char *what) {
    if (e != ESP_OK) Serial.printf("[lcd] %s failed: %s\n", what, esp_err_to_name(e));
}

static void displayInit() {
    // The MIPI D-PHY runs from the P4's internal LDO 3; LDO 4 feeds the touch/I2C pull-ups.
    static esp_ldo_channel_handle_t ldoPhy, ldoIo;
    esp_ldo_channel_config_t phy = {.chan_id = 3, .voltage_mv = 2500};
    check(esp_ldo_acquire_channel(&phy, &ldoPhy), "LDO3");
    esp_ldo_channel_config_t io = {.chan_id = 4, .voltage_mv = 3300};
    check(esp_ldo_acquire_channel(&io, &ldoIo), "LDO4");

    pinMode(BL_POWER, OUTPUT);
    digitalWrite(BL_POWER, HIGH);
    pinMode(LCD_RST, OUTPUT);
    digitalWrite(LCD_RST, LOW);
    delay(10);
    digitalWrite(LCD_RST, HIGH);
    delay(120);

    esp_lcd_dsi_bus_handle_t bus;
    esp_lcd_dsi_bus_config_t busCfg = {
        .bus_id = 0,
        .num_data_lanes = 2,
#if CONFIG_ESP32P4_SELECTS_REV_LESS_V3
        // Early P4 chips (rev v1.x) can only feed the D-PHY PLL from PLL_F20M / F25M / RC_FAST;
        // the v3 default (XTAL) makes esp_lcd_new_dsi_bus() abort on them.
        .phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT_LEGACY,
#else
        .phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT,
#endif
        .lane_bit_rate_mbps = 1000,
    };
    check(esp_lcd_new_dsi_bus(&busCfg, &bus), "DSI bus");

    esp_lcd_panel_io_handle_t dbi;
    esp_lcd_dbi_io_config_t dbiCfg = {.virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8};
    check(esp_lcd_new_panel_io_dbi(bus, &dbiCfg, &dbi), "DBI io");

    // EK79007 power-on sequence (the esp_lcd_ek79007 driver's defaults, which Elecrow uses).
    struct Cmd { uint8_t reg; uint8_t val; } cmds[] = {
        {0xB2, 0x10},   // pad control: 2 data lanes
        {0x80, 0x8B}, {0x81, 0x78}, {0x82, 0x84}, {0x83, 0x88}, {0x84, 0xA8}, {0x85, 0xE3}, {0x86, 0x88},
    };
    for (auto &c : cmds) check(esp_lcd_panel_io_tx_param(dbi, c.reg, &c.val, 1), "panel cmd");
    check(esp_lcd_panel_io_tx_param(dbi, 0x11, nullptr, 0), "sleep out");
    delay(120);

    esp_lcd_dpi_panel_config_t dpi = {};
    dpi.virtual_channel = 0;
    dpi.dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
    dpi.dpi_clock_freq_mhz = 51;          // ~55 Hz with these porches
    dpi.in_color_format = LCD_COLOR_FMT_RGB565;
    dpi.num_fbs = 2;
    dpi.video_timing.h_size = SCREEN_W;
    dpi.video_timing.v_size = SCREEN_H;
    dpi.video_timing.hsync_pulse_width = 70;
    dpi.video_timing.hsync_back_porch = 160;
    dpi.video_timing.hsync_front_porch = 160;
    dpi.video_timing.vsync_pulse_width = 10;
    dpi.video_timing.vsync_back_porch = 23;
    dpi.video_timing.vsync_front_porch = 21;
    check(esp_lcd_new_panel_dpi(bus, &dpi, &panel), "DPI panel");
    check(esp_lcd_panel_init(panel), "panel init");
    check(esp_lcd_dpi_panel_get_frame_buffer(panel, 2, &fbs[0], &fbs[1]), "frame buffers");
    memset(fbs[0], 0, SCREEN_W * SCREEN_H * 2);
    memset(fbs[1], 0, SCREEN_W * SCREEN_H * 2);

    frameDone = xSemaphoreCreateBinary();
    esp_lcd_dpi_panel_event_callbacks_t cbs = {};
    cbs.on_refresh_done = onRefreshDone;
    check(esp_lcd_dpi_panel_register_event_callbacks(panel, &cbs, nullptr), "callbacks");
    check(esp_lcd_panel_io_tx_param(dbi, 0x29, nullptr, 0), "display on");
}

uint8_t *boardFrameBuffer(int index) { return (uint8_t *)fbs[index]; }

void boardPresent(uint8_t *fb) {
    // Passing one of the driver's own frame buffers just switches the scan-out to it (no copy).
    // Wait for the frame in progress to finish so LVGL never draws into the buffer on screen.
    xSemaphoreTake(frameDone, 0);
    esp_lcd_panel_draw_bitmap(panel, 0, 0, SCREEN_W, SCREEN_H, fb);
    xSemaphoreTake(frameDone, pdMS_TO_TICKS(50));
}

// ---- touch (GT911)
static uint8_t gtAddr = 0x5D;

static bool gtRead(uint16_t reg, uint8_t *buf, size_t n) {
    Wire.beginTransmission(gtAddr);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(gtAddr, n) != n) return false;
    for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
    return true;
}

static void gtClear() {
    Wire.beginTransmission(gtAddr);
    Wire.write(0x81);
    Wire.write(0x4E);
    Wire.write(0);
    Wire.endTransmission();
}

// Reset with INT held low, which selects address 0x5D. Used at start-up and by the touch watchdog.
static void gtReset() {
    pinMode(TP_INT, OUTPUT);
    pinMode(TP_RST, OUTPUT);
    digitalWrite(TP_INT, LOW);
    digitalWrite(TP_RST, LOW);
    delay(10);
    digitalWrite(TP_RST, HIGH);
    delay(10);
    pinMode(TP_INT, INPUT);
    delay(50);
}

static void touchInit() {
    gtReset();
    Wire.begin(TP_SDA, TP_SCL, 400000);
    String found;
    for (uint8_t a = 1; a < 127; a++) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) found += String(" 0x") + String(a, HEX);
    }
    for (uint8_t a : {(uint8_t)0x5D, (uint8_t)0x14}) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) { gtAddr = a; break; }
    }
    Serial.printf("[touch] I2C devices:%s -> GT911 at 0x%02x\n", found.length() ? found.c_str() : " none", gtAddr);
}

bool boardTouch(int16_t &x, int16_t &y) {
    static uint32_t lastPoll = 0, backoffUntil = 0;
    static bool pressed = false;
    static int16_t lx = 0, ly = 0;
    uint32_t now = millis();
    if (now - lastPoll >= 20 && (int32_t)(now - backoffUntil) >= 0) {
        lastPoll = now;
        static TouchWatchdog watchdog;
        uint8_t status = 0;
        if (!gtRead(0x814E, &status, 1)) {
            backoffUntil = now + 1000;   // controller not answering: try again in a second
            pressed = false;
            if (watchdog.failed(now)) {
                gtReset();
                gtAddr = 0x5D;
                Wire.beginTransmission(0x5D);
                if (Wire.endTransmission() != 0) gtAddr = 0x14;   // latched the other address
                backoffUntil = millis();                         // try it straight away
            }
        } else {
            watchdog.ok();
            if (status & 0x80) {
                uint8_t n = status & 0x0F;
                pressed = n > 0 && n <= 5;
                uint8_t p[7];
                if (pressed && gtRead(0x814F, p, sizeof(p))) {
                    lx = constrain(p[1] | (p[2] << 8), 0, SCREEN_W - 1);
                    ly = constrain(p[3] | (p[4] << 8), 0, SCREEN_H - 1);
                }
                gtClear();
            }
        }
    }
    x = lx;
    y = ly;
    return pressed;
}

// ---- backlight, Wi-Fi
void boardBacklight(uint8_t percent) { ledcWrite(BL_PWM, percent * 1023 / 100); }

void boardDisplayResync() {}   // MIPI-DSI panel: nothing to re-align

void boardInit() {
    displayInit();
    touchInit();
    ledcAttach(BL_PWM, 30000, 10);
}

void boardBeforeWifi() {
    WiFi.setPins(C6_CLK, C6_CMD, C6_D0, C6_D1, C6_D2, C6_D3, C6_RST);
}
#endif
