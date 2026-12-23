---
name: next-phase
description: Start or continue the next phase of docs/PLAN.md.
disable-model-invocation: true
---

1. Read `missed.md`, `docs/PLAN.md` and the docs that phase needs. Confirm the previous phase passed; if not, continue it.
2. Fix open P0 and P1 entries first.
3. Create the first module's branch as described in `docs/GIT.md`. Write the task list into PLAN.md and show it in a few lines.
4. Ask only what blocks the work. Otherwise begin.
5. For each task: builder, then test-engineer, then the review tier in `docs/JUDGES.md`, then commit and push.
   Open a PR when a module is complete, then branch the next module from an up-to-date `main`.
6. At the end run the steps in `.claude/skills/judge/SKILL.md`.
7. Update "Current phase" only after a PASS and the user's go-ahead.

Extra instructions: $ARGUMENTS
