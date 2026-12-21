#pragma once
// Everything the kids can change on the Settings screen, saved in flash (NVS) so it
// survives power-offs and firmware updates. Wi-Fi credentials: see wifiRemember below.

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
    int  radioMode = 1;           // team radio: 0 off, 1 my driver only, 2 every driver
    char cardsSheet[48] = "";     // Google Sheet id of the family's card collections ("" = no Cards screen)
    int  radioVolume = 40;        // 0..100 % (displays with a speaker); modest so a new board is gentle on a weak charger
};

struct TimeZoneOption { const char *label; const char *posix; };
extern const TimeZoneOption TIMEZONES[];
extern const int TIMEZONE_COUNT;

extern Settings settings;

void settingsLoad();
void settingsSave();
void applyTimeZone();
void startTimeSync();   // start NTP for the saved time zone (call once, from setup)

// Our own copy of the Wi-Fi network last joined. The Wi-Fi stack normally remembers it, but on
// the 9" the radio is a separate chip (ESP32-C6) that is reset at every start and forgets it.
void wifiRemember(const char *ssid, const char *pass);
bool wifiRecall(String &ssid, String &pass);
