# Architecture

## Base
Fork **Tide-Island-New**, not the original Tide-island.

| Option | Verdict |
| --- | --- |
| Original (Quickshell, QML, Qt) | Has the most features but is no longer maintained. Its own review measured about 147 MiB PSS for the main process |
| **Rewrite (C++23, sokol, Wayland)** | **Chosen.** No Qt or JavaScript in the island. README says about 30 MB. Active, but early |
| From scratch (Rust, C) | Months spent rebuilding Wi-Fi, Bluetooth, MPRIS, text and GPU code that already works |

Use the original as a reference for behavior only. Both are GPL-3.0: keep the license, credit upstream, and publish the
source if you share builds. Settings stays a separate Qt app that costs nothing while closed.

## Layout
```text
src/app            states, views                 src/backend/wifi, bluetooth, sysinfo, wminfo, privacy
src/scene          node tree, springs, input     src/backend/effects    compositor blur rules
src/graphics,gpu   renderer, text, shaders       src/config, settings   config file, Qt settings app
src/music, lyricsmpris   media and lyrics        islandctl/ (new)       command-line client
```

## Data flow
```text
D-Bus / PipeWire / Wayland / timers -> fds in MainLoop::wait -> module process() -> listener
   -> activity manager (priority, queue) -> state manager -> springs -> one frame if needed -> sleep
```
- One main thread. Backends expose a descriptor and a `process()`. Slow work (HTTP, image decode) goes to one worker thread
  that starts on demand and exits when idle.
- Start modules on first use and release them when nothing needs them.
- New **activity manager**: views no longer switch state directly. They submit `{id, kind, priority, compact, minimal, expanded, expires}`.

## Known gaps in the base (confirmed in phase 0 against 9288a39)
| Gap | Where |
| --- | --- |
| Config is read once; no live reload | `src/config`, `src/app/settings` |
| No public IPC; commands exist only on stdin in debug builds | `src/command` |
| Night and Silent toggles only flip visually: clicked both, nothing else happens | `control_center.cpp`, `on_switch_click` |
| No notifications, timer, weather, calendar, clipboard or shelf | n/a |
| Spectrum levels are normalized, so loudness is lost | `sysinfo/spectrum.cpp` |
| Blur is on/off and default tint is only 27 % black | `config.hpp`, `wayland.cpp` |
| Always opens on the monitor the compositor picks, `TOP` layer | `wayland.cpp` |
| No automated tests | n/a |
| No pairing prompts: fixed PIN `0000`, passkeys rejected or never shown, numeric codes accepted without showing them | `bluetooth.cpp`, `k_agent_vtable`, `register_agent()` |
| No Wi-Fi forget or disconnect and no Bluetooth forget in the UI; the backends have them | `cc_wifi.cpp`, `cc_bt.cpp` |
| No mute control (`angland mic` mutes the microphone), output picker or input picker | `sysinfo/pipewire.cpp`, `control_center.cpp` |
| Wi-Fi and Bluetooth panels have no text for no adapter, daemon missing or an empty list | `cc_wifi.cpp`, `cc_bt.cpp` |
| Wi-Fi rows can reorder under the pointer | `cc_wifi.cpp`, `update_rows()` |
| Nothing stops two islands running at once | `src/app` |
| Battery is polled every 30 s when UPower is missing | `sysinfo/power.cpp`, `start_poll()` |
| Config is written in place, not atomically | `config.cpp`, `write()` |
| No signal handling; SIGTERM skips `Api::shutdown()` | `src/app` |
| Width and height use a spring but radius uses a timed curve, so they do not move together | `state_manager.cpp`, `resize()` |
| Local album art is read and decoded on the frame loop | `src/music/media.cpp`, `fetch_artwork()` |
| ~~Layer namespace is the same as the old Quickshell island~~ Now `angland` | `wayland.hpp` |

