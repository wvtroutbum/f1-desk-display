# Starter guide

Welcome. This project is a real piece of software: firmware running on a small computer (an
ESP32 microcontroller) that pulls Formula 1 data from the internet and draws it on a touchscreen.
It updates itself over Wi-Fi, and every change goes through the same review process a
professional team uses.

You don't need to know how to program to start. You'll learn the process first, then the
tools, then the code, each stage building on the last. Work through the stages in order. Each
ends with something real: an issue filed, a review left, a change shipped to a display.

Keep these open as you go:
- [`CONTRIBUTING.md`](../CONTRIBUTING.md): the loop every change follows
- [`docs/ARCHITECTURE.md`](ARCHITECTURE.md): how the firmware works and which file does what

---

## Stage 1: Get set up on GitHub (30 minutes)

1. **Create a GitHub account** at github.com if you don't have one. Turn on two-factor
   authentication (Settings → Password and authentication). Every serious project requires it.
2. **Accept the collaborator invitation** for this repository (check your email, or
   github.com/notifications). That lets you review and merge, not only comment.
3. **Watch the repo**: the *Watch* button at the top → *All activity*. You'll get notified about
   new issues, pull requests and reviews. Turn it down to *Participating* later if it gets noisy.
4. **Install the GitHub mobile app.** Reviewing and commenting from your phone is handy.

**Done when:** you can see the repository's *Issues* and *Pull requests* tabs and you're watching it.

## Stage 2: Learn your way around (1 hour)

1. Read the [README](../README.md): what the display does.
2. Read [`ARCHITECTURE.md`](ARCHITECTURE.md). Don't try to understand every file; aim to be
   able to explain the big-picture diagram to someone else.
3. **Explore the code in your browser.** On the repo page press the `.` key. That opens the code
   in a full editor (github.dev) with nothing to install. Try:
   - Open `src/teams.h` and find your team's colours.
   - Search the whole project (magnifying glass, left side) for `NO DATA SINCE`. That's the
     corner indicator on the main screen. Which function sets it? What decides the colour?
   - Open `src/circuits.h` and find your favourite track.
4. Look at the history: the *Commits* link on the repo page. Click one and look at the diff:
   red lines removed, green lines added. Every change ever made is there, with who made it and why.

**Done when:** you can say which file fetches the news and which file draws it.

## Stage 3: File your first issue (30 minutes)

Think about what *you* want the display to do, or what bugs you about it. Then:

1. *Issues* → *New issue* → *Feature request* (or *Bug report*).
2. Fill it in. The most important box is **"How will we know it's done?"** Write acceptance
   criteria someone can check on the real display. This is the same skill as writing a good
   requirement: specific, testable, no more than needed.
3. Add a sketch if it's a screen change. Paper and a phone photo is fine.

Then read each other's issues and comment: ask a clarifying question, or add a criterion. Good
issues often get sharper after a short discussion.

**Done when:** you each have an open issue the other has commented on.

## Stage 4: Review a pull request (1 hour)

Your issues will be picked up, by Claude to begin with, and turned into pull requests. When
GitHub notifies you about one:

1. **Read the description.** Does it say which issue it fixes? How was it tested?
2. **Check the build check** at the bottom: green ✓ for all four boards?
3. **Open *Files changed*.** Read the diff. Click the `+` next to any line to comment on it.
   Questions are good comments: "What happens here if the internet is down?", "Why 45 minutes?"
4. **Try it.** Ask for it to be flashed to a display (or flash it yourself in Stage 5) and walk
   through your acceptance criteria.
5. **Submit your review**: *Review changes* → *Comment*, *Approve* or *Request changes*.
6. Once it's approved and tested, **merge it** (*Squash and merge*) and delete the branch.
   Your issue closes by itself.

**Done when:** you've reviewed and merged a pull request for your own issue, and the change is on
the display.

## Stage 5: Build it yourself (2–3 hours, once)

Now you set up the same tools on your own computer, so you can build and flash firmware.

