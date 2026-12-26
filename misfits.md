# misfits.md

Bugs found in a full read of Angland on 2026-12-25, for Claude Code to fix. Branch `player`, commit `059c5ff`.
`missed.md` stays the project's log. This file is the work list: new bugs first, then the known ones that are still open.

## How sure these are
| Mark | Meaning |
| --- | --- |
| **CONFIRMED** | Ran and seen |
| **READ** | The code path was followed from start to end, but never seen running |
| **SUSPECT** | Likely from the code, with a step that was not proven |

Only MF-01 was run. The island itself was never started for this audit, so **reproduce each bug before fixing it**. If one does not
reproduce, write that down next to it and move on. Do not "fix" it blind.

## How to work through it
1. Read `CLAUDE.md` and `STATUS.md` first. Their rules win over this file: rig only, never touch the island in `build/prefix`, never
   turn off or disconnect the real Wi-Fi or Bluetooth.
2. Go from top to bottom. One branch per module from `v2` (`wifi`, `config`, `sound`), commits as `fix(branch): message`.
3. Before fixing one, give it an M-number in `missed.md` and write that number next to the MF-number here.
4. Reproduce, fix the cause, run it again, add a test where one is possible. Line numbers move: search for the function name.
5. Commits and pull requests carry no Claude co-author or "Generated with" line.
6. Tick the box only with evidence (the command and its result). What cannot be tested is `UNVERIFIED`, with the reason.

**Needs the director's yes first:** any test on the real Wi-Fi or Bluetooth, and any new dependency. No fix here should need one.

---

## P0: the user loses something

### [x] MF-01 · config · one wrong value in the file can wipe the settings after it · CONFIRMED
- **Where:** `src/config/config.cpp:116` (`init`), `:217` (`write`), `src/app/calendars.cpp:383` (`dismiss_hint`)
- **What happens:** `init()` reads straight into the global `config`. If one key has the wrong type, reading stops there and every later
  key keeps its default. The island runs on. Closing the calendar hint then writes that half-read config over the file. `write()` only
  checks that the file is valid JSON, and it is.
- **Seen:** a file with `"zone":7,"fps":"60","anchor_top":22,"weather_city":"Oslo","all_monitors":false,"notifications":false`, then `init()` and
  `write(get_config())`. Result: `fps` 0, `anchor_top` 10, `weather_city` empty, `all_monitors` and `notifications` true. `write()` returned true.
- **Not affected:** a file with broken syntax (`write()` refuses it, also seen), and the Settings window, which locks its pages while the file
  cannot be read (`settings/qml/Main.qml:65`).
- **Also:** with a wrong edit made while the island runs, `reload()` keeps the old config, and `dismiss_hint()` then writes the old values over
  the user's edit.
- **Fix:** read into a temporary and take it over only when all of it was read. Make `write()` refuse when the file does not read as an
  `AnglandConfig`. Let `dismiss_hint()` change only its own key. Keep "deleting a broken file gives a good one" working.
- **Check:** a new `tests/config_test.cpp` with a scratch `HOME`: wrong type, broken syntax, missing file, unknown keys, file linked elsewhere.

### [x] MF-02 · wifi · the saved network is deleted before the new password is known to work · FIXED for NetworkManager 2026-12-25, iwd is open
- **Where:** `src/backend/wifi/nm.cpp:613` (`connect`), `:406` (`error_of`), `:435` (`on_device_state`); `src/backend/wifi/iwd.cpp:446`, `:552`
- **What happens:** connecting with a typed password first forgets every saved profile of that network. If the attempt fails, the new one is
  deleted too, and nothing is left. Settings such as a static address or "metered" are gone even when it works.
- **Made worse by:** NetworkManager's "supplicant disconnect", which a weak signal also gives, is shown as a wrong password. iwd shows any
  `Failed` on a Personal network that way. So the user is asked for a password that was right.
- **Fix, NetworkManager:** keep the old profile until the new one is active, then remove it. Better: update the secret in the old profile and
  activate that, so its other settings live on. Show "wrong password" only for `no_secrets`; for a disconnect say "Couldn't connect" with a retry.
- **Fix, iwd:** it keeps one profile per network, so the old one cannot stay beside the new. Try once more with the stored passphrase before
  offering the prompt, and forget only after the user has sent a new one.
- **Check:** a mock NetworkManager and iwd on a private bus: wrong password, reason 8, success. Never test this on the director's network.

---

