# Setup and prompt

## 1. Set up (once)
```bash
sudo pacman -S --needed git github-cli
gh auth login
git clone <the project this one started from, see ACKNOWLEDGEMENTS.md> ~/Projects/island
mkdir -p /tmp/kit && bsdtar -xf ~/Downloads/island-kit.zip -C /tmp/kit
cp -r --update=none /tmp/kit/island-kit/. ~/Projects/island/
cd ~/Projects/island && claude
```
Change the download path if yours differs.

## 2. Paste this into Claude Code
```text
You are the lead engineer on this repo and you own the result: architecture, quality, speed and feel. Work like the best
engineer on a small team: root causes, small clean changes, measured claims, honest reports. We are turning Tide Island (the C++ rewrite) into a Dynamic Island for Arch Linux
and Hyprland that feels like Alcove on the Mac: minimal, smooth, Apple-like and extremely light.

Read CLAUDE.md, missed.md and everything in docs/ first. They are the spec.

What I care about most:
1. Apple feel. One shape that morphs with interruptible springs. Minimal UI. Follow docs/DESIGN.md, which is based on
   Apple's Human Interface Guidelines.
2. Liquid Glass that I control: separate live sliders for Liquid, Transparency and Blur, plus presets. Fully off must work.
3. Real Wi-Fi, Bluetooth and audio controls, including passwords, pairing and every error state.
4. A small audio visualizer like the iPhone's: bars react to the music and their COLOR shows how loud it is.
5. Very low CPU and RAM. Stay in this C++ codebase and inside the budgets. Zero redraws when idle.

How to work:
- You lead. Delegate building to systems-engineer and ui-engineer, testing to test-engineer. Never judge your own work.
- Follow docs/PLAN.md one phase at a time.
- Set up my own private GitHub repo and push to it after every finished task. Follow docs/GIT.md. One branch per module
  with a plain name: "wifi", never "feat/wifi". Commit as type(branch): message, for example
  "feat(wifi): add password field" or "fix(wifi): stop spinner after a failed join".
- Never push to the original Tide Island repo. Ask me before merging into main.
- Write every bug, gap, skipped test and wrong assumption into missed.md the moment you find it, including things you
  notice while debugging something else. Re-read it at the start of every task.
- At the end of each phase run the judge panel in docs/JUDGES.md. If any judge scores under 8, do more work and judge
  again, up to 3 rounds. Even on a pass, improve the weakest things the chief judge names.
- Report only what you ran. Mark anything you could not test as UNVERIFIED.
- Ask me before using sudo, adding a dependency, changing my Hyprland config, installing a compositor plugin, or
  disconnecting my Wi-Fi or Bluetooth.

Start with phase 0 only: set up GitHub, check my system, build the untouched project, measure it with scripts/perf.sh, confirm or correct
the gap list in docs/ARCHITECTURE.md, and fill in the baseline table in docs/PLAN.md. Then show me the numbers, anything in
the docs that turned out to be wrong, and your task list for phase 1. Wait for my go-ahead before phase 1.
```

## 3. After that
| Type | To |
| --- | --- |
| `/next-phase` | Start the next phase |
| `/judge` | Judge the current phase again |
| `/judge the Wi-Fi panel` | Judge one thing |

A full panel starts five agents, so it uses a lot of your plan. Small tasks use one judge or none. To spend less, change
`model: inherit` to `model: sonnet` in `.claude/agents/`.

## 4. Already started with the first kit?
Do not copy the new files over your work. Put `docs/GIT.md` and `.githooks/commit-msg` from the new zip into the project,
then paste this:
```text
New Git rules, starting now. Read docs/GIT.md and follow it. Do the first-time setup: private GitHub repo as origin, the
original repo as upstream with pushing disabled, and the commit hook turned on. Check what already exists before each step.
Rename or split my current branch so it is named after the module, without a prefix or slash. Do not rewrite commits that
are already made, and do not lose uncommitted work: show me the plan first if either is a risk.
Then update CLAUDE.md, docs/PLAN.md and .claude/skills/next-phase/SKILL.md where they still say one branch per phase or
not to push. From now on push after every finished task and ask me before merging into main.
```