1. **Install the tools:**
   - [Git](https://git-scm.com/downloads) (on a Mac, run `xcode-select --install`)
   - [VS Code](https://code.visualstudio.com/)
   - The **PlatformIO** extension inside VS Code (Extensions panel → search "PlatformIO IDE").
     It downloads the ESP32 compilers the first time you build, which takes a while.
2. **Get the code:**
   ```sh
   git clone https://github.com/wvtroutbum/f1-desk-display.git
   cd f1-desk-display
   cp include/test_config.example.h include/test_config.h
   ```
   (`test_config.h` holds Wi-Fi details for the small test board. Git ignores it, so it never
   gets published.)
3. **Build:** open the folder in VS Code, then in a terminal:
   ```sh
   pio run -e crowpanel7
   ```
   The first build takes several minutes. Look for `SUCCESS` at the end.
4. **Flash a display:** plug it in with USB-C, then:
   ```sh
   pio run -e crowpanel7 -t upload
   pio device monitor -e crowpanel7
   ```
   The second command shows the display's log as it starts: Wi-Fi connecting, data loading,
   memory free. Press Ctrl+C to stop watching. Use `crowpanel9` instead of `crowpanel7` for the 9".

**Done when:** your display is running firmware you built, and you've watched it start in the log.

## Stage 6: Ship your first change (2 hours)

Make a small, visible change through the full loop. Suggestions:
- Change a team's colours in `src/teams.h`.
- Add a fact to a track in `src/circuits.h`.
- Change the wording of a label on the main screen.

1. **Open an issue for it** (yes, even a small one: that's the habit).
2. **Make a branch:**
   ```sh
   git checkout main
   git pull
   git checkout -b yourname/short-description
   ```
3. **Make the change, build it, flash it, look at it.**
4. **Commit and push:**
   ```sh
   git add -A
   git commit -m "Brighter accent colour for Ferrari"
   git push -u origin yourname/short-description
   ```
5. **Open a pull request.** GitHub shows a banner with a button after you push. Fill in the
   template and write `Fixes #<your issue number>`.
6. **Ask the other person to review it.** Answer their comments. Push fixes to the same branch;
   the PR updates by itself.
7. **Merge** once it's approved.

**Done when:** your change is merged into `main`, reviewed by someone else.

## Stage 7: Build with Claude (ongoing)

Now work on real features with Claude as a pair programmer.

1. Install **Claude Code** from claude.com/claude-code (the desktop app is the easiest start). It
   needs a paid Claude plan.
2. Open it in your copy of the repository.
3. Pick an issue, ideally one labelled `good first issue`, and start with something like:
   > Read docs/ARCHITECTURE.md and issue #14. Explain how you'd implement it and which files
   > you'd change, before writing any code.
4. Discuss the plan. Push back. Then let it build, and **read every change it makes**. Ask it to
   explain anything you don't follow. That's where most of the learning is.
5. Build, flash and test it yourself. Then go through Stage 6 steps 4–7.

Good things to ask Claude along the way:
- "Walk me through what happens, step by step, from power-on to the first screen."
- "Why is this a fixed-size char array and not a String?"
- "What would break if I removed the lock here?"
- "This crashed. Here is the serial log. What does the backtrace mean?"

**You own what you submit.** The reviewer will ask *you* why it works.

---

## Glossary

| Term | Meaning |
|---|---|
| **Repository (repo)** | The project: all the code plus its complete history |
| **Commit** | A saved snapshot of changes, with a message saying why |
| **Branch** | A separate line of work, so changes don't disturb `main` until they're ready |
| **`main`** | The branch that holds the current, working version |
| **Push / pull** | Send your commits to GitHub / fetch other people's |
| **Clone** | Make your own local copy of the repo |
| **Issue** | A tracked request or bug report |
| **Pull request (PR)** | A proposal to merge a branch into `main`, with review and checks |
| **Diff** | What changed, line by line |
| **Merge** | Combine a branch's changes into another branch |
| **CI / build check** | Automatic build that runs on every push (`.github/workflows/build.yml`) |
| **Firmware** | The program that runs on the display's chip |
| **Flash** | Write firmware onto the chip, over USB or over Wi-Fi |
| **OTA** | Over-the-air: how displays update themselves from GitHub releases |
| **Environment (`-e`)** | Which board to build for: `crowpanel7`, `crowpanel9`, `tdisplay-test` |
| **Serial log / monitor** | Text the display prints over USB while it runs. Your main debugging tool. |
| **PSRAM** | The chip's large, slower external memory. See "Memory" in ARCHITECTURE.md. |
| **Release / tag** | A named version (`v1.1.0`) that every display installs |
