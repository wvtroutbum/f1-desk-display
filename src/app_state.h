#pragma once
// Shared state between the network task (core 0) and the UI loop (core 1).
// The network task fills these structs under the lock; the UI copies them out and redraws
// whenever the matching version counter changes. LVGL is only ever touched from the UI loop.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

constexpr int MAX_DRIVERS = 30;
constexpr int MAX_HEADLINES = 12;

struct DriverEntry {
    char id[32];          // Jolpica driverId, e.g. "piastri"
    int  number;          // car number, e.g. 81
    char code[4];         // "PIA"
    char first[24];
    char last[32];
    char team[40];        // "McLaren"
    char teamId[24];      // "mclaren"
    char country[24];     // nationality, e.g. "Australian"
    int  champPos;        // championship position (0 = unknown)
    float points;
    int  wins;
};

struct Headline {
    char title[160];
    char source[24];
    time_t published;     // 0 if the feed has no date
    char link[400];       // article URL ("" if too long to keep)
    char summary[320];    // plain-text teaser, "" if the feed has none
};

// Headlines live in PSRAM (12 x ~900 bytes) and are read under the lock, not copied whole.
struct NewsData {
    Headline *items;      // MAX_HEADLINES entries, allocated by netTaskStart()
    int count;
};

struct StatusData {
    bool  valid;
    char  lastRaceName[48];
    char  lastRaceResult[8];   // "P2", "DNF"
    char  lastRaceDetail[48];  // "+1.672s", "from P4", "Winner"
    bool  lastRaceWin;
    time_t lastRaceTime;
    bool  seasonFinished;
    char  nextRaceName[48];
    time_t nextRaceTime;       // 0 if unknown
    time_t updatedAt;
};

// The race behind the "Next race" card: weekend schedule plus the chosen driver's record there.
// When next season's calendar isn't published yet it holds the race just run (past = true).
constexpr int MAX_SESSIONS = 6;
constexpr int MAX_HISTORY = 8;

struct RaceSession {
    char name[16];        // "Practice 1", "Sprint", "Race"
    time_t when;
};

struct HistoryRow {
    int  season;
    int  grid;            // 0 = pit lane
    char result[6];       // "P2", "DNF", "DSQ"
    char team[24];
};

struct RaceInfo {
    bool valid;
    bool past;
    int  season;
    int  round;
    char name[48];        // "Abu Dhabi Grand Prix"
    char circuitId[24];   // Jolpica id, e.g. "yas_marina"
    char circuitName[48];
    char locality[32];
    char country[24];
    RaceSession sessions[MAX_SESSIONS];
    int  sessionCount;

    bool historyValid;
    char historyKey[64];  // driverId/circuitId the history below belongs to
    int  starts, wins, podiums, bestFinish;   // bestFinish 0 = never classified
    HistoryRow rows[MAX_HISTORY];             // newest first
    int  rowCount;
};

struct TimingRow {
    int  pos;
    int  number;
    char gap[16];
};

struct LiveData {
    bool  active;        // a live (or replayed) race session is running
    bool  replay;        // true when showing a past session in test mode
    char  sessionName[48];
    int   lap;
    int   position;
    char  gapToLeader[16];
    char  interval[16];
    char  compound[12];
    int   stops;
    int   speedKmh;
    int   gear;
    int   throttle;
    bool  braking;
    TimingRow top[3];
    int   topCount;
    char  raceControl[160];
};

struct AppState {
    SemaphoreHandle_t lock;
    DriverEntry drivers[MAX_DRIVERS];
    int driverCount;
    uint32_t driversVersion;

    StatusData status;
    uint32_t statusVersion;

    NewsData news;
    uint32_t newsVersion;

    LiveData live;
    uint32_t liveVersion;

    RaceInfo race;
    uint32_t raceVersion;

    // Update progress, written by the OTA code, read by the UI.
    volatile int otaPercent;     // -1 idle, 0..100 while flashing
    char otaMessage[96];
    uint32_t otaVersion;

    volatile bool refreshRequested;   // settings changed: refetch everything now
    volatile bool updateCheckRequested;
};

extern AppState app;

struct Lock {
    Lock() { xSemaphoreTake(app.lock, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(app.lock); }
};

// Find a driver by car number in app.drivers (call with the lock held). Returns nullptr if unknown.
const DriverEntry *findDriver(int number);
