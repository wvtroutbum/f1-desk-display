# F1 Desk Display

A 7" touchscreen desk display that follows one Formula 1 driver: championship position, last
result, headlines and the next race between races, and live timing during races. Colours follow
the driver's team. Built for the **Elecrow CrowPanel 7.0" ESP32-S3 HMI** (800×480, capacitive
touch, V3.0 board), with a 9" version for the **CrowPanel Advance 9.0" ESP32-P4** on the way.

**Want to help?** Start with the [starter guide](docs/STARTER_GUIDE.md), then
[how we work](CONTRIBUTING.md) and [how the firmware works](docs/ARCHITECTURE.md).
Colton: your Racing Line Lab plan is in [docs/RACING_LINE_LAB_WATCH_MODE.md](docs/RACING_LINE_LAB_WATCH_MODE.md).

## What's on the screen

| Screen | Shows | How to get there |
| --- | --- | --- |
| Status | Car number, name, team; last race result; championship position and points; Headlines about your driver and team (scroll, tap one for the story and a QR code); next race | Default |
| Race details | Track facts, the weekend schedule in your time zone, your driver's history at the track | Tap Next Race |
| Engine | The power unit in your driver's car: picture, maker, which teams race it, power split and key figures | Tap the car, or Engine |
| Cards | Each collector's Topps F1 cards from the family's Google Sheet: count, paid, worth now, most valuable first | Tap the Cards bar (after adding the sheet in Settings) |
| Live | Position, gap, tyre and stops, speed and gear, throttle/brake, top-3 timing, race-control messages | Opens on its own when a race starts; tap the status screen while one is running |
| Track map | Every car moving around the circuit, with the running order | Live screen → Map |
| Mini-sectors | Every driver's lap as a strip of timing segments that light up yellow, green (personal best) or purple (fastest) as they pass | Live screen → Sectors |
| Settings | Driver, name on screen, time zone, mph/km/h, brightness, Wi-Fi, test mode, live-timing account, updates | Hold the screen about half a second |
| Wi-Fi setup | Nearby 2.4 GHz networks + on-screen keyboard | First boot, lost network, or Settings → Wi-Fi |

## Data sources

- **Jolpica** (`api.jolpi.ca`) — standings, results, calendar. Free, no key.
- **OpenF1** (`api.openf1.org`) — live timing. Past sessions are free; real-time data during a
  session needs OpenF1's paid plan. Enter that account under Settings → Live timing account.
- **RSS** — formula1.com and Autosport headlines; betting and odds stories are skipped.

**Test mode** (Settings) replays the last 15 minutes of the most recent race through the live
screen as if it were happening now — free, and the easiest way to check everything works.

**Team radio.** F1 publishes a selection of drivers' radio clips during each race. The 9" plays
them through its speaker (Settings → Team radio, Radio volume, Test); the 7" shows a banner only,
because its speaker pins are shared with the screen.

**Power.** Run the 9" from a 5 V charger rated 2 A or more. A shared USB hub port can't supply the
screen plus the speaker at high volume: the voltage dips and the display restarts (Settings → Last
restart shows "Power dip (brownout)").

## First-time flashing (USB)

1. Install [PlatformIO](https://platformio.org/install/cli) (or the VS Code extension).
2. Plug the board in with USB-C.
3. `pio run -e crowpanel7 -t upload`

Or flash a release's `firmware-full-usb.bin` at address `0x0` with any ESP32 flasher
(e.g. `esptool.py write_flash 0x0 firmware-full-usb.bin`).

After that, updates arrive over Wi-Fi.

## Updates over Wi-Fi

The boards check `https://github.com/<repo>/releases/latest/download/manifest.json`.
They install new versions automatically between 2 and 5 am local time (if "Install updates
automatically" is on), or right away from Settings → Software update → Check now.

To ship an update:

```sh
git tag v1.0.1
git push origin v1.0.1
```

GitHub Actions (`.github/workflows/release.yml`) builds the firmware and publishes a release
with firmware and a manifest for each board type (`manifest.json` for the 7" CrowPanel,
`manifest-9in.json` / `manifest-9in-v1.json` for the 9" with a v3 / early v1.x P4 chip,
`manifest-tdisplay.json` for the test board), so a board only ever installs firmware built for it. The repo must be **public**
so the boards can download releases without a password. The repo name is baked into each build
automatically by CI; for local builds set `custom_github_repo` in `platformio.ini`.

## Test board: LilyGO T-Display-S3

Runs the same data, replay and update code with a small 320×170 readout and a detailed log over
USB — handy before the CrowPanels arrive (the T-Display-S3 from HackerBox 0085 works).

1. Copy `include/test_config.example.h` to `include/test_config.h` and fill in your 2.4 GHz
   Wi-Fi, driver number and time zone. (That file is git-ignored.)
2. Plug in the board, then `pio run -e tdisplay-test -t upload`
3. Watch the log: `pio device monitor -e tdisplay-test`

Buttons: left (BOOT) switches Status / Live view; right toggles test mode (replay the last race);
hold right for 2 s to check for updates now. The board saves its Wi-Fi the first time, so later
over-the-air updates keep working.

## Project layout

| Path | What |
| --- | --- |
| `src/crowpanel/` | CrowPanel entry point and all screens (LVGL 9) |
| `src/tdisplay/` | T-Display-S3 test board entry point |
| `src/f1data.cpp` | Network task: Jolpica, RSS, OpenF1 live + replay |
| `src/ota.cpp` | GitHub-release updates |
| `src/settings.cpp` | Saved settings (NVS) and time zones |
| `src/teams.h` | Team colour themes — edit freely |
| `src/crowpanel/fonts/` | Titillium Web, converted with `lv_font_conv` (SIL Open Font License) |
| `src/crowpanel/board_s3.cpp`, `board_p4.cpp`, `include/board.h` | Display and touch for the 7" and 9" boards |
| `patches/`, `scripts/patch_lovyangfx.py` | 7" display driver fixes from Elecrow's V3.0 PlatformIO example |
| `docs/` | Architecture and starter guides |
| `partitions_ota.csv` | Two 1.9 MB app slots so updates can be installed safely |

## Notes

- Wi-Fi is 2.4 GHz only (ESP32-S3).
- Touch setup is for V3.0 boards (GT911 reset through the PCA9557 expander). Older V1/V2 boards
  need Elecrow's V1/V2 touch code instead.
- The screen may flicker while an update is being written; it restarts by itself when done.
