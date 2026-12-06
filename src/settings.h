#pragma once
// Everything the kids can change on the Settings screen, saved in flash (NVS) so it
// survives power-offs and firmware updates. Wi-Fi credentials are saved by the Wi-Fi stack itself.

#include <Arduino.h>

struct Settings {
    int  driverNumber = 0;        // 0 = not chosen yet
    char ownerName[24] = "";      // shows as "COURTNEY'S DRIVER"; empty -> "MY DRIVER"
    int  tzIndex = 0;             // index into TIMEZONES
    bool useMph = true;
    bool replayMode = false;      // test mode: replay the most recent race as if it were live
    bool autoUpdate = true;
    int  brightness = 100;        // 10..100 %
    char openf1User[64] = "";     // optional paid OpenF1 account for real-time data
    char openf1Pass[64] = "";
};

struct TimeZoneOption { const char *label; const char *posix; };
extern const TimeZoneOption TIMEZONES[];
extern const int TIMEZONE_COUNT;

extern Settings settings;

void settingsLoad();
void settingsSave();
void applyTimeZone();
void startTimeSync();   // start NTP for the saved time zone (call once, from setup)
