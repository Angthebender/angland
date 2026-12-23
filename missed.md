# missed.md

Everything that was missed, broken, skipped or assumed. Add an entry the moment you find it. Newest first.

**Rules**
- One entry per problem. Search first; if it came back, reopen the old entry and add "Regressed".
- Close only with evidence: the command and its result. "Looks fine" is not evidence.
- Closing is done by the test-engineer or a judge, not by whoever wrote the fix.
- When the same kind of mistake happens twice, add a line to **Lessons** and a test.

**Severity:** P0 crash, data loss, secret leak · P1 broken feature or budget · P2 visibly off · P3 nice to have
**Type:** bug · gap · regression · perf · design · untested · assumption

## Template
```text
### M-000 · P2 · bug · short title
Found: date, by whom, while doing what
Where: file:line or state
What happens / what should happen:
Cause:
Fix: commit
Evidence:
```

## Open

### M-006 · P2 · assumption · hyprglass can be tuned live for one layer
Found: planning, from its README only
What should happen: slider changes reach the island's preset through `hyprctl eval`. Not tested. Settle in the phase 3 spike.

### M-005 · P2 · gap · visualizer cannot show loudness
Where: `src/backend/sysinfo/spectrum.cpp`
Bands are scaled against their own average, so quiet and loud songs look the same. Needs a separate RMS reading.

### M-004 · P2 · gap · Night toggle has no effect; Silent likely the same
Where: `src/app/views/control_center.cpp`, `Id::Night`, `Id::Mute`
The click handler only updates the toggle, and no night-light code was found in `src`. Confirm by running it.

### M-003 · P2 · design · default tint fails the readability floor
Where: `src/config/config.hpp`, `color{"#00000044"}`
27 % black. White text on a white window is unreadable; DESIGN section 6 asks for a 54 % floor.

### M-002 · P2 · gap · full-surface blur flash when hiding
Known Hyprland issue #16073. Clear the blur region before the island leaves the screen, then test it.

### M-001 · P1 · untested · base has not been built or measured on this machine
Budgets are targets, not measurements, until phase 0 is done.

## Closed

## Lessons
