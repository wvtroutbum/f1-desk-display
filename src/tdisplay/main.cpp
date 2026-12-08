// Test build for the LilyGO T-Display-S3 (1.9", 320x170, ESP32-S3R8 — HackerBox 0085).
// Runs the same network, replay and update code as the CrowPanel display, with a small readout
// and a detailed log over USB (115200 baud: `pio device monitor -e tdisplay-test`).
//
// Buttons:  left (BOOT)  tap = switch Status / Live view
//           right        tap = test mode on/off (replay last race)   hold 2 s = check for updates now

#include <Arduino.h>
#include <WiFi.h>
#include <LovyanGFX.hpp>
#include "app_state.h"
#include "settings.h"
#include "teams.h"
#include "f1data.h"
#include "bootinfo.h"

#if __has_include("test_config.h")
#include "test_config.h"
#else
#error "Copy include/test_config.example.h to include/test_config.h and fill in your Wi-Fi details"
#endif

const char *liveAcronym(int number);
const char *liveTeamColour(int number);

AppState app;

// ---------------------------------------------------------------- display (pins from LilyGO's own examples)

class LGFX : public lgfx::LGFX_Device {
    lgfx::Bus_Parallel8 bus;
    lgfx::Panel_ST7789 panel;
    lgfx::Light_PWM light;
public:
    LGFX() {
        auto b = bus.config();
        b.pin_wr = 8; b.pin_rd = 9; b.pin_rs = 7;
        b.pin_d0 = 39; b.pin_d1 = 40; b.pin_d2 = 41; b.pin_d3 = 42;
        b.pin_d4 = 45; b.pin_d5 = 46; b.pin_d6 = 47; b.pin_d7 = 48;
        b.freq_write = 20000000;
        bus.config(b);
        panel.setBus(&bus);
        auto p = panel.config();
        p.pin_cs = 6; p.pin_rst = 5; p.pin_busy = -1;
        p.offset_rotation = 1; p.offset_x = 35;
        p.readable = false; p.invert = true; p.rgb_order = false;
        p.dlen_16bit = false; p.bus_shared = false;
        p.panel_width = 170; p.panel_height = 320;
        panel.config(p);
        auto l = light.config();
        l.pin_bl = 38; l.invert = false; l.freq = 22000; l.pwm_channel = 7;
        light.config(l);
        panel.setLight(&light);
        setPanel(&panel);
    }
};

static LGFX lcd;
static LGFX_Sprite fb(&lcd);

constexpr int PIN_POWER_ON = 15;
constexpr int PIN_BTN_LEFT = 0;
constexpr int PIN_BTN_RIGHT = 14;

static uint16_t c565(uint32_t rgb) { return lgfx::color565(rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF); }

// The built-in fonts are ASCII; swap the common typographic characters for plain ones.
static String ascii(const char *s) {
    String in(s ? s : ""), out;
    out.reserve(in.length());
    for (size_t i = 0; i < in.length(); i++) {
        uint8_t c = in[i];
        if (c < 0x80) { out += (char)c; continue; }
        if (c == 0xE2 && i + 2 < in.length()) {
            uint8_t b1 = in[i + 1], b2 = in[i + 2];
            i += 2;
            if (b1 == 0x80 && (b2 == 0x98 || b2 == 0x99)) out += '\'';
            else if (b1 == 0x80 && (b2 == 0x9C || b2 == 0x9D)) out += '"';
            else if (b1 == 0x80 && (b2 == 0x93 || b2 == 0x94)) out += '-';
            else if (b1 == 0x80 && b2 == 0xA6) out += "...";
            continue;
        }
        if (c == 0xC2 && i + 1 < in.length()) {
            uint8_t b1 = in[++i];
            if (b1 == 0xB7) out += '|';
            else if (b1 == 0xA0) out += ' ';
            continue;
        }
        if (c == 0xC3 && i + 1 < in.length()) {   // accented Latin letters -> base letter
            static const char *map = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
            uint8_t b1 = in[++i];
            if (b1 >= 0x80 && b1 <= 0xBF) out += map[b1 - 0x80];
            continue;
        }
    }
    return out;
}

static String upper(const char *s) { String u = ascii(s); u.toUpperCase(); return u; }

