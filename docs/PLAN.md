# Plan

One phase at a time. A phase ends only when its gate passes and the full judge panel approves (`docs/JUDGES.md`).
Then stop, show the user what changed and wait for their go-ahead.

**Current phase: 1**, plus the timer, calendar, privacy and lighting items the director pulled forward on 2026-12-23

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
| Hyprland version, config type | 0.57.2, Lua (`hyprland.lua`). `hyprglass` 1.2.0 is already installed and loaded |
| GPU, driver, backend chosen | RTX 3060 Ti, NVIDIA 620.73.04, GLES (automatic choice) |
| Monitor, scale, refresh rate | DP-1 1920x1080 at 240 Hz and HDMI-A-1 1920x1080 at 120 Hz, both scale 1 |
| Idle CPU / PSS | 0.00-0.07 % / 31-35 MB fresh, **45.5-48.6 MB after 200 or more panel opens, over budget** (M-007) |
| Music CPU / PSS | Compact 2.5-3.3 % / 36-39 MB; player open 3.2 % / 36 MB, near-silent input. **Over the 2 % budget** (M-008). Paused: 0.00 % |
| Expanded CPU / PSS | Control Center, still: 0.00 % / 32.3 MB |
| Radios and power | Wi-Fi card present but not connected (the machine is on Ethernet), one Bluetooth adapter, no backlight, no laptop battery |
| Notification daemon in use | None. Nothing owns `org.freedesktop.Notifications` |

Measured 2026-12-23 on upstream 9288a39, unmodified, release build, `scripts/perf.sh`, 10-60 s per sample.

**Where:** a nested Hyprland 0.57.2 with one virtual 1920x1080 60 Hz output, no plugins, its own D-Bus session and a silent
fake MPRIS player. Only one island ran during every sample. The capture stream was live on the real sink, but almost nothing
audible was playing and the bars stayed near their dots, so the cost with real music is UNVERIFIED. The user's own island and session were left alone. Not the real 240 Hz desktop: see M-009.

| Also measured | Value |
| --- | --- |
| Vulkan backend: idle / Control Center / compact music | 0.10-0.15 % 112 MB / 0-0.10 % 114 MB / 0.90-0.95 % 115 MB. Idle still wakes about 25 times per second (M-021). About 80 MB more than GLES on NVIDIA. Built with Khronos Vulkan-Headers `main` (1.4.372) downloaded to a temp folder, because `vulkan-headers` is not installed (M-018) |
| Start to layer mapped, 5 runs | 280-361 ms, median 291 ms (budget 300) |
| Memory growth, 500 verified Control Center open/close cycles | 35.3 to 48.3 MB by cycle 200, 48.6 MB at 500. **Over the 1 MB budget** (M-007) |
| Nested Hyprland's own CPU during compact music | 1.1 % |
| Old Quickshell island, idle, real session | 0.80 % / 269 MB / 256 wakeups per second, 8 processes |
| PipeWire daemon's own cost for the capture stream | Not measured; `perf.sh` counts only the island and its children |
| Hidden or fullscreen | UNVERIFIED: the base has no hide feature |
| Dropped frames, input-to-frame latency | UNVERIFIED: no frame-timing tool yet (M-009) |

## Task log

### Phase 1, proposed (waiting for go-ahead)
One branch for the phase, `foundation`, as the user's message asks. `docs/GIT.md` says one per module; the user decides (M-015).
Open P1 entries: M-007 and M-008 need the user's budget decision, M-009 needs their real session, M-016 belongs to phase 5.

1. `tests`: a CTest target with no new dependency, first tests for config parsing and color. Everything after it adds tests.
2. `config`: atomic write (temp, fsync, rename), schema version and migrations, last-good fallback for a broken file that shows one message.
3. `config`: inotify watch through `MainLoop`, apply color, blur, zone, fps and page settings live, under 100 ms.
4. `tokens`: DESIGN colors, type sizes, radii and springs in one header; move the views onto it. No visual redesign yet.
5. `ipc`: SIGTERM/SIGINT through `signalfd` and a clean shutdown (M-010), then `$XDG_RUNTIME_DIR/island.sock`, mode 0600.
6. `ipc`: `islandctl` with `toggle`, `close`, `show`, `hide`, `status`, `set`. Commands for later features answer "not available".
   Print `islandctl` keybind lines to replace the `quickshell ipc` ones in `hyprland.lua`; the user applies them.
7. `activities`: the activity manager (id, kind, priority, expiry) and its unit tests; move the OSD and pages onto it.
8. Gate: config edit visible in under 100 ms, `islandctl toggle control-center` works, tests run, perf no worse than above.
   Music stays over budget unless M-008 is pulled into this phase.