## Glass
Start with a **spike** (phase 3) before building any UI:
1. Record `hyprctl version`, and whether the config is `hyprland.lua` or `hyprland.conf`.
2. Tier B: the existing blur region code. Known Hyprland bug (#16073, reported on 0.57.2): a blur region completely outside
   the surface blurs the whole surface for a frame. Clear the region **before** hiding or moving off-screen.
3. Tier A: on this machine the plugin is already installed (1.2.0) and configured in `~/.config/hypr/Plugins/hyprglass.lua`,
   but no rule names the island. Ask before adding one, then test on the island's namespace only:
   ```lua
   if hl.plugin.hyprglass then
       local hg = hl.plugin.hyprglass
       hg.config({ layers = { enabled = true } })
       hg.preset("island", { inherits = "clear", blur_strength = 1.8, refraction_strength = 0.45 })
       hg.layer("angland", { preset = "island", mask_mode = "contour", mask_threshold = 0.1 })
   end
   ```
   Check whether `hyprctl eval` can redefine the preset at runtime. If not, find what works and update this file.
   Check `mask_mode` `contour` against `region`: we also send a blur region.
4. Send slider changes over Hyprland's socket, at most 30 times a second while dragging, and only the final value to disk.
5. Reapply after a `configreloaded` event; `effects/hyprland.cpp` already listens for it.

`hyprglass` runs inside the compositor, hooks private internals and must match the exact Hyprland version. An Arch update
can break it, and a bad plugin can crash the session. It must stay **optional**, and losing it must fall back to tier B
without a restart. Never capture the screen to fake refraction; that costs GPU time every frame.

In tier B, strength means `decoration:blur:size` and `passes`, which also change terminals and every other blurred
window. Offer it only behind a labeled opt-in, and restore the old value when turned off.

## Visualizer
Reuse the PipeWire capture. Add `get_loudness()` beside `get_levels()`, computed from the same samples; no second stream.
Check whether the captured monitor is before or after the volume control on this machine. If it is after, color follows
the volume knob: note which it is and correct for sink volume if so. Interpolate between readings in the view.

## Camera and microphone signs
`src/backend/privacy` reports `{camera on, mic on, mic muted}` to `StatusItems`. `detect.*` holds the decisions without any I/O.

| Fact | Signal |
| --- | --- |
| Camera, opened directly | inotify on `/dev/video*` says that something changed; 300 ms later one scan of `/proc/*/fd` says who holds it |
| Camera, through PipeWire | a `Video/Source` node with `device.api` v4l2 or libcamera is running |
| Microphone in use | a link from an `Audio/Source` to a running capture stream or JACK client of another process |
| Microphone muted | `mute` of the node named by `default.audio.source`; a sink's monitor is no microphone |

- PipeWire and WirePlumber keep devices open while idle, so their files do not count; their node state does. They are known
  by a root-owned `/proc/PID/exe`, not by their process name.
- Metadata nodes and loopback devices are told apart by udev's `ID_V4L_CAPABILITIES` and sysfs. No device is ever opened.
- An open without a close and without a visible holder is another user's process and counts.
- The scan takes about 12 ms, so it runs on a thread that lives only that long. Some apps probe all cameras every few
  seconds; a burst that changed nothing before starts no new scan, only one check 30 s later.
- PipeWire: a second registry on SysInfo's connection (`set_core_listener`), so no second socket, loop or reconnect logic.
- Signs appear after 300 ms and go 100-200 ms after the end; mute is shown at once.
- Tests: configure with `-DANGLAND_BUILD_TESTS=ON`, then `ctest`. Debug builds take `ANGLAND_TEST_DEV_DIR`, a directory with fake
  `video0` files, so that no test needs a camera.

## IPC
Unix socket `$XDG_RUNTIME_DIR/island.sock`, mode 0600, line-based. Client `islandctl`:
```text
islandctl toggle control-center|player|wifi|bluetooth|notifications|calendar|clipboard|shelf|launcher
islandctl close | hide | show | status
islandctl timer 10m | timer cancel
islandctl set glass.liquid 60
```
Reject lines over 4 KiB and unknown commands. Never return passwords or notification text.

## Config
`~/.config/<app>/config.json`, one struct, written atomically (temp file, fsync, rename), watched with inotify, versioned
with migrations. Unknown keys are preserved.

## Calendars
Read-only, by private iCal links. No account, no login. `src/backend/calendar` parses and loads and knows no window; it is
shared by the island (`src/app/calendars.cpp`) and the settings app.
- **Links are secrets.** They are only in `~/.config/angland/calendars.json` (0600, replaced in one step, never through a
  symbolic link), never in config.json, a log, a message or the control socket. The settings page does not show one again.
- https only, also after a redirect; certificates are checked; 10 MB, 30 s and 3 redirects at most. Debug builds have two hooks
  for tests, `ANGLAND_TEST_HTTP` and `ANGLAND_TEST_CA`; release builds do not contain them.
- **When it loads:** 3 s after the start, when the page opens and the events are older than 10 minutes, when the file changes, and
  every 30 minutes by one timer that exists only while a calendar is on (sooner after being offline: 1, 2, 4... minutes).
  Unchanged calendars answer with 304. curl runs in `MainLoop` and is closed between loads.
- Parsing and working out a month (repeats, zones) happen on a worker thread that ends when there is nothing left to do. Limits:
  20,000 events per calendar, 10,000 dates per month. Events are only in memory.
- `$XDG_RUNTIME_DIR/angland-<display>-calendars.json` tells the settings app how each calendar is doing: id, result and time.

## Keybinds
`shortcuts` in the config is a list of `{keys, action, replace}`; an action is a command of `angland`. The island binds them in
the running Hyprland over its request socket (`src/backend/shortcuts`) and removes them on exit. No file of Hyprland is touched.
- `j/binds` is read before every change. Keys someone else has bound are left alone unless that entry says `replace`.
- `hl.unbind(keys)` removes every bind on the keys, in all submaps. It is only used when nobody else is on them, or for `replace`.
- Our binds carry the description `Angland Settings: <action>`; that is how leftovers of a crash are found.
- A config reload drops them; `configreloaded` makes them again. The settings window reads `j/binds` itself to show what works.
- Text from the config reaches Lua only as a checked XKB key name and one of our own command names.

## Budgets
Release build, one 1080p-1440p monitor at 60 Hz. **Phase 0 measures the untouched base first.** If the base already misses a
number, record it and ask the user before changing the target.

| State | CPU, one core | Memory (PSS) |
| --- | --- | --- |
| Idle, clock | 0.1 % | 40 MB |
| Hidden or fullscreen | 0.05 % | 40 MB |
| Music, compact visualizer | 2 % | 45 MB |
| Expanded, still | 0.3 % | 60 MB |

Also: no redraw while idle except the minute change · no dropped frames in `expand` at the monitor's refresh rate · input
to first frame under 2 frames · start under 300 ms · less than 1 MB growth after 200 open/close cycles.
Count helper processes too. GPU driver memory differs by vendor, so report NVIDIA separately and compare to phase 0.
Compositor cost counts: measure Hyprland's CPU and GPU with glass on and off, since tier A work happens there.

## Arch packages
```bash
sudo pacman -S --needed base-devel git cmake ninja clang wayland wayland-protocols harfbuzz fontconfig freetype2 \
  pipewire libxkbcommon systemd-libs curl libutf8proc vulkan-headers vulkan-icd-loader libglvnd \
  qt6-base qt6-declarative inter-font
```
Runtime: `bluez`, `networkmanager` or `iwd`. Optional: `upower`, `hyprsunset`, `power-profiles-daemon`, `cliphist`,
`wl-clipboard`. All names verified in phase 0. The user runs `sudo`, not Claude.
Missing on this machine: `vulkan-headers` (without it only the GLES binary is built), `inter-font`, `hyprsunset`,
`power-profiles-daemon`.
