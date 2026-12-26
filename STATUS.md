# Status

**Branch:** `v2` (from `foundation` at v1.0.0). Read `CLAUDE.md`, section "Version 2", for the rules.

**Done**
- v1.0.0 tagged and pushed; baseline in `PERF.md`, plan in `ROADMAP.md`, rules in `CLAUDE.md`
- 1 `scroll`: volume and mute on the pill, rubber stretch on pill and sliders
- 2 `fullscreen`: makes way for films and games, alerts still come through. 3 `audio`: Sound page with outputs, microphones and mute
- `visuals`: UI review (M-156). 4 `player`: traced, no code change (M-147)
- `config`, `notifications`, `pages`, `osd`, 5 `inbox`, 5a: safe settings, wallpaper folder, weather city, volume bar, messages, cameras
- 5c `monitor`: Activity page with CPU, memory in % or GB, programs, and Quit
- 5d `plugins`: `docs/PLUGINS.md`, samples in `plugins/`, a page in Settings
- 5g `enterprise`: login networks and sign-in pages; test with `build/rig/wifi.sh` and `tools/mock_network_manager.py`
- 5b `events`: `events.json`, `src/backend/calendar/own.*`, `event_editor.*`; test with `build/rig/events.sh`
- 5f `readme`: pictures and video in `docs/images`, stills made with `build/rig/studio`, the film with `build/rig/film2` (setup.sh, shoot.sh, edit.py)
- 6 `wifi`: every state, forget, eye button, lost bus; test with `build/rig/wifi_page.sh BIN PART`. `video`: the new film
- 7 `bluetooth`: asks before it pairs, forget, every state; test with `build/rig/bt_page.sh BIN PART` and `tools/mock_bluez.py`
- `brightness`, `session`, `launcher` (director, 2026-12-26): scroll on the sun in Glance; power menu with Black Screen; apps with sums.
  Test with `build/rig/bright.sh`, `power.sh BIN press|dark` (never without its stand-in for logind) and `apps.sh BIN main|launch`
- 5e `polish`: 17 entries of `misfits.md`; test with `build/rig/polish.sh`

**Next:** 8 `shelf`: drop files on the pill, drag them out later

**Good to know**
- The director's island runs v2 from `build/prefix` (source `build/live-src`, build `build/live`): update it only with their yes. Work uses `build/v2`, `build/v2-prefix`.
- Test rig: `build/rig/up.sh NAME`, `. build/rig/enter.sh NAME`, `build/rig/isl.sh BINARY`, `build/rig/down.sh NAME`.
- Sanitizer build: `build/v2-asan`, started from there, never installed (M-173). Its log always shows five leaked blocks from system libraries (M-128).
- `up.sh` empties the rig folder. `studio.sh up` must leave one monitor on, else the virtual mouse lands on the other one.
- Commits carry no co-author or attribution line.
- The goal ends only when a file named `STOP` exists in the repo root.