static String agoText(time_t t) {
    if (!t) return "";
    long d = (long)(time(nullptr) - t);
    if (d < 3600) return String(max(1L, d / 60)) + "m ago";
    if (d < 86400) return String(d / 3600) + "h ago";
    return String(d / 86400) + "d ago";
}

// Word-wrap `s` into at most `maxLines` lines of width `w`; returns the y after the last line.
static int drawWrapped(const String &s, int x, int y, int w, int maxLines, int lineH) {
    String line, word;
    int lines = 0;
    auto flush = [&](bool last) {
        if (last && lines == maxLines - 1 && fb.textWidth(line) > w) {
            while (line.length() && fb.textWidth(line + "...") > w) line.remove(line.length() - 1);
            line += "...";
        }
        fb.drawString(line, x, y + lines * lineH);
        lines++;
        line = "";
    };
    String text = s + " ";
    for (size_t i = 0; i < text.length() && lines < maxLines; i++) {
        if (text[i] != ' ') { word += text[i]; continue; }
        String candidate = line.length() ? line + " " + word : word;
        if (fb.textWidth(candidate) <= w) line = candidate;
        else {
            if (lines == maxLines - 1) { line = candidate; break; }
            flush(false);
            line = word;
        }
        word = "";
    }
    if (line.length() && lines < maxLines) flush(true);
    return y + lines * lineH;
}

// ---------------------------------------------------------------- views

static bool showLive = false;

// Top headline, copied out of the shared news list each frame.
static Headline g_topNews;
static int g_newsCount = 0;

static void drawStatus(const DriverEntry *d, const StatusData &st, const TeamTheme &t) {
    const int W = fb.width();
    fb.fillScreen(c565(t.bg));
    fb.fillRect(0, 0, W, 30, c565(t.solidPanel ? t.panel : t.card));
    fb.fillRect(0, 30, W, 2, c565(t.accent));
    fb.setTextDatum(textdatum_t::top_left);
    fb.setFont(&fonts::DejaVu18);
    fb.setTextColor(c565(t.solidPanel ? t.panelText : 0xFFFFFF));
    if (d) {
        fb.drawString(upper(d->last) + " #" + d->number, 6, 7);
        fb.setFont(&fonts::DejaVu12);
        fb.setTextDatum(textdatum_t::top_right);
        fb.drawString(String("P") + d->champPos + "  " + String(d->points, 0) + " pts", W - 6, 9);
    } else {
        fb.drawString(settings.driverNumber ? "Loading drivers..." : "No driver set", 6, 7);
    }

    fb.setTextDatum(textdatum_t::top_left);
    fb.setFont(&fonts::DejaVu9);
    fb.setTextColor(c565(t.muted));
    fb.drawString("LAST RACE", 6, 38);
    fb.drawString("NEXT", 6, 74);
    fb.setFont(&fonts::DejaVu24);
    fb.setTextColor(c565(t.highlight));
    fb.drawString(st.valid ? ascii(st.lastRaceResult) : "-", 6, 48);
    fb.setFont(&fonts::DejaVu12);
    fb.setTextColor(0xFFFF);
    fb.drawString(ascii(st.lastRaceDetail), 70, 54);

    String next = ascii(st.nextRaceName);
    if (st.nextRaceTime) {
        struct tm tm;
        time_t nt = st.nextRaceTime;
        localtime_r(&nt, &tm);
        char buf[32];
        strftime(buf, sizeof(buf), "  %b %e, %l:%M %p", &tm);
        next += buf;
    }
    fb.drawString(next.length() ? next : "-", 40, 72);

    fb.drawFastHLine(6, 92, W - 12, c565(t.line));
    if (g_newsCount) {
        int y = drawWrapped(ascii(g_topNews.title), 6, 98, W - 12, 2, 16);
        fb.setFont(&fonts::DejaVu9);
        fb.setTextColor(c565(t.muted));
        String meta = String(g_topNews.source);
        if (g_topNews.published) meta += " | " + agoText(g_topNews.published);
        if (g_newsCount > 1) meta += "   (+" + String(g_newsCount - 1) + " more)";
        fb.drawString(meta, 6, y + 2);
    }
}

