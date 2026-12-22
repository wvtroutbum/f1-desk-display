# How the F1 Desk Display works

This is the map of the firmware: where data comes from, how it reaches the screen, and which
file does what. Read it before your first change; come back to it when you get lost.

## The big picture

```
  Internet                    ESP32 chip, core 0              ESP32 chip, core 1
  ─────────                   ──────────────────              ──────────────────
  Jolpica API  ─┐
  RSS feeds    ─┼──HTTPS──>   network task (f1data.cpp)        UI loop (crowpanel/main.cpp)
  OpenF1 API   ─┘             fetches, parses, trims           every ~5 ms:
                                     │                           uiTick()  pulls new data
  GitHub       ──HTTPS──>     otaTick() (ota.cpp)                lv_timer_handler()  draws
  Releases                    checks for new firmware                      │
                                     │                                     ▼
                                     ▼                               board_*.cpp
                              app  (app_state.h)  ── copied out ──>  display + touch
                              shared, behind a lock    by version
```

Two things run at the same time on two processor cores:

- **The network task** (core 0, `netTask()` in `src/f1data.cpp`) loops forever: fetch drivers
  and standings every 10 minutes, the last race result every 10, the calendar hourly, news every
  15, and live timing every 10 seconds while a session is running. When anything fails it
  retries sooner (1–2 minutes). It also runs the update check.
- **The UI loop** (core 1, `loop()` in `src/crowpanel/main.cpp`) handles touch and drawing.

They never call each other. They meet in one shared struct, `app` (`src/app_state.h`):

1. The network task takes the lock, writes new data into `app.status`, `app.news`, `app.race`
   and so on, and bumps the matching counter (`statusVersion`, `newsVersion`, `raceVersion`…).
2. The UI loop notices a counter changed, takes the lock, copies the data out, releases the
   lock, and rebuilds that part of the screen.

This "write under a lock, bump a version, reader copies" pattern is the most important idea in
the code. It keeps slow network calls from ever freezing the screen, and it is why the graphics
library (LVGL) is only ever touched from the UI loop. **If you add a new kind of data, follow the
same pattern**: a struct in `app_state.h`, a version counter, a fetch function in `f1data.cpp`,
and a redraw in `ui.cpp` when the version changes.

## Data sources

