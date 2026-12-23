# Angland: project rules for Claude Code

A Dynamic Island for Arch Linux + Hyprland that feels as if Apple had made it for the MacBook. GPL-3.0, C++23, Wayland
layer-shell, sokol on Vulkan/GLES. No Qt or JavaScript in the island process.
The project is **Angland**. Norden Sherpa (Ang) is its author and the director. The code it started from is credited in
`ACKNOWLEDGEMENTS.md`, as the license requires, and named nowhere else in what we ship.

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
| `docs/PLAN.md` | To find the current phase and its gate |
| `docs/DESIGN.md` | Before any visible change |
| `docs/ARCHITECTURE.md` | Before touching backend, rendering, config or IPC |
| `docs/FEATURES.md` | To check what a feature must do |
| `docs/JUDGES.md` | Before running a review |
| `docs/GIT.md` | Before the first branch, commit or push |
| `CODE_STYLE.md` | Before writing C++ (upstream's file; follow it) |

If two files disagree: the user's latest message, then DESIGN, ARCHITECTURE, FEATURES, PLAN. Log the conflict in `missed.md`.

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
  `feat(wifi): add password field`. Push finished tasks to `origin`. Merging to `main` needs the user's yes. Never push or
  open PRs to `upstream`; it does not accept large AI-written changes. Details in `docs/GIT.md`.

## Definition of done
1. Release and ASan builds pass with no new warnings.
2. The tests for the change pass, and you watched the change run in a real session or a nested Hyprland.
3. `scripts/perf.sh` is inside budget for the affected states.
4. `missed.md` is up to date.
5. The judge tier required by `docs/JUDGES.md` passed.
6. It is committed in the right format and pushed to `origin`.

Say what you actually ran. If something could not be tested, write `UNVERIFIED` with the reason. Never report it as passing.

## Commands
```bash
# Icons are loaded from the install prefix, so build with a local one and install into it (no sudo)
cmake --preset release-gcc -DCMAKE_INSTALL_PREFIX=$PWD/build/prefix && cmake --build --preset release-gcc
cmake --install build/release-gcc
cmake --preset debug-clang-asan && cmake --build --preset debug-clang-asan
systemctl --user stop angland tide-island   # never run two islands at once
./build/release-gcc/angland
ANGLAND_GFX_BACKEND=vulkan ./build/release-gcc/angland
scripts/perf.sh idle                                # also: music, expanded, hidden
python3 tools/memory_monitor.py -- ./build/release-gcc/angland
```
After editing `basic.glsl`, run `cmake --build build/release-gcc --target shaders` (needs `sokol-shdc`).

## missed.md
Whenever you find a bug, gap, regression, skipped test, wrong assumption or shortcut, add it to `missed.md` **at that
moment**, before fixing it. That includes things found while debugging something else. Only the test-engineer or a judge
may move an entry to Closed, and only with evidence.