static void drawLive(const DriverEntry *d, const LiveData &L, const TeamTheme &t) {
    const int W = fb.width();
    fb.fillScreen(c565(t.bg));
    fb.fillRect(0, 0, W, 26, c565(t.card));
    fb.fillRect(0, 26, W, 2, c565(t.accent));
    fb.fillRoundRect(4, 5, 58, 16, 8, c565(0xE10600));
    fb.setFont(&fonts::DejaVu9);
    fb.setTextColor(0xFFFF);
    fb.setTextDatum(textdatum_t::middle_center);
    fb.drawString(L.replay ? "REPLAY" : "LIVE", 33, 13);
    fb.setTextDatum(textdatum_t::middle_left);
    fb.setFont(&fonts::DejaVu12);
    fb.drawString(upper(L.sessionName), 68, 13);
    fb.setTextDatum(textdatum_t::middle_right);
    if (L.lap) fb.drawString(String("LAP ") + L.lap, W - 6, 13);

    if (!L.active) {
        fb.setTextDatum(textdatum_t::middle_center);
        fb.drawString(settings.replayMode ? "Finding the last race..." : "No race running", W / 2, 90);
        fb.setFont(&fonts::DejaVu9);
        fb.drawString("Right button: test mode on/off", W / 2, 115);
        return;
    }

    fb.setTextDatum(textdatum_t::top_left);
    fb.setFont(&fonts::DejaVu56);
    fb.setTextColor(c565(t.highlight));
    fb.drawString(L.position ? String("P") + L.position : String("P-"), 6, 34);
    fb.setFont(&fonts::DejaVu12);
    fb.setTextColor(0xFFFF);
    if (d) fb.drawString(upper(d->last), 8, 94);

    int x = 132;
    fb.setFont(&fonts::DejaVu9);
    fb.setTextColor(c565(t.muted));
    fb.drawString(L.position == 1 ? "LEAD OVER P2" : "GAP TO LEADER", x, 34);
    fb.drawString("TYRE | STOPS", x + 100, 34);
    fb.drawString("SPEED | GEAR", x, 70);
    fb.drawString("THROTTLE / BRAKE", x + 100, 70);
    fb.setFont(&fonts::DejaVu18);
    fb.setTextColor(c565(t.highlight));
    String gap = "-";
    if (L.position == 1) {
        for (int i = 0; i < L.topCount; i++) if (L.top[i].pos == 2) gap = L.top[i].gap;
    } else if (L.gapToLeader[0]) gap = L.gapToLeader;
    fb.drawString(ascii(gap.c_str()), x, 46);
    fb.setTextColor(0xFFFF);
    fb.drawString((L.compound[0] ? upper(L.compound).substring(0, 4) : String("-")) + " " + L.stops, x + 100, 46);
    int spd = settings.useMph ? (int)lroundf(L.speedKmh * 0.621371f) : L.speedKmh;
    fb.drawString(String(spd) + (settings.useMph ? " mph " : " kmh ") + L.gear, x, 82);
    fb.fillRect(x + 100, 84, 80, 6, c565(0x333333));
    fb.fillRect(x + 100, 84, constrain(L.throttle, 0, 100) * 80 / 100, 6, c565(0x2ECC71));
    fb.fillRect(x + 100, 94, 80, 6, c565(0x333333));
    if (L.braking) fb.fillRect(x + 100, 94, 80, 6, c565(0xE10600));

    fb.drawFastHLine(6, 112, W - 12, c565(t.line));
    fb.setFont(&fonts::DejaVu12);
    int cx = 6;
    for (int i = 0; i < L.topCount; i++) {
        const TimingRow &r = L.top[i];
        const char *tc = liveTeamColour(r.number);
        uint32_t col = (tc && *tc) ? strtoul(tc, nullptr, 16) : 0x888888;
        fb.fillRect(cx, 119, 3, 14, c565(col));
        bool mine = r.pos == L.position;
        fb.setTextColor(mine ? c565(t.highlight) : 0xFFFF);
        String cell = String(r.pos) + " " + liveAcronym(r.number);
        if (r.pos != 1 && r.gap[0]) cell += " " + ascii(r.gap);
        fb.drawString(cell, cx + 6, 119);
        cx += 104;
    }
    fb.setFont(&fonts::DejaVu9);
    fb.setTextColor(c565(t.muted));
    drawWrapped(ascii(L.raceControl), 6, 142, W - 12, 2, 12);
}

