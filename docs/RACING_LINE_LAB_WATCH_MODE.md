# Racing Line Lab on the display: watch mode

A starter plan for Colton. Your game, [Racing Line Lab](https://cgelet.github.io/racing-line-lab/)
([repo](https://github.com/cgelet/racing-line-lab)), stays where it is: you still plan laps on your
phone or laptop. Watch mode adds a screen to the desk display that draws a track and replays a lap
on it, using the same physics as your game. Editing lines on the display can come later.

This is a plan, not a spec. Change anything that turns out wrong once you're in the code.

## Why it ports well

- **`src/core.js` has no DOM.** It's plain math: spline lines, the friction-circle model,
  `simulate`, `race` and `dailyTrack`. That carries over to C++ almost line for line.
- **Fixed step, few cars.** `DT = 1/120 s` and at most four cars. The display's ESP32-P4 has plenty
  of speed and 32 MB of memory for that.
- **You already planned for identical numbers.** `DM` (your deterministic sin/cos/exp/hypot) and
  `sq` instead of `**` are exactly what makes a port give the same lap times as a browser.
- **Your tests are the answer key.** Run a lap in Node, run it in C++, compare the times.

## What's different on the display

| In the browser | On the display |
| --- | --- |
| JavaScript | C++ (Arduino on an ESP32-P4), built with PlatformIO |
| Canvas, DOM, CSS | [LVGL 9.1](https://docs.lvgl.io/9.1/): a canvas widget, labels, buttons |
| Mouse, pinch-zoom | One 1024×600 touchscreen; watch mode needs only taps |
| `localStorage` | `Preferences` (small saved settings), see `src/settings.cpp` |
| `fetch` | `httpGetStream` in `src/net.*` (HTTPS works) |
| JS numbers are doubles | Use `double` everywhere in the port. The P4's hardware float unit is single precision, so doubles run in software: slower, but four cars at 120 Hz is still easy, and only doubles match your browser results. |

## Read first (about an hour)

1. [Starter guide](STARTER_GUIDE.md), stages 1, 2 and 5: GitHub, the code layout, and building and
   flashing the display yourself.
2. [How the firmware works](ARCHITECTURE.md): the two cores. The network task runs on one, the
   screen on the other, and only the screen task touches LVGL.
3. `src/crowpanel/ui.cpp`, `openEngine()`: the newest screen. It's a good small example of opening
   a screen, drawing on it and going back.
4. `src/cards_csv.cpp`: an example of logic with no Arduino calls, so it also builds and runs on a
   Mac for testing. Your physics should work the same way.

## Milestones

Each milestone is something you can see working. Do them in order: each one checks the last.

### 1. The physics in C++, tested on the Mac

- Make `src/rll/` with `rll_core.h` and `rll_core.cpp`: a port of `core.js` with no Arduino or LVGL
  calls. Start with `DM`, the tracks, `buildLine` and `simulate`. Leave `race` and the AI for later.
- Write a small Node script in your repo that prints the pro-line lap time and sector splits for
  every built-in track, car and downforce setting. Save its output as a "golden" file.
- Build the C++ on the Mac with `g++` and check that it prints the same numbers.
- **Done when:** every lap time matches to the millisecond. If one is off, compare the two step by
  step: print `s`, `v` and `d` every 120 steps in both and find where they first differ.

### 2. Draw a track

- Add a "Racing Line Lab" button to the display, somewhere that suits it (the Settings screen is
  fine to start), which opens a new screen.
- Draw one built-in track (Ardena) on an LVGL canvas: the tarmac from the centerline and width, the
  start line, and the sector boundaries. Scale it to fit 1024×600.
- **Done when:** it looks like the Whole-track camera in your game.

### 3. Watch the pro lap

- Run `simulate` on the track's pro line with the GT3 on medium downforce, recording position,
  heading and speed (your `record` option).
- Play the recording back in real time: a dot or small car moving round, speed and lap time on
  screen, and each sector turning green, yellow or purple as it's passed. Use an LVGL timer for
  playback, not a loop that blocks.
- **Done when:** the replay's lap time matches your game's time for the same line.

### 4. Daily track

- Port `dailyTrack` and its seeded random numbers. The daily number comes from the date, which the
  display already knows (it sets its clock from the internet).
- Pro lines for the daily: start with a copy of `src/daily-pro.js`'s data in the firmware. Running
  `optimizeLine` on the display (thousands of laps) would take a while, so leave that for later.
- **Done when:** the display's Daily #n has the same shape as your game's on the same day.

### 5. Your own lap on the display

The display needs your plan, not just the pro line. A challenge code (`RLL1-…`) already carries
everything (handles, markers, car, downforce), so it's the natural thing to send. Typing one on the
display is painful, so pick a way to get it there:

- **Easiest:** a "Send to display" button in your game puts the code somewhere public and simple,
  and the display downloads it. For example, a row in your Supabase project keyed by player name,
  or a tab in a Google Sheet. (The card screen already downloads a Google Sheet; see
  `src/crowpanel/cards_fetch.cpp`.)
- **No server:** your game shows the code as a QR code and you type it in. It works, but it's slow.

- **Done when:** you make a lap on your phone, and the display replays it with the same time.

### 6. Race replay (stretch)

- Port `race` and the AI, then replay a race with three AI cars: the running order, gaps,
  slipstream and passes.
- Show your ghost against the pro line, or against a friend's challenge code.

## Rules of the road in this repo

- The 9" display comes first. The 7" has little flash left, so leave watch mode off it
  (`#if UI_LARGE`).
- Only the screen task touches LVGL. Anything that downloads runs in the network task and hands
  data over under `Lock`; see how `cards` does it.
- Everything goes on its own branch with a pull request. CI builds every board, so check it's green.
- Never commit Wi-Fi details or anyone's private links. `include/test_config.h` stays on your
  machine.

## Working with Claude on it

Your game repo already has a `CLAUDE.md`, so you know the drill. Good first prompts:

- "Read docs/RACING_LINE_LAB_WATCH_MODE.md and ../racing-line-lab/src/core.js. Port DM, the tracks,
  buildLine and simulate to src/rll/ as plain C++ with no Arduino calls, plus a Mac test that
  compares lap times against a golden file from Node."
- "Add a Racing Line Lab screen to the 9" UI that draws Ardena on an LVGL canvas, scaled to fit."

Have fun with it. It's a great game.