## P2: clearly broken or visibly off

### [x] MF-03 · state · opening a panel from a peeking pill leaves the island in "peeking" · READ · FIXED 2026-12-25
- **Where:** `src/app/state_manager.cpp`: `is_peeking` is set at `:777` and `:790`, and cleared only at `:637`, `:642`, `:679` and `:698`
- **Reproduce:** hide the island. Let a notification or the timer bring it back. Click it to open the player or Control Center.
- **What happens:** the windows get no space for the island (`apply_zone()` gives 0), and `end_alert()` or `end_notice()` can later slide away
  the panel the user has open.
- **Fix:** when the user opens something (`on_bg_click`, or `switch_state` to an expanded page), clear `is_peeking` and call `apply_zone()`.
- **Check:** in the rig: hide, `notify-send`, click, wait past the alert. The panel stays and the zone is back.

### [x] MF-04 · wifi · bluetooth · "Connecting…" and "Pairing…" can stay forever · FIXED 2026-12-25 on `wifi` (watched for Wi-Fi: a silent service ends after 30 s)
- **Where:** `src/backend/wifi/detail.cpp:81`, `src/backend/bluetooth/bluetooth.cpp:254`, `src/app/main_loop.cpp:100`
- **Cause:** the calls have timeouts of 5 to 120 s, but sd-bus only applies them when it is processed. `sd_bus_get_timeout` is used in
  `lyricsmpris/detail/mpris.cpp` alone. If the daemon hangs, no message comes, nobody wakes the bus and the timeout never fires.
  Both are also polled for `POLLIN` only, so a full send buffer is not flushed.
- **Fix:** give the loop the bus's own deadline and `sd_bus_get_events()`, as `devices/system_bus.cpp:328` does for events. One small shared helper.
- **Check:** a mock service that never answers. The page shows an error when the time is up, and rest has no new wakeups.

### [x] MF-05 · wifi · leaving the page while connecting keeps a wrong password saved · FIXED 2026-12-25 on `wifi`
- **Where:** `src/app/views/cc_wifi.cpp:410` (`stop`), `src/backend/wifi/wifi.cpp:249`, `nm.cpp:83` (`created`)
- **Cause:** a failed new profile is deleted in `on_device_state()`, but closing the page closes the bus first.
- **What happens:** NetworkManager keeps the bad profile and may try it again by itself.
- **Fix:** keep the bus open until the attempt has ended, page or no page. Do this together with MF-02.

### [ ] MF-06 · wayland · fullscreen handling fails with `all_monitors: false` · READ
- **Where:** `src/backend/wayland.cpp:867` (`add_output(0, nullptr)`), `:1042`; `src/app/fullscreen.cpp:141`; `state_manager.cpp:752` (`follow_focus`)
- **Cause:** the compositor picks the monitor, so its id here is 0. `covers(0)` is always false and `is_new` always true.
- **What happens:** the island does not leave for a fullscreen window, and over one it can replay its way down at every alert.
- **Fix:** learn the real output from `wl_surface.enter` and store its id. Treat 0 as "unknown", not as "another one".
- **Check:** in the rig with the setting off: fullscreen on, notification, fullscreen off.

### [x] MF-07 · devices · a device alert can stay open for good · READ · FIXED 2026-12-25
- **Where:** `src/app/views/device_view.cpp:70` (`on_next_timer`), `:82` (`show_next`), `:101` (`on_end`)
- **Reproduce:** two device alerts close together. Hold the pill while the first one ends.
- **Cause:** `on_end()` calls `show_next()`, which plans a retry because of the drag. The retry does nothing while an alert is showing, and no end
  timer is left. The first alert stays and blocks the next ones.
- **Fix:** let the retry run when the end timer is over, or end the current alert once the drag is over.
- **Check:** `tests/devices_test.cpp`, or the rig with two mock devices and a held pointer.

### [x] MF-08 · music · a small cover file with huge dimensions can fill the memory · READ · FIXED 2026-12-25
- **Where:** `src/graphics/image.cpp:66` (`decode_square`)
- **Cause:** `load_square()` and `load_cover()` check the size first; this one does not. A PNG of a few kB can claim tens of thousands of pixels
  per side, which is gigabytes of RGBA, on the frame loop. Covers come from the internet.
- **Fix:** `stbi_info_from_memory` with the 4096 × 4096 limit first. Decode in a `Worker`, which also settles that part of M-012.
- **Check:** a test with a generated PNG over the limit returns nothing and memory does not grow.