static void drawFooter() {
    const int W = fb.width(), H = fb.height();
    fb.fillRect(0, H - 12, W, 12, 0x0000);
    fb.setFont(&fonts::Font0);
    fb.setTextDatum(textdatum_t::bottom_left);
    fb.setTextColor(WiFi.status() == WL_CONNECTED ? 0x07E0 : 0xF800);
    fb.drawString(WiFi.status() == WL_CONNECTED ? "WiFi OK" : "WiFi...", 2, H - 2);
    fb.setTextColor(0x8410);
    String msg;
    { Lock l; msg = ascii(app.otaMessage); }
    // Right end: why the board last restarted (amber if it was a crash or power trouble).
    const uint8_t rr = bootLast().reason;
    const String rst = String("rst:") + bootReasonShort(rr);
    fb.setTextDatum(textdatum_t::bottom_right);
    fb.setTextColor(bootUnexpected(rr) ? c565(0xFFB020) : 0x8410);
    fb.drawString(rst, W - 2, H - 2);
    fb.setTextDatum(textdatum_t::bottom_left);
    fb.setTextColor(0x8410);
    fb.setClipRect(50, H - 12, W - 56 - fb.textWidth(rst), 12);
    fb.drawString(String("v" FW_VERSION) + (settings.replayMode ? "  TEST" : "") + "  " + msg, 50, H - 2);
    fb.clearClipRect();
}

static void drawUpdating(int pct) {
    const int W = fb.width();
    fb.fillScreen(0x0000);
    fb.setTextDatum(textdatum_t::middle_center);
    fb.setFont(&fonts::DejaVu24);
    fb.setTextColor(0xFFFF);
    fb.drawString("Updating...", W / 2, 60);
    fb.drawRect(30, 90, W - 60, 16, 0xFFFF);
    fb.fillRect(32, 92, (W - 64) * pct / 100, 12, c565(0xFF8000));
    fb.setFont(&fonts::DejaVu12);
    fb.drawString("Don't unplug", W / 2, 125);
}

// ---------------------------------------------------------------- serial log

static void logChanges() {
    static uint32_t seenStatus = 0, seenLive = 0, seenOta = 0, seenDrivers = 0;
    Lock l;
    if (app.driversVersion != seenDrivers) {
        seenDrivers = app.driversVersion;
        Serial.printf("[drivers] %d drivers loaded\n", app.driverCount);
    }
    if (app.statusVersion != seenStatus) {
        seenStatus = app.statusVersion;
        const DriverEntry *d = findDriver(settings.driverNumber);
        const StatusData &s = app.status;
        if (d) Serial.printf("[status] %s %s #%d (%s) champ P%d %.0f pts %d wins\n", d->first, d->last, d->number, d->team, d->champPos, d->points, d->wins);
        Serial.printf("[status] last: %s | %s   next: %s  season over: %d\n", s.lastRaceResult, s.lastRaceDetail, s.nextRaceName, s.seasonFinished);
        for (int i = 0; app.news.items && i < app.news.count; i++)
            Serial.printf("[news]   %s (%s)\n", app.news.items[i].title, app.news.items[i].source);
    }
    if (app.liveVersion != seenLive) {
        seenLive = app.liveVersion;
        const LiveData &L = app.live;
        if (L.active)
            Serial.printf("[live] %s lap %d P%d gap %s int %s tyre %s stops %d | %d km/h g%d thr %d brk %d | top: %d %s, %d %s, %d %s | rc: %s\n",
                          L.replay ? "REPLAY" : "LIVE", L.lap, L.position, L.gapToLeader, L.interval, L.compound, L.stops,
                          L.speedKmh, L.gear, L.throttle, L.braking,
                          L.top[0].pos, liveAcronym(L.top[0].number), L.top[1].pos, liveAcronym(L.top[1].number),
                          L.top[2].pos, liveAcronym(L.top[2].number), L.raceControl);
        else Serial.println("[live] no session");
    }
    if (app.otaVersion != seenOta) {
        seenOta = app.otaVersion;
        Serial.printf("[update] %s\n", app.otaMessage);
    }
}

// ---------------------------------------------------------------- setup / loop