| Source | What we get | Where in the code |
|---|---|---|
| Jolpica (`api.jolpi.ca/ergast/f1`) | Drivers, standings, results, calendar, a driver's history at a track | `fetchDrivers`, `fetchStandings`, `fetchLastRace`, `fetchSchedule`, `fetchHistory` |
| RSS (formula1.com, Autosport) | Headlines, filtered for your driver and team | `fetchNews` |
| OpenF1 (`api.openf1.org`) | Live timing: positions, gaps, tyres, car data, race control | `checkSession`, `liveTick` |
| OpenF1 car locations | The track map: circuit outline (one car's clean lap) and where every car is | `fetchOutline`, `mapTopUp` |
| OpenF1 laps (segments) | Mini-sectors: each segment's colour and the sector times, per car per lap | `sectorsTopUp` |
| This repo (`assets/engines`) | Engine pictures | `engineImageLoad` |
| Google Sheets CSV export (`/gviz/tq?tqx=out:csv`) | Card collections, one tab per collector; the sheet is shared "anyone with the link" | `cardsFetch` |
| GitHub Releases | New firmware | `src/ota.cpp` |

Every request is HTTPS and checks the server's certificate (`src/net.cpp`). JSON is parsed with
ArduinoJson using a **filter**, so only the fields we need are kept. A season's calendar is
large, the chip's memory is not.

**Replay ("test mode")** replays the last 15 minutes of the most recent race through the live
screen, using OpenF1's free historical data. It is the easiest way to test the live screen when
no race is on. Look for `g_replay` in `f1data.cpp`.

**The track map** needs far more data than anything else (about 110 KB of JSON per 10 seconds), so
it is fetched only while the map is open, compressed, and read as a stream. `mapTopUp()` keeps
up to 40 seconds of positions buffered in a replay; a live race can't be fetched ahead, so its map
runs 25 seconds behind. The UI works out where each car is ten times a second from that buffer.

**Mini-sectors** share the map's clock. OpenF1 gives each lap's segment colours and its three sector
times but not where each segment ends, so the UI spreads a sector's segments evenly over its time
and lights each one when the shown time passes it.

**Sharing OpenF1's limit.** Free OpenF1 allows 30 requests a minute per *internet connection*, so
several displays in one home share it. Each display broadcasts a small UDP "hello" on the local
network every 5 s (port 47311, never leaves the home network) saying whether it is using OpenF1
right now. Every display divides 26 requests a minute by the number of busy displays it can hear
(`peers.cpp`, `openf1Throttle`). A newly connected display listens for 7 s before its first request,
and any "too many requests" answer pauses that display for 20 s.

## Files

| File | What it does |
|---|---|
| `src/app_state.h` | The shared data structs and the lock. Start here. |
| `src/f1data.cpp` | The network task and every data fetch. |
| `src/net.cpp`, `src/net.h` | HTTPS helpers: get JSON, stream RSS, certificate checking. |
| `src/ota.cpp` | Over-the-air updates from GitHub Releases. |
| `src/settings.cpp` | Saved settings (driver, name, time zone, units…) in flash. Survives updates. |
| `src/teams.h` | Team colour themes. A good place for a first change. |
| `src/engines.h` | Which engine each team races, for the engine screen. Update it each season. |
| `src/cards.h`, `src/cards_csv.cpp`, `src/crowpanel/cards_fetch.cpp` | Card collection sheet: CSV reading and download. The sheet id is a setting, never in the repo. |
| `src/circuits.h` | Track facts (length, laps, turns, lap record) for the race details screen. |
| `src/timeutil.h` | Date and time helpers. |
| `src/bootinfo.cpp` | Remembers why the display last restarted (crash, power, update). |
| `src/tls_psram.cpp` | Moves encryption working memory to the big external RAM (see "Memory"). |
| `src/crowpanel/main.cpp` | `setup()` and `loop()` for the touchscreens. Wi-Fi start-up. |
| `src/crowpanel/ui.cpp` | Every screen: status, news, story, race details, live, settings, Wi-Fi setup, keyboard. |
| `src/crowpanel/board_s3.cpp` | 7" hardware: display, touch, backlight. |
| `src/crowpanel/board_p4.cpp` | 9" hardware: the same functions for a different chip. |
| `src/crowpanel/touch_watchdog.h` | Resets the touch chip if it stops answering. |
| `src/crowpanel/fonts*/` | Titillium Web font, pre-converted to bitmaps at fixed sizes. |
| `src/tdisplay/main.cpp` | The small T-Display test board: same data code, tiny screen, detailed log. |
| `include/board.h` | The interface every touchscreen board implements. |
| `platformio.ini` | Build settings for each board ("environment"). |
| `.github/workflows/` | `build.yml` compiles every board on each push; `release.yml` publishes releases. |

## One app, three boards

| Environment | Board | Chip | Screen |
|---|---|---|---|
| `crowpanel7` | Elecrow CrowPanel 7.0" | ESP32-S3 | 800×480 |
| `crowpanel9` / `crowpanel9-v1` | Elecrow CrowPanel Advance 9.0" | ESP32-P4 (Wi-Fi via a separate ESP32-C6) | 1024×600 |
| `tdisplay-test` | LilyGO T-Display-S3 | ESP32-S3 | 320×170, no touch |

The screens in `ui.cpp` are written once. Hardware differences live behind the six functions
in `include/board.h` (`boardInit`, `boardTouch`, `boardBacklight`…), implemented once per board.
Layout scales with the `SX()`/`SY()` helpers and `UI_LARGE`, which picks bigger fonts on the 9".

**When you change a screen, check it on both the 7" and the 9"**: text that fits at 800 pixels
can wrap or clip at 1024 with a different font, and the other way round.

## Memory: the constraint that shapes everything

The 7" chip has about 320 KB of fast internal RAM and 8 MB of slower external RAM (PSRAM).
Wi-Fi, encryption and the screen driver all need internal RAM, and running out crashes the
display, often minutes later and somewhere unrelated. Rules of thumb:

- Big buffers (news list, race info, parsed JSON) go in PSRAM: `heap_caps_calloc(..., MALLOC_CAP_SPIRAM)`.
- Fixed-size `char` arrays instead of `String` in shared structs: no surprise allocations.
- Filter JSON before parsing it.
- The serial log prints free internal memory every 5 minutes. Watch it after a change.

The 9" (ESP32-P4) has 768 KB internal and 32 MB PSRAM, so it is more forgiving, but code must
still fit the 7".

## Building, flashing, logs

```sh
pio run -e crowpanel7                # build
pio run -e crowpanel7 -t upload      # build and flash over USB
pio device monitor -e crowpanel7     # serial log (Ctrl+C to quit)
```

Lines in the log are tagged by area: `[race]`, `[news]`, `[live]`, `[touch]`, `[wifi]`, `[update]`, `[mem]`… Search for
the tag in the code to find what printed it.

A build from your computer is version `0.0.0-dev`. Dev builds never update themselves overnight,
so they stay on the display until you flash something else (Settings → Software update → Check
now still installs the latest release if you want to go back).

## Releases

1. Changes merge into `main` through pull requests.
2. Someone tags a version: `git tag v1.1.0 && git push origin v1.1.0`.
3. `release.yml` builds the firmware and publishes a GitHub release with a firmware file and a
   manifest per board.
4. Every display checks for that manifest and installs the update between 2 and 5 am.

A release goes to every display at once, so only tag what has been tested on real hardware.
