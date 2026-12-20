#pragma once
// The engine (power unit) in each team's car, keyed by Jolpica constructorId, for the engine screen.
// 2026 season: check suppliers, names and limits again each year.
//
// Makers don't publish their own figures, so the numbers on the screen are the limits every maker
// builds to (FIA 2026 power unit regulations) and say so.

#include <string.h>

struct EngineInfo {
    const char *name;      // "Mercedes-AMG F1 M17"
    const char *built;     // where it's made
    const char *usedBy;    // every team racing it
    const char *image;     // assets/engines/<image>-7in.png / -9in.png, fetched over Wi-Fi
    const char *caption;   // what the picture really shows, and its credit (the licences require it)
};

static const int ENGINE_SEASON = 2026;

static const EngineInfo ENGINE_MERCEDES = {
    "Mercedes-AMG F1 M17", "Built in Brixworth, England", "Mercedes, McLaren, Williams, Alpine", "mercedes",
    "Shown: 2019 Mercedes M10 and battery\nPhoto: Steve, CC BY-SA 2.0"};
static const EngineInfo ENGINE_FERRARI = {
    "Ferrari 067/6", "Built in Maranello, Italy", "Ferrari, Haas, Cadillac", "ferrari",
    "Shown: earlier Ferrari 065/6 and battery\nPhoto: 5225C, CC BY-SA 4.0"};
static const EngineInfo ENGINE_HONDA = {
    "Honda RA626H", "Built in Sakura, Japan", "Aston Martin", "honda",
    "Shown: 2021 Honda RA621H and battery\nPhoto: Liauzh, CC BY-SA 4.0"};
static const EngineInfo ENGINE_AUDI = {
    "Audi AFR 26 Hybrid", "Built in Neuburg, Germany", "Audi", "illustration",
    "Illustration of a 2026 power unit,\nnot Audi's actual design"};
static const EngineInfo ENGINE_RED_BULL = {
    "Red Bull Ford DM01", "Built in Milton Keynes, England", "Red Bull, Racing Bulls", "illustration",
    "Illustration of a 2026 power unit,\nnot Red Bull Ford's actual design"};

inline const EngineInfo *engineFor(const char *teamId) {
    static const struct { const char *team; const EngineInfo *engine; } MAP[] = {
        {"mercedes", &ENGINE_MERCEDES}, {"mclaren", &ENGINE_MERCEDES},
        {"williams", &ENGINE_MERCEDES}, {"alpine", &ENGINE_MERCEDES},
        {"ferrari", &ENGINE_FERRARI},   {"haas", &ENGINE_FERRARI},    {"cadillac", &ENGINE_FERRARI},
        {"red_bull", &ENGINE_RED_BULL}, {"rb", &ENGINE_RED_BULL},
        {"aston_martin", &ENGINE_HONDA}, {"audi", &ENGINE_AUDI},
    };
    for (const auto &m : MAP)
        if (teamId && strcmp(m.team, teamId) == 0) return m.engine;
    return nullptr;
}
