#pragma once
// Track facts for the race details screen, keyed by Jolpica circuitId.
// Lap records are race-lap records as of the end of the 2025 season ("" = none known).

struct CircuitFacts {
    const char *id;
    float lengthKm;
    int laps;
    int turns;
    int firstGp;
    const char *lapRecord;   // "1:19.813"
    const char *recordBy;    // "Charles Leclerc, 2024"
};

static const CircuitFacts CIRCUIT_FACTS[] = {
    {"albert_park",   5.278f, 58, 14, 1996, "1:19.813", "Charles Leclerc, 2024"},
    {"shanghai",      5.451f, 56, 16, 2004, "1:32.238", "Michael Schumacher, 2004"},
    {"suzuka",        5.807f, 53, 18, 1987, "1:30.965", "Kimi Antonelli, 2025"},
    {"bahrain",       5.412f, 57, 15, 2004, "1:31.447", "Pedro de la Rosa, 2005"},
    {"jeddah",        6.174f, 50, 27, 2021, "1:30.734", "Lewis Hamilton, 2021"},
    {"miami",         5.412f, 57, 19, 2022, "1:29.708", "Max Verstappen, 2023"},
    {"imola",         4.909f, 63, 19, 1980, "1:15.484", "Lewis Hamilton, 2020"},
    {"villeneuve",    4.361f, 70, 14, 1978, "1:13.078", "Valtteri Bottas, 2019"},
    {"monaco",        3.337f, 78, 19, 1950, "1:12.909", "Lewis Hamilton, 2021"},
    {"catalunya",     4.657f, 66, 14, 1991, "1:15.743", "Oscar Piastri, 2025"},
    {"red_bull_ring", 4.318f, 71, 10, 1970, "1:05.619", "Carlos Sainz, 2020"},
    {"silverstone",   5.891f, 52, 18, 1950, "1:27.097", "Max Verstappen, 2020"},
    {"spa",           7.004f, 44, 19, 1950, "1:44.701", "Sergio Perez, 2024"},
    {"hungaroring",   4.381f, 70, 14, 1986, "1:16.627", "Lewis Hamilton, 2020"},
    {"zandvoort",     4.259f, 72, 14, 1952, "1:11.097", "Lewis Hamilton, 2021"},
    {"monza",         5.793f, 53, 11, 1950, "1:20.901", "Lando Norris, 2025"},
    {"madring",       5.474f, 57, 22, 2026, "", ""},
    {"baku",          6.003f, 51, 20, 2016, "1:43.009", "Charles Leclerc, 2019"},
    {"sepang",        5.543f, 56, 15, 1999, "1:34.223", "Juan Pablo Montoya, 2004"},
    {"marina_bay",    4.940f, 62, 19, 2008, "1:34.486", "Daniel Ricciardo, 2024"},
    {"americas",      5.513f, 56, 20, 2012, "1:36.169", "Charles Leclerc, 2019"},
    {"rodriguez",     4.304f, 71, 17, 1963, "1:17.774", "Valtteri Bottas, 2021"},
    {"interlagos",    4.309f, 71, 15, 1973, "1:10.540", "Valtteri Bottas, 2018"},
    {"vegas",         6.201f, 50, 17, 2023, "1:34.876", "Lando Norris, 2024"},
    {"losail",        5.419f, 57, 16, 2021, "1:22.384", "Lando Norris, 2024"},
    {"yas_marina",    5.281f, 58, 16, 2009, "1:25.637", "Kevin Magnussen, 2024"},
};

static inline const CircuitFacts *circuitFacts(const char *id) {
    for (const auto &c : CIRCUIT_FACTS)
        if (strcmp(c.id, id) == 0) return &c;
    return nullptr;
}
