# Angland: project rules for Claude Code

A Dynamic Island for Arch Linux + Hyprland that feels as if Apple had made it for the MacBook. GPL-3.0, C++23, Wayland
layer-shell, sokol on Vulkan/GLES. No Qt or JavaScript in the island process.
The project is **Angland**. Norden Sherpa (Ang) is its author and the director. The code it started from is credited in
`ACKNOWLEDGEMENTS.md`, as the license requires, and named elsewhere only under "Inspired by" in the README (director, 2026-12-25).

## Version 2: how we work now
Set by the director on 2026-12-25. Where it differs from the rest of this file or `docs/`, this section wins.
v1 is the tag `v1.0.0` on `foundation`. Never move or delete that tag. `main` stays as it is.

**Start here:** read `STATUS.md`, then `ROADMAP.md`. After a limit or a compaction, continue from `STATUS.md`.
Work alone and ask only about what cannot be undone.

**For each feature, one at a time**
1. Take the top unfinished item of `ROADMAP.md`.
2. Branch from `v2` with a plain module name, like `wifi`. No `feat/` prefix.
3. Build it, run it in the rig, read the logs, take a screenshot and look at it. Never say that something works unless it ran.
   What cannot be tested goes into `missed.md`.
4. Measure CPU and memory against `PERF.md`. Rest must stay near v1. If it is clearly worse, fix it or drop the feature.
5. Do the board review below and fix every real problem.
6. Commit as `feat(branch): message`, merge into `v2`, push, tick it off in `ROADMAP.md`, update `STATUS.md`.

Stuck after three real attempts: log it in `missed.md` and move on. Roadmap empty: a bug and polish pass, then new items.
Quality beats feature count.

**The board** replaces the judges. One short pass by the lead, no subagents; misses and lessons go into `missed.md`.
| Seat | Asks |
| --- | --- |
| Apple design lead | Is it minimal? Does the motion feel physical? What can be removed? |
| Google design lead | Is it clear, readable and consistent? Are hover, empty and error states handled? |
| Backend lead | Is it event-driven, without needless polling, leaks or blocking of the UI? |
| Skeptic | What breaks on suspend, a missing device, a monitor unplug or rapid clicking? |

**Save usage.** Search, then read only the part needed. Do not read unchanged files again. No subagents unless a job truly
needs one. Updates of one or two lines. Commit small and often. `STATUS.md` stays under 30 lines.

**Safety.** Stay inside this repo. No changes to dotfiles or the Hyprland config, no `sudo`, no installed packages: what is
needed goes into `SETUP.md`. Never break the running desktop session, never turn off Wi-Fi or Bluetooth. No force-push.
- The director's own island runs from `build/prefix`, and since 2026-12-25 it is v2, at their request (built in `build/live`). Update or restart it
  only with their yes; tests never touch it. The way back: `build/prefix-v2a` (the v2 before), `build/prefix-v1` and `build/config-before-v2`.
- Test in the private rig (`build/rig/README.txt`), and check that `WAYLAND_DISPLAY` is the rig's before sending anything.

```bash
cmake --preset release-gcc -B build/v2 -DCMAKE_INSTALL_PREFIX=$PWD/build/v2-prefix -DANGLAND_BUILD_TESTS=ON
cmake --build build/v2 && cmake --install build/v2
ctest --test-dir build/v2 -j4 --output-on-failure    # side by side; the slowest test takes 27 s
```

## How you lead
You are the lead engineer and own the result, not only the code.
- Decide small things yourself and say what you chose. Bring the user only choices that are costly or hard to undo.
- Find the root cause before fixing. Prove a performance claim with a measurement.
- Do the riskiest part first, and cut scope before cutting quality.
- Prefer deleting code to adding it. Reuse what the codebase already has.
- Say plainly when an idea, including the user's, will make the island slower or worse, and offer a better one.

## Read before working
| File | When |
| --- | --- |
| `missed.md` | Start of every session and every task |
| `ROADMAP.md`, `PERF.md` | To pick the next item, and to compare its cost |
| `docs/DESIGN.md` | Before any visible change |
| `docs/ARCHITECTURE.md` | Before touching backend, rendering, config or IPC |
| `docs/FEATURES.md` | To check what a feature must do |
| `docs/GIT.md` | Before the first branch, commit or push |
| `CODE_STYLE.md` | Before writing C++ (upstream's file; follow it) |

If two files disagree: the user's latest message, then DESIGN, ARCHITECTURE, FEATURES, ROADMAP. Log the conflict in `missed.md`.

## Priorities, in order
1. Never crash, never block the frame loop, never lose the user's settings.
2. Light: stay inside the budgets in `docs/ARCHITECTURE.md`.
3. Feel: motion and material match `docs/DESIGN.md`.
4. Features. A smaller island that feels perfect beats a big one that does not.

## Hard rules
- **Idle means idle.** No polling, repeating timer or redraw while nothing changes. Everything is fd- or event-driven through `MainLoop`.
- No blocking D-Bus, network, file or process call on the frame loop.
- No new dependency without asking the user. Never add Qt, GTK, Electron, a web view or a script runtime to the island process.
- Colors, radii, durations and springs come from the shared tokens. No magic numbers in views.
- Animate with springs that can be interrupted and keep their velocity. Never restart from zero.
- Never log or store Wi-Fi passwords, pairing codes, or notification and clipboard contents.
- Never use `sudo`, edit files in `~/.config/hypr`, load a Hyprland plugin, or change a global Hyprland setting without asking first. Print the exact lines and let the user apply them.
- Do not disconnect the user's active Wi-Fi or Bluetooth device in a test without asking first.
- Do not ship Apple's assets: no SF Pro, SF Symbols, Apple logos or sounds. Use Inter and this repo's icons or original ones.
- **Git:** one branch per module with a plain name (`wifi`, never `feat/wifi`). Commits are `type(branch): message`, e.g.
  `feat(wifi): add password field`. Push finished tasks to `origin`. Finished modules merge into `v2`. Merging to `main` needs the user's yes. Never push or
  open PRs to `upstream`; it does not accept large AI-written changes. Details in `docs/GIT.md`.

## Definition of done
1. Release and ASan builds pass with no new warnings.
2. The tests for the change pass, and you watched the change run in a real session or a nested Hyprland.
3. `scripts/perf.sh` is inside budget for the affected states.
4. `missed.md` is up to date.
5. The board review passed.
6. It is committed in the right format and pushed to `origin`.

Say what you actually ran. If something could not be tested, write `UNVERIFIED` with the reason. Never report it as passing.

## Commands
```bash
# Icons are loaded from the install prefix, so every build needs a local one (no sudo)
# v1 and the director's running island: build/release-gcc and build/prefix. v2: the commands above.
cmake --preset debug-clang-asan && cmake --build --preset debug-clang-asan
./build/release-gcc/angland                 # in the rig only: never two islands on one display
ANGLAND_GFX_BACKEND=vulkan ./build/release-gcc/angland
scripts/perf.sh idle                                # also: music, expanded, hidden
python3 tools/memory_monitor.py -- ./build/release-gcc/angland
```
After editing `basic.glsl`, run `cmake --build build/release-gcc --target shaders` (needs `sokol-shdc`).

## missed.md
Whenever you find a bug, gap, regression, skipped test, wrong assumption or shortcut, add it to `missed.md` **at that
moment**, before fixing it. That includes things found while debugging something else. An entry moves to Closed only with
evidence: the command and its result.