### [ ] MF-09 · sound · the bars stay dead after PipeWire restarts · READ
- **Where:** `src/backend/sysinfo/spectrum.cpp:185`, `:202`; `chime.cpp:107`, `:132`
- **Cause:** the main connection reconnects (`pipewire.cpp`, `is_lost`), but each stream has its own. Its error is only logged, `state` stays set, and
  `start()` returns at once. The bars rest until something calls `stop()`; the timer's sound can be silent the same way.
- **Not a crash:** the shared `pw_loop` lives until the island quits, so these streams do not point at freed memory.
- **Fix:** on an error or "unconnected", drop the stream outside its own callback, and start again when the core is back (`add_core_listener`).
- **Check:** in the rig with its own PipeWire: play, restart that PipeWire, see the bars move again.

### [x] MF-10 · controls · the battery in Control Center is up to a minute late · READ · FIXED 2026-12-25
- **Where:** `src/app/views/control_center.cpp:320` (`on_sysinfo`)
- **Cause:** it handles brightness, volume and devices, but not `SysInfo::Update::Power`. Only the minute tick calls `update_header()`.
- **Fix:** call `update_header()` for `Power`.
- **Check:** open the page, change the mock UPower's state, and see the bolt appear at once.

### [x] MF-11 · notifications · a notification that comes during a swipe can get stuck · READ · GONE 2026-12-25: notifications have their own card now
- **Where:** `src/app/views/notification_view.cpp:160` (`show_next`)
- **Cause:** the check of the priority returns before the check for a drag that plans the retry. If nothing else brings the pill to rest, the
  notification waits until the next one.
- **Fix:** check `is_dragging()` first. Look at `device_view.cpp:82`, which has the same order.

### [x] MF-12 · wayland · the island never sets a pointer shape · READ · FIXED 2026-12-25
- **Where:** `src/backend/wayland.cpp`; no `set_cursor` or `cursor_shape` anywhere in `src`
- **What happens:** Wayland asks each surface to set its pointer on enter. Without it the last one stays: a text bar or a resize arrow over the pill.
- **Fix:** `wp_cursor_shape_v1` where the compositor has it: `default`, and `text` over the password field. The protocol file ships with
  wayland-protocols, so no library is added. Set it again on every enter.
- **Check:** in the rig, move from a text field to the pill and take a screenshot with the pointer.

### [x] MF-13 · bluetooth · leaving the page cancels a pairing without a word · FIXED 2026-12-26 on `bluetooth` (watched; still only the first adapter, M-173)
- **Where:** `src/backend/bluetooth/bluetooth.cpp:831` (`stop`)
- **What happens:** the pill closes when the user looks at the phone, and the pairing ends. Only the first adapter is ever used, too.
- **Fix:** keep the bus until the pairing has ended, and tell the result in the pill. Do it together with M-016.

---

## P3: small, rare or edge cases

**Notifications and state**
- [x] **MF-14** · READ · `notification_view.cpp:271` · the picture is moved out on the first show, so a notification that comes back after the volume
  popup has lost it. Keep it until the notification is gone.
- [x] **MF-15** · READ · `notification_view.cpp:83` (`break_lines`) · text without spaces (Chinese, Japanese, Thai) gets one cut line. Break between
  characters when no space fits.
- [x] **MF-16** · READ · `state_manager.cpp` (`refresh_cover`) · returns during a drag and nobody asks again, so the island stays over a fullscreen
  window. Call it when the drag ends.
- [ ] **MF-17** · READ · `src/app/fullscreen.cpp:95`, `src/backend/wminfo/hyprland.cpp:245` · a failed question to Hyprland is not asked again; the state is old
  until the next event. Try once more after a short wait. No polling.
- [ ] **MF-18** · READ · `wayland.cpp:835` · unplugging the monitor with an open panel leaves the keyboard dead: `keyboard_on` becomes null and stays so.
  Give it to the new active output while `is_keyboard_focusable`.
- [ ] **MF-19** · SUSPECT · `state_manager.cpp:752` (`follow_focus`) · sets the height without stopping an animation that runs on it. Look for a jump.

**Wi-Fi and Bluetooth**
- [x] **MF-20** · FIXED 2026-12-25 on `wifi` · `nm.cpp:552` (`add_and_activate`) · the password copy is not wiped and the message is not marked sensitive. `iwd.cpp:195` does wipe. Use
  `explicit_bzero` and `sd_bus_message_sensitive`.
