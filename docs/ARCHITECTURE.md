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
Only the compositor has the pixels behind the island, so refraction comes from the `hyprglass` plugin (tested with 1.2.0
on Hyprland 0.57.2). Code: `src/backend/effects/glass.*`.
1. The island writes its look to `~/.config/angland/glass.lua` from `liquid` and `frost` in the config. The user's
   `hyprland.lua` loads it with `pcall(dofile, os.getenv("HOME") .. "/.config/angland/glass.lua")`, added once by hand.
2. hyprglass takes presets and layers only while the config is read; `hyprctl eval` accepts them and nothing changes. So a
   new look is followed by `reload config-only` (about 5 ms). A drag in Settings sends one, when it ends.
3. The file sets the Lua global `angland_glass`. Reading it back tells whether the line is there and which look is shown,
   so nothing reloads twice. `k_recipe` is part of it: count it up when `Glass::build()` changes.
4. `mask_mode = "contour"` follows the alpha we draw, also the liquid drop. The island therefore never goes under 8 %
   tint (`Glass::k_min_alpha`): with nothing drawn, only the buttons turn to glass.
5. The bend is hyprglass's exponential model with `refraction_spread = 0`: strongest at the rim, gone about where the
   pill's two edges would meet. Its physical lens (`edge_height`) stops at a fixed width and shows a seam. Bend and blur
   count real pixels, so both are multiplied by the smallest monitor scale. Every value is set, for both themes, or it
   would come from the user's own glass windows.
6. A solid tint turns the glass off, so black pays nothing.

The plugin hooks compositor internals and must match the exact Hyprland version, so it stays **optional**: without it
the island shows Hyprland's blur, and switches live both ways. Never capture the screen to fake refraction.

In tier B, strength means `decoration:blur:size` and `passes`, which also change terminals and every other blurred
window. Offer it only behind a labeled opt-in, and restore the old value when turned off.

## Visualizer
Reuse the PipeWire capture. Add `get_loudness()` beside `get_levels()`, computed from the same samples; no second stream.
Check whether the captured monitor is before or after the volume control on this machine. If it is after, color follows
the volume knob: note which it is and correct for sink volume if so. Interpolate between readings in the view.

## Track position
MPRIS announces jumps (`Seeked`) but never that time goes by. `Client::position()` extrapolates; while the open player plays it
also asks for `Position` once a second. `take_position()` keeps the estimate when a whole-second answer agrees with it, and
clears `has_position_` when a playing player keeps saying 0. Lyrics lookups are off (`Media::init()`): nothing shows them.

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

## Weather
From open-meteo.com, without a key. `src/backend/weather` makes the links, parses, caches and finds cities; the settings app
shares it. `src/app/weather.cpp` loads for the island.
- **Off until a city is chosen.** The service then gets the place rounded to 0.01° (about a kilometer) and nothing else; a
  city search sends what was typed, when the user presses Search. The user agent is `Angland/1.0`.
- **One sleeping timer.** A `timerfd` on the wall clock with `TFD_TIMER_CANCEL_ON_SET`: it fires after 30 minutes, and the
  kernel cancels it when the computer wakes up or the clock is set, which loads again 5 s later. Offline: 1, 2, 4... minutes.
- **The last answer stays** in `~/.cache/angland/weather.json` (0600). It is shown with its age however old it is; past 90
  minutes Glance dims it and adds the age. Hours that are over and a rain chance nobody sent are left out, never guessed.
- Everything is in °C; only text is converted, so the unit changes without loading.

## Devices
`src/backend/devices` waits for events only and tells `DeviceView`: BlueZ and UPower on one system bus connection, udev through
sd-device, the headphone jack through PipeWire on SysInfo's connection.
- **What it is** (`identify.*`): the user's choice, then vendor and product ID, then the reported type, then the name, which can only
  pick a member of the reported family. The mappings are in `resource/devices.txt`; `~/.config/angland/devices.txt` has the same form
  and wins. Settings writes `device_icons`.
- **One alert per device** (`tracker.*`): what registers within 0.5 s counts as one, also the parts behind a hub of the same maker,
  the two halves of earbuds, and a controller on radio and cable. A device that is back within 0.9 s was never gone.