void setup() {
    pinMode(PIN_POWER_ON, OUTPUT);
    digitalWrite(PIN_POWER_ON, HIGH);   // panel power (needed when running on battery)
    pinMode(PIN_BTN_LEFT, INPUT_PULLUP);
    pinMode(PIN_BTN_RIGHT, INPUT_PULLUP);
    Serial.begin(115200);
    delay(300);
    Serial.printf("\nF1 Desk Display test build v%s (updates from %s)\n", FW_VERSION, GITHUB_REPO);

    app.lock = xSemaphoreCreateMutex();
    app.otaPercent = -1;
    settings.driverNumber = TEST_DRIVER_NUMBER;
    settings.tzIndex = TEST_TIMEZONE;
    settings.replayMode = TEST_REPLAY;
    settings.useMph = true;
    settings.autoUpdate = true;
    applyTimeZone();
    bootInfoInit();

    lcd.init();
    lcd.setRotation(0);
    if (lcd.width() < lcd.height()) lcd.setRotation(1);   // make sure we're landscape
    lcd.setBrightness(200);
    fb.setPsram(true);
    fb.setColorDepth(16);
    fb.createSprite(lcd.width(), lcd.height());

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    // A build with real credentials saves them to flash; release builds (placeholder
    // credentials) reuse whatever was saved, so a Wi-Fi update never loses the network.
    if (strcmp(TEST_WIFI_SSID, "your-2.4GHz-network") != 0) {
        WiFi.persistent(true);
        WiFi.begin(TEST_WIFI_SSID, TEST_WIFI_PASSWORD);
    } else {
        WiFi.begin();
    }
    startTimeSync();
    netTaskStart();
}

void loop() {
    bootInfoTick();
    // Buttons
    static uint32_t rightDown = 0;
    static bool leftWas = true, rightWas = true, longFired = false;
    bool left = digitalRead(PIN_BTN_LEFT), right = digitalRead(PIN_BTN_RIGHT);
    if (!left && leftWas) { showLive = !showLive; Serial.printf("[button] %s view\n", showLive ? "live" : "status"); }
    if (!right && rightWas) { rightDown = millis(); longFired = false; }
    if (!right && !longFired && millis() - rightDown > 2000) {
        longFired = true;
        app.updateCheckRequested = true;
        Serial.println("[button] checking for updates");
    }
    if (right && !rightWas && !longFired) {
        settings.replayMode = !settings.replayMode;
        app.refreshRequested = true;
        showLive = settings.replayMode;
        Serial.printf("[button] test mode %s\n", settings.replayMode ? "ON" : "OFF");
    }
    leftWas = left;
    rightWas = right;

    static wl_status_t lastWifi = WL_IDLE_STATUS;
    if (WiFi.status() != lastWifi) {
        lastWifi = WiFi.status();
        Serial.printf("[wifi] %s %s\n", lastWifi == WL_CONNECTED ? "connected" : "status", lastWifi == WL_CONNECTED ? WiFi.localIP().toString().c_str() : String(lastWifi).c_str());
    }

    logChanges();

    static uint32_t lastDraw = 0;
    if (millis() - lastDraw < 250) { delay(10); return; }
    lastDraw = millis();

    if (app.otaPercent >= 0) {
        drawUpdating(app.otaPercent);
        fb.pushSprite(0, 0);
        return;
    }

    DriverEntry d{};
    bool haveDriver = false;
    StatusData st;
    LiveData L;
    {
        Lock l;
        const DriverEntry *pd = findDriver(settings.driverNumber);
        if (pd) { d = *pd; haveDriver = true; }
        st = app.status;
        L = app.live;
        g_newsCount = app.news.items ? app.news.count : 0;
        if (g_newsCount) g_topNews = app.news.items[0];
    }
    // A real race starting switches to the live view by itself.
    static bool wasLive = false;
    if (L.active && !L.replay && !wasLive) showLive = true;
    wasLive = L.active && !L.replay;

    const TeamTheme &t = themeFor(haveDriver ? d.teamId : "");
    if (showLive) drawLive(haveDriver ? &d : nullptr, L, t);
    else drawStatus(haveDriver ? &d : nullptr, st, t);
    drawFooter();
    fb.pushSprite(0, 0);
}