- [ ] **MF-21** · eye button and dead keys · FIXED 2026-12-25 on `wifi`, paste is open · `src/app/views/text_field.cpp` · no dead keys or compose, no paste, no button to show the password (`docs/FEATURES.md` asks for that one).
  Compose is part of xkbcommon, which is already used.
- [x] **MF-22** · FIXED 2026-12-25 on `wifi` · `cc_wifi.cpp:30`, `:154` · the list ends at 24 networks and does not say so.
- [x] **MF-23** · FIXED 2026-12-25 on `wifi` (watched for Wi-Fi) · `wifi.cpp`, `bluetooth.cpp` · after the system bus is lost, an open page never connects again until it is reopened.

**Sound, music and screen**
- [x] **MF-24** · READ · `src/app/views/sound_view.cpp:187` · only device ids are compared, so a new name, icon or note is not shown.
- [x] **MF-25** · READ · `sound_view.cpp:185`, `src/backend/sysinfo/pipewire.cpp:529` · a row can stay chosen although the switch did not happen. Go back to the real
  default after a short time.
- [ ] **MF-26** · READ · `src/music/media.cpp:241` · when the player connection fails, music is off until a restart and the page keeps the old track.
  Tell the listener before it is cleared, and connect again.
- [ ] **MF-27** · READ · `media.cpp:62` · a cover with the same address is never loaded again: not after a failed download, nor when a player reuses one
  file. Try again on a track change.
- [ ] **MF-28** · READ · `media.cpp:72`, `src/lyricsmpris/detail/mpris.cpp:295` · `data:` covers and WebP or AVIF covers show nothing. At least decode base64 `data:`.
- [ ] **MF-29** · READ · `src/music/spotify_bridge.cpp:512` · if its port was busy at start, it never tries again while the file is unchanged.
- [x] **MF-30** · READ · `src/app/views/timer_view.cpp:910`, `src/app/modes.cpp:40` · turning on Silent while the timer rings does not stop the sound.
- [ ] **MF-31** · READ · `src/backend/sysinfo/backlight.cpp:124`, `:82` · opens the system bus on the frame loop. With two equal backlights, folder order decides.

**Pages**
- [x] **MF-32** · READ · `src/app/views/custom_view.cpp:558` · volume, mute and battery in Glance wait for the refresh, up to an hour. Update on the event.
- [ ] **MF-33** · READ · `custom_view.cpp:380` · a row that is too long drops only the date; the rest is cut on both sides. Drop items by importance.
- [x] **MF-34** · READ · `timer_view.cpp:357` · 90 minutes typed with the hours at 23 becomes 30 without a word. Stop at the longest time.
- [x] **MF-35** · READ · `src/app/views/tools_view.cpp:44` · shows yesterday's date if the pill rests there past midnight.
- [ ] **MF-36** · READ · `src/app/calendars.cpp:106`, `:373`, `src/backend/calendar/feed.cpp:59` · a server that is down (5xx, 429, a login page) reads as a bad link and waits
  30 minutes. Tell "can't be reached" from "wrong link".
- [x] **MF-37** · READ · `src/backend/weather/open_meteo.cpp:201`, `src/app/views/weather_view.cpp:204` · a forecast over about 8 days old calls its last day "Today".
- [ ] **MF-38** · READ · `src/app/wallpapers.cpp:235` · the ring moves to a picture even if the tool failed. Also `:132`: it waits forever for a tool that
  ignores SIGTERM. Kill it after a limit.
- [ ] **MF-39** · READ · `wallpapers.cpp` · thumbnails out of sight stay in memory (up to 500), and a choice waits behind all queued thumbnails. Related: M-146.
- [ ] **MF-40** · READ · `src/backend/app_info.cpp:130`, `custom_view.cpp:505` · reads every `.desktop` file on the frame loop when an id does not match. Move it to
  the worker and remember misses. Related: M-142.

**Config, start and service**
- [ ] **MF-41** · READ · `config.cpp:146` (`watch`) · if inotify fails, it tries and logs on every pass of the loop, with an error number that may be from
  another call. If the folder is replaced, live reload ends for good.
- [x] **MF-42** · READ · `state_manager.cpp:272` (`apply_zone`) · `zone` has no upper limit. A typo can push all windows off the screen.
- [ ] **MF-43** · READ · `config.cpp:90`, `src/backend/effects/glass.cpp:74` · ignore `XDG_CONFIG_HOME`, but `spotify_bridge.cpp:435`, `scripts/spotify-setup.py:76` and `install.sh:24` use it.
  Use one function everywhere, and keep finding the old file.
