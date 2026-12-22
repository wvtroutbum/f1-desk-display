#include "settings.h"
#include <Preferences.h>
#include <nvs.h>
#include <time.h>

Settings settings;

const TimeZoneOption TIMEZONES[] = {
    {"US Eastern",        "EST5EDT,M3.2.0,M11.1.0"},
    {"US Central",        "CST6CDT,M3.2.0,M11.1.0"},
    {"US Mountain",       "MST7MDT,M3.2.0,M11.1.0"},
    {"US Arizona",        "MST7"},
    {"US Pacific",        "PST8PDT,M3.2.0,M11.1.0"},
    {"US Alaska",         "AKST9AKDT,M3.2.0,M11.1.0"},
    {"US Hawaii",         "HST10"},
    {"UK",                "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Central Europe",    "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Australia East",    "AEST-10AEDT,M10.1.0,M4.1.0/3"},
};
const int TIMEZONE_COUNT = sizeof(TIMEZONES) / sizeof(TIMEZONES[0]);

static Preferences prefs;

void settingsLoad() {
    prefs.begin("f1disp", true);
    settings.driverNumber = prefs.getInt("driver", 0);
    prefs.getString("owner", settings.ownerName, sizeof(settings.ownerName));
    settings.tzIndex = prefs.getInt("tz", 0);
    settings.useMph = prefs.getBool("mph", true);
    settings.replayMode = prefs.getBool("replay", false);
    settings.autoUpdate = prefs.getBool("autoupd", true);
    settings.brightness = prefs.getInt("bright", 100);
    prefs.getString("of1u", settings.openf1User, sizeof(settings.openf1User));
    prefs.getString("of1p", settings.openf1Pass, sizeof(settings.openf1Pass));
    settings.radioMode = constrain(prefs.getInt("radio", 1), 0, 2);
    settings.radioVolume = constrain(prefs.getInt("radiovol", 40), 0, 100);
    prefs.getString("cards", settings.cardsSheet, sizeof(settings.cardsSheet));
    prefs.end();
#ifdef CARDS_SHEET_SEED
    // A one-off local build can pass the sheet id so nobody types it on the
    // touchscreen. The id itself never goes in the repo.
    if (!settings.cardsSheet[0]) {
        strlcpy(settings.cardsSheet, CARDS_SHEET_SEED, sizeof(settings.cardsSheet));
    }
#endif
    if (settings.tzIndex < 0 || settings.tzIndex >= TIMEZONE_COUNT) settings.tzIndex = 0;
    settings.brightness = constrain(settings.brightness, 10, 100);
}

void settingsSave() {
    prefs.begin("f1disp", false);
    prefs.putInt("driver", settings.driverNumber);
    prefs.putString("owner", settings.ownerName);
    prefs.putInt("tz", settings.tzIndex);
    prefs.putBool("mph", settings.useMph);
    prefs.putBool("replay", settings.replayMode);
    prefs.putBool("autoupd", settings.autoUpdate);
    prefs.putInt("bright", settings.brightness);
    prefs.putString("of1u", settings.openf1User);
    prefs.putString("of1p", settings.openf1Pass);
    prefs.putInt("radio", settings.radioMode);
    prefs.putInt("radiovol", settings.radioVolume);
    prefs.putString("cards", settings.cardsSheet);
    prefs.end();
}

void applyTimeZone() {
    setenv("TZ", TIMEZONES[settings.tzIndex].posix, 1);
    tzset();
}

void startTimeSync() {
    // NTP servers are given as addresses (Google's time.google.com anycast IPs, which Google
    // documents as stable), not hostnames. With hostnames, SNTP keeps a DNS lookup pending, and
    // arduino-esp32 3.3's first hostByName() after getting an IP clears the DNS cache, which runs
    // SNTP's callback from our network task without the lwIP lock: "assert failed:
    // udp_new_ip_type ... Required to lock TCPIP core functionality!". That race hits after a
    // software restart (e.g. installing an update), when the clock is already set so the first
    // HTTPS request goes out at once, and each crash restarts into the same race.
    configTzTime(TIMEZONES[settings.tzIndex].posix, "216.239.35.0", "216.239.35.4", "216.239.35.8");
}

void wifiRemember(const char *ssid, const char *pass) {
    Preferences p;
    p.begin("f1wifi", false);
    if (p.getString("ssid", "") != ssid) p.putString("ssid", ssid);
    if (p.getString("pass", "") != pass) p.putString("pass", pass);
    p.end();
}

bool wifiRecall(String &ssid, String &pass) {
    // A new or wiped board has no "f1wifi" yet. Check quietly first: this runs often before
    // Wi-Fi is set up, and Preferences logs an error every time it can't open the namespace.
    nvs_handle_t h;
    if (nvs_open("f1wifi", NVS_READONLY, &h) != ESP_OK) return false;
    nvs_close(h);
    Preferences p;
    if (!p.begin("f1wifi", true)) return false;
    ssid = p.getString("ssid", "");
    pass = p.getString("pass", "");
    p.end();
    return ssid.length() > 0;
}
