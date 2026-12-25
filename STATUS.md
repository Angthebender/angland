# Status

**Branch:** `v2` (from `foundation` at v1.0.0). Read `CLAUDE.md`, section "Version 2", for the rules.

**Done**
- v1.0.0 tagged and pushed; baseline in `PERF.md`
- Plan in `ROADMAP.md`, rules in `CLAUDE.md`

**Next:** roadmap item 1, branch `scroll`

**Good to know**
- The director's island runs from `build/prefix`: never install there. v2 uses `build/v2` and `build/v2-prefix`.
- Test rig: `build/rig/up.sh NAME`, `. build/rig/NAME/env.sh`, `build/rig/isl.sh BINARY`, `build/rig/down.sh NAME`.
- Commits carry no co-author or attribution line.
- The goal ends only when a file named `STOP` exists in the repo root.