- [ ] **MF-44** · READ · `src/app/control.cpp:287` · `angland start` says "running" even if the island never answered in 2 s.
- [x] **MF-45** · SUSPECT · `angland.service.in` · "already running" exits with 1 (`main.cpp:45`), and the service then starts again every 2 s, maybe forever. Use an
  exit code with `RestartPreventExitStatus`.
- [ ] **MF-46** · READ · `src/backend/ipc.hpp:23`, `:52` · Hyprland questions on the frame loop can block for up to 1 s each. Related: M-084, M-012.

**Unproven: reproduce or close**
- [ ] **MF-47** · SUSPECT · icons may stay blurry after a scale change until the page is built again. Near M-028 and M-115.
- [ ] **MF-48** · SUSPECT · `src/app/API.cpp:291` · with the screen off, a wanted redraw without a ready output may wake the loop every 16 ms for a while. Measure it.
- [ ] **MF-49** · SUSPECT · `src/backend/sysinfo/upower.cpp:136` · signals that arrive during the first blocking calls may wait until the next message.
- [ ] **MF-50** · READ · `src/backend/sysinfo/power.cpp:103` · without UPower, two batteries are averaged without their size.

---

## Known bugs that are still open
Details are in `missed.md`; these were not checked again. Read the entry before starting, since some may be settled by now.

| First | Then | Last |
| --- | --- | --- |
| **M-016** Bluetooth pairing never asks the user | **M-141** missed notifications cannot be read again | **M-142** SVG-only app icons show a bell |
| **M-147, M-037, M-008** music is over the CPU budget | **M-055** secondary text over bright windows | **M-145** WebP, AVIF and JXL wallpapers missing |
| **M-007, M-106, M-146** memory grows with use | **M-071** volume popup hides camera and mic signs | **M-149** dead settings process |
| **M-012, M-084** slow work on the frame loop | **M-019** missing panel states and forget | **M-144** workspaces only on Hyprland |
| **M-126, M-138** Glance and visualizer CPU | **M-063, M-053** clock and timers after sleep | **M-152, M-154** volume keys at 100 %, over fullscreen |
| **M-021** Vulkan never sleeps on NVIDIA | **M-111** no dark text over bright windows | **M-123** weather misses the network's return |
| | **M-002** blur flash when hiding | **M-124, M-136** the cover fades instead of travelling |
| | **M-115, M-043** monitors with another scale | **M-082, M-083, M-087, M-089** keybinds |
| | **M-056** names cut early | **M-022, M-076** polling while a service is missing |
| | | **M-031, M-032, M-033, M-102, M-112, M-120, M-121, M-150** |

**Trap:** M-101. A scene group without a height forgets where it is. Know this before changing any layout.

**Never tried on real hardware:** M-110, M-113, M-130, M-131, M-140, M-143, M-151, M-153, M-155, M-122, M-105, M-093, M-074, M-054, M-041, M-036.
Only the director can do most of these. Collect them into one short list for them.

## Suggested order
1. **MF-01**, with its test. Small, and it breaks the project's first priority.
2. **MF-02, 04, 05, 13, 20, 23** and **M-016**: one pass over Wi-Fi and Bluetooth on a mock bus.
3. **MF-03, 06, 07, 11, 16, 18**: the state machine and monitors.
4. **MF-08, 09, 10, 12**: small, each on its own.
5. The P3 list by module, then the known ones.

## What this audit did not cover
- **Not read:** all QML pages except where named, `gpu/*`, `utils/*`, `graphics/{renderer,text}`, `effects/swayfx`, `wminfo/{sway,niri,kwin,ext_workspace,detect,probe,wminfo}`,
  `devices/{usb,jack,recent,identify}`, `privacy/{pipewire,detect}`, `calendar/{ics,accounts,status}`, `weather/cache`, `shortcuts/shortcut`, views `drop_motion`, `widgets`,
  `mask` and part of `panel`, and the HTTP and lyrics parts of `lyricsmpris`. Bugs there are still to be found.
- **Not run:** the island, the rig, the settings window, real devices, CPU or memory measurements.
- **Run:** an ASan and UBSan build and all 14 tests, which passed. That was before `audio` and `visuals` were merged, so not on this exact commit.
  And the small program for MF-01, on a scratch folder.