- What is there at the start, and in the first 3 s, is silent. So are unpaired Bluetooth devices.
- **Battery:** `Battery1` of BlueZ, else UPower, only with a real percentage. Never estimated.
- `$XDG_RUNTIME_DIR/angland-<display>-devices.json` (0600, no addresses) lists what Settings can give another icon.
- **AirPods** tell their battery only on an L2CAP channel of their own (PSM 0x1001), in a protocol Apple does not document.
  `AirPods::Link` opens it when they connect, reads one battery packet and hangs up, within 6 s; nothing stays open. The lower earbud
  counts, not the case. Anything unexpected means no number. Facts from the LibrePods project's notes; the code is ours.
- `angland device airpods-pro 80`, `... off` and `angland device all` pretend, through the same tracker, queue and view.

## Sound devices
`src/backend/sysinfo/pipewire.cpp` lists the outputs and microphones PipeWire announces. Choosing one writes `default.configured.audio.sink` or
`.source`, as `wpctl set-default` does; the session manager moves the sound, remembers it, and picks another when it is unplugged.
`audio.cpp` makes the readable names (`tests/audio_test.cpp`).

## Plugins
`src/backend/plugins` reads a `plugin.json` and runs its program; `src/app/plugins.cpp` keeps those that the config gives a place.
- A plugin is a process in a session of its own with only its output connected. Nothing of it is loaded into the island.
- `Runner` ends what takes longer than 10 s, waits 2, 4, 8... s after a failure and gives up after six, reads four times a second at most
  and keeps one line of 1 KiB. Switching it off or quitting kills the whole session of the plugin.
- It is not a sandbox: a plugin can do what the user can. So nothing runs before it is switched on in Settings.

## Login networks and sign-in pages
- An 802.1X network gets PEAP or TTLS with MSCHAPv2 and the user's login. "Check that the network is genuine" asks for a certificate that the
  computer trusts and, if the login has a domain, from a server of it. NetworkManager keeps the profile; we neither store nor log it.
- A new profile replaces the saved ones only once it is connected.
- `Wifi::Portal` waits for NetworkManager to say "portal", also while the page is closed, and shows a card. A click opens a plain http page in the
  browser, which the network then replaces by its own.

## Events of one's own
- `events.json` beside the config, readable for the user only, holds what was made in the island. A file that cannot be read is never replaced.
- `Own::read_line()` turns "Lunch 1pm-2pm" into an event and `write_line()` back, so making and changing are the same line. The day is the one
  chosen in the month. Calendars from the web stay read-only.

## Notifications
`src/backend/notifications` is `org.freedesktop.Notifications` on the session bus; `NotificationView` shows them on `Card`,
a layer surface of its own at the top right that exists only while one is shown, and `Inbox` keeps them in memory for `InboxView`.
- **The name** is asked for with `QUEUE` and `ALLOW_REPLACEMENT`, never `REPLACE_EXISTING`: another service keeps it, and Angland gets it
  when that one ends. The switch in Settings gives the name back at once.
- **Contents** are in memory only, the last 50 for the Notifications page: no log, no file, no command returns them.
- Everything from outside is cut down first (`message.*`): no markup, one paragraph, 160 and 600 bytes, three buttons, pictures up to
  1024 px whose numbers fit together, 20 waiting at most. Pictures and app icons are read on a worker thread. No SVG.
- `src/app/attention.cpp` knows which workspaces are wanted, from `urgent` events and the app's name matched with window classes
  (`j/clients`, asked on a worker thread). Hyprland only.

## Wallpapers
`src/app/wallpapers.cpp` lists the folder, makes thumbnails and runs `awww` (or `swww`), all on a worker thread that ends with the
page. Only pictures that have come into view are decoded; closing the page frees them. Without either program the page says so.

## Monitors
Every output has its own surface. The live scene is drawn on the active one, or on all when mirrored; `IdlePills` draws a small scene
of its own on each other one, once a minute. `StateManager::move_to()` carries the island over and leaves its shape behind to shrink.
`CompositorEffects` knows the focused monitor from Hyprland's events; elsewhere the island follows the pointer only.

`src/app/fullscreen.cpp` tells which monitors a fullscreen window covers. It asks Hyprland (`j/clients`, `j/monitors`, on a worker thread) after
a `fullscreen` event, and after changes of workspace only while such a window exists. `StateManager::refresh_cover()` decides where the
island goes; `Wayland::set_above_fullscreen()` lifts its surface to the `overlay` layer for as long as it is out over the window.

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
