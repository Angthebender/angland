# Performance

`scripts/perf.sh` counts the island process and its children: CPU in percent of one core, memory as PSS.
Every v2 feature is compared with this table. Rest must stay near the baseline.

## Baseline: v1.0.0 (e5e76b4)
Measured 2026-12-25 in the private rig: nested Hyprland, two headless 1080p monitors at 240 and 120 Hz, GLES on an RTX 3060 Ti,
release build, warm shader cache, default settings, no hyprglass, load average about 3 from the desktop in use.

| State | CPU | Memory | Wakeups/s | Sample |
| --- | --- | --- | --- | --- |
| **Idle**, fresh start | 0.00 % | 43.0 MB | 1.7 | 20 s |
| **Idle**, after the pages were used | 0.05 % | 47.0 MB | 1.1 | 20 s |
| Hidden | 0.00 % | 47.0 MB | 1.2 | 22 s |
| Control Center open, still | 0.12 % | 43.1 MB | 2.1 | 8 s |
| Time with cover, music playing | 0.00 % | 43.1 MB | 3.3 | 10 s |
| Glance (CPU, memory), music playing | 0.20 % | 46.9 MB | 5.8 | 10 s |
| **Active:** player open, loud test tone | 4.50 %, twice | 44.2 and 48.2 MB | 134 | 2 x 10 s |
| **Active:** Control Center opened or closed every 0.6 s | 25 % | 47.0 MB | 506 | 8 s |

- The open player misses its 2 % budget. Older notes say 2.4 to 3.4 %; the tone here moves every bar all the time.
- Idle memory misses its 40 MB budget by 3 MB, 7 after use. The growth is the graphics driver's (M-007, M-146).
- Not measured: the real 240 Hz desktop, hyprglass, GPU time, and Hyprland's own share.

## The README's numbers: v2 (644afd7), 2026-12-26
From `build/rig/readme_perf.sh BIN` in the rig, 5 to 15 s each, with a screenshot of each state. Glance, Control Center, Activity, player, hidden and
rest: see the table in `README.md`. The last row there is the director's own island (M-174). Update both together.

## How to compare
1. Rig up, start the build twice so that the shader cache is warm, and look at a screenshot of the state before trusting a number.
2. `scripts/perf.sh idle 20 PID` on a fresh start, then the state the feature touches.
3. Wait 10 s after a pause: the pill drops the cover after 8 s, and that animation alone reads as 1 % in a short sample.

## Log
| Date | Branch | Idle CPU / memory | Touched state | Verdict |
| --- | --- | --- | --- | --- |
| 2026-12-25 | `scroll` | 0.05 % / 42.7 MB | Scrolling without a pause: 7 % | Same as v1 at rest |
| 2026-12-25 | `fullscreen` | 0.00 % / 41.7 MB | Under a fullscreen window: 0.05 % | Same as v1 |
| 2026-12-25 | `audio` | 0.00 % / 41.0 MB | Sound page: not measured apart | Same as v1 at rest |
| 2026-12-25 | `visuals` | 0.00 % / 42.8 MB | | After muting; within v1's 43.0 to 47.0 MB |
| 2026-12-25 | `player` | not measured again | Player, loud tone: v1 1.90, 1.90 %; v2 1.80, 2.00 % | In turns. No code change; the 4.50 % above came from the machine's state (M-147). Compare builds only in turns |
| 2026-12-25 | `config`, `notifications`, `pages`, `osd`, `inbox`, `camera` | 0.05 % / 42.5 MB | Measured after six notifications and their card | Same as v1 at rest |
| 2026-12-25 | `monitor` | 0.05 % / 33.6 MB | Activity page open, a reading every 2 s: 2.8 % | Nothing is read once it is closed |
| 2026-12-25 | `plugins` | 0.00 % / 43.0 MB | A plugin that hangs, one that crashes and one that floods at once: 0.10 % | Same as v1 at rest |
| 2026-12-25 | `enterprise` | 0.00 % / 43.4 MB | One more bus connection, silent until NetworkManager says that a network wants a sign-in | Same as v1 at rest |
| 2026-12-25 | `events` | 0.00 % / 43.6 MB | The file is read at the start and written only when something changed | Same as v1 at rest |
| 2026-12-25 | `polish` | 0.00 % / 40.7 MB | One timer until midnight while the tools are shown | Same as v1 at rest |
| 2026-12-25 | `wifi` | 0.05 % / 38.6 MB | Wi-Fi page open, scan over: 0.00 % / 39.6 MB. Same after closing it | Lighter than v1 at rest |
| 2026-12-26 | `launcher` | 0.00 % / 39.0 MB | Apps page open: 39.6 MB, 0.7 wakeups a second. Opened 45 times: 51.6 MB and no further, all in the NVIDIA driver (M-146); our own memory stays at 17 MB | Same as v1 at rest |
| 2026-12-26 | `brightness`, `session` | 0.00 % / 38.6 MB | Power page open: 39.2 MB, 1 wakeup a second. Glance: 0.13 % / 39.5 MB | Same as v1 at rest |
| 2026-12-26 | `bluetooth` | 0.00 % / 34.3 MB | Bluetooth page open, scan over: 0.00 % / 38.3 MB. Closed again: 37.7 MB | Lighter than v1 at rest |
