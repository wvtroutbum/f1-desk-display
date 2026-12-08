#pragma once
// Screen colours per team, keyed by Jolpica constructorId. Tweak freely — these only
// change how the display looks. Unknown teams fall back to a neutral grey theme.

#include <Arduino.h>
#include <string.h>

struct TeamTheme {
    const char *id;
    uint32_t bg;         // screen background
    uint32_t panel;      // driver panel on the left
    uint32_t panelText;  // text on the driver panel
    uint32_t accent;     // stripes, borders, number
    uint32_t highlight;  // result values, "LATEST" label
    uint32_t card;       // cards and rows on the dark side
    uint32_t muted;      // small grey labels
    uint32_t line;       // divider lines
    bool solidPanel;     // true: panel IS the team colour (McLaren style)
};

static const TeamTheme TEAM_THEMES[] = {
    // id             bg        panel     panelTxt  accent    highlight card      muted     line      solid
    {"mclaren",      0x111111, 0xFF8000, 0x111111, 0xFF8000, 0xFF8000, 0x1C1C1C, 0xA8A8A8, 0x2C2C2C, true},
    {"red_bull",     0x0A1124, 0x12234A, 0xFFFFFF, 0xE8112D, 0xFFC906, 0x12234A, 0xA9B4CF, 0x23315A, false},
    {"ferrari",      0x140404, 0xDC0000, 0xFFFFFF, 0xFFEB00, 0xFFEB00, 0x241010, 0xC9A9A9, 0x3A1C1C, true},
    {"mercedes",     0x0B0F10, 0x1A2224, 0xFFFFFF, 0x27F4D2, 0x27F4D2, 0x1A2224, 0xA6B4B6, 0x2A3436, false},
    {"aston_martin", 0x07150F, 0x0B3B2A, 0xFFFFFF, 0xCEDC00, 0xCEDC00, 0x0F2A1F, 0xA7BFB3, 0x1E3D30, false},
    {"alpine",       0x070F1A, 0x0B2A4A, 0xFFFFFF, 0xFF87BC, 0x00A1E8, 0x0F2238, 0xA5B6C9, 0x1E3550, false},
    {"williams",     0x050C1C, 0x0A1F44, 0xFFFFFF, 0x64C4FF, 0x64C4FF, 0x0D1B36, 0xA3B3CC, 0x1C2D4D, false},
    {"rb",           0x0B0E1C, 0x1B2550, 0xFFFFFF, 0xFFFFFF, 0x6692FF, 0x161E3E, 0xA9B1CF, 0x262F55, false},
    {"audi",         0x0E0E0E, 0x1E1E1E, 0xFFFFFF, 0xF50537, 0xF50537, 0x1C1C1C, 0xA8A8A8, 0x2C2C2C, false},
    {"sauber",       0x0E0E0E, 0x1E1E1E, 0xFFFFFF, 0x52E252, 0x52E252, 0x1C1C1C, 0xA8A8A8, 0x2C2C2C, false},
    {"haas",         0x0E0E0E, 0xDADDE0, 0x111111, 0xE10600, 0xE10600, 0x1C1C1C, 0xA8A8A8, 0x2C2C2C, true},
    {"cadillac",     0x0A0A0A, 0x1A1A1A, 0xFFFFFF, 0xC9A227, 0xC9A227, 0x1C1C1C, 0xA8A8A8, 0x2C2C2C, false},
};

static const TeamTheme DEFAULT_THEME =
    {"", 0x111111, 0x1E1E1E, 0xFFFFFF, 0xE10600, 0xE10600, 0x1C1C1C, 0xA8A8A8, 0x2C2C2C, false};

inline const TeamTheme &themeFor(const char *teamId) {
    for (const auto &t : TEAM_THEMES)
        if (teamId && strcmp(t.id, teamId) == 0) return t;
    return DEFAULT_THEME;
}

// Short colour used for a team's stripe in the timing list.
inline uint32_t teamStripe(const char *teamId) {
    const TeamTheme &t = themeFor(teamId);
    return t.solidPanel ? t.panel : t.accent;
}

// How headlines usually name each team (Jolpica's full names like "Haas F1 Team" or
// "RB F1 Team" rarely appear in titles). First entry is used in the news search.
struct TeamNewsNames { const char *id; const char *names[3]; };
static const TeamNewsNames TEAM_NEWS_NAMES[] = {
    {"mclaren", {"McLaren"}},
    {"red_bull", {"Red Bull"}},
    {"ferrari", {"Ferrari"}},
    {"mercedes", {"Mercedes"}},
    {"aston_martin", {"Aston Martin"}},
    {"alpine", {"Alpine"}},
    {"williams", {"Williams"}},
    {"rb", {"Racing Bulls", "VCARB", "RB F1"}},
    {"audi", {"Audi"}},
    {"sauber", {"Sauber", "Kick Sauber"}},
    {"haas", {"Haas"}},
    {"cadillac", {"Cadillac"}},
};

inline const TeamNewsNames *teamNewsNames(const char *teamId) {
    for (const auto &t : TEAM_NEWS_NAMES)
        if (teamId && strcmp(t.id, teamId) == 0) return &t;
    return nullptr;
}
