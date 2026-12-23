# Plan

One phase at a time. A phase ends only when its gate passes and the full judge panel approves (`docs/JUDGES.md`).
Then stop, show the user what changed and wait for their go-ahead.

**Current phase: 0**

| # | Phase | Gate |
| --- | --- | --- |
| 0 | **Baseline.** Create the GitHub repo, build both backends, run, measure budgets, confirm the gap list, record versions and hardware | Baseline table below filled in with real numbers |
| 1 | **Foundation.** Design tokens, live config, IPC + `islandctl`, activity manager, unit-test target | Config edit shows in under 100 ms; `islandctl toggle control-center` works; tests run |
| 2 | **Shape and motion.** Springs, drag, shared elements, click-through, fullscreen hide, monitor choice | 20 interrupted open/close cycles with no jump; no dropped frames |
| 3 | **Glass.** Spike first, then tiers A/B/C, presets, sliders, settings page | All three sliders at 0 equal Island preset; plugin unload falls back live |
| 4 | **Music.** Compact and expanded player, visualizer with loudness color | Test tones at -40, -20 and -6 dBFS give three clearly different colors; 0 fps when paused |
| 5 | **System.** HUDs, Wi-Fi, Bluetooth, device card, Night Light, power | Every state in FEATURES reachable and tested, or marked UNVERIFIED |
| 6 | **Activities.** Notifications, two activities, timer, privacy dot | Music + timer split and merge cleanly; `notify-send` cases pass |
| 7 | **Extras.** Calendar, weather, clipboard, shelf, launcher | Each is off by default or free when unused |
| 8 | **Polish.** Accessibility, 8-hour soak, PKGBUILD, README | Budgets hold after the soak; clean install on Arch |

## How to work a phase
1. Read `missed.md`. Fix open P0 and P1 entries first.
2. Split the phase into modules, one branch each (`docs/GIT.md`), and each module into tasks of about one commit.
   Write them in the task log.
3. Per task: build it, test it, log what you missed, run the quick review, commit, push.
4. When a module is done, open its PR. At the end of the phase: full panel, fix what it finds, judge again, then merge
   after the user's yes.

## Baseline (phase 0)
| Item | Value |
| --- | --- |
| Hyprland version, config type | |
| GPU, driver, backend chosen | |
| Monitor, scale, refresh rate | |
| Idle CPU / PSS | |
| Music CPU / PSS | |
| Expanded CPU / PSS | |
| Notification daemon in use | |

## Task log
