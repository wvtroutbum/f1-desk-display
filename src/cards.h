#pragma once
// Trading card collections, read from a Google Sheet the family keeps up to date.
//
// The sheet has a "Summary" tab whose first column lists the collectors (one tab each, named the
// same), and one row per card on each collector's tab. Column headers are matched by name, so
// columns can be moved or added. The sheet must be shared as "Anyone with the link: Viewer";
// the display reads it through Google's CSV export, without signing in.
//
// The network task fills `cards` under the lock (app_state.h); the UI reads it under the lock.

#include <stdint.h>
#include <stddef.h>
#include <time.h>

constexpr int MAX_COLLECTORS = 6;
constexpr int MAX_CARDS = 500;   // per collector

struct CardRow {
    char  year[6];
    char  product[24];
    char  number[12];      // "HC-4", "45"
    char  driver[32];
    char  team[20];        // "Mercedes", matches the sheet's drop-down
    char  category[32];    // "Helmet Collection"
    char  parallel[24];    // "Base", "Gold Refractor"
    char  grade[12];       // "Raw", "PSA 10"
    int   qty;
    float paid;            // $ each, 0 = not entered
    float value;           // $ each, 0 = not entered
    char  valueDate[12];   // as typed, e.g. "2026-12-21"
};

struct Collector {
    char name[24];
    CardRow *rows;         // MAX_CARDS entries in PSRAM, allocated with the first download
    int count;             // rows that hold a card
    int cards;             // sum of qty
    float paid, value;     // sums of qty x each
};

struct CardsData {
    Collector who[MAX_COLLECTORS];
    int collectors;
    time_t updatedAt;      // last good download (0 = never)
    char error[64];        // why the last download failed, "" if it worked
    uint32_t version;      // bumped on every change
};

extern CardsData cards;

// Pulls the sheet id out of whatever was typed: a full docs.google.com link or the bare id.
// Returns false if it doesn't look like one.
bool cardsSheetId(const char *typed, char *out, size_t n);

// Parses one tab's CSV into rows (header row first). Returns the number of rows kept.
// Pure C++ with no Arduino calls, so it can be tested on a computer.
int cardsParseCsv(const char *csv, size_t len, CardRow *rows, int maxRows);

// Reads names from the Summary tab's CSV: the first column, below the header, up to "Total".
int cardsParseCollectors(const char *csv, size_t len, char names[][24], int maxNames);

// Network task: download every collector's tab. Returns true when all of it arrived.
bool cardsFetch(const char *sheetSetting);
