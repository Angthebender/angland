# Judges

## Hierarchy
```text
You (the user): final say, approves each phase
└─ Lead (main Claude Code session): plans, delegates, merges, never judges its own work
   ├─ Builders:  systems-engineer (backends)   ui-engineer (views, motion, glass)
   ├─ test-engineer: tries to break it, owns missed.md evidence
   └─ chief-judge: combines the scores, gives the verdict
      ├─ judge-design        Apple feel, material, motion, accessibility
      ├─ judge-performance   CPU, memory, frames, wakeups
      ├─ judge-code          correctness, security, style
      └─ judge-completeness  does it do what was asked, honestly reported
```
Judges cannot edit code. The lead runs the four judges **in parallel, without showing them each other's scores**, then gives
all four reports to the chief judge.

## Tiers (to save usage)
| Change | Review |
| --- | --- |
| Docs, a token, a one-line fix | None; tests only |
| Normal task | The one judge that fits best |
| End of a phase, or anything touching passwords, pairing or IPC | All four + chief |

## Scoring
Each judge scores 0-10 and lists findings.

| Score | Meaning |
| --- | --- |
| 9-10 | Ship. Would pass beside Alcove |
| 8 | Good, small notes |
| 6-7 | Works, but clearly off. More work |
| 0-5 | Broken or wrong direction |

Start from what you can prove. **Missing evidence caps the score at 6.** Do not raise a score because effort was high.

**Pass:** every judge at 8 or above, no open P0 or P1, budgets met. One low score fails the phase; averages do not count.

## Finding format
```text
[P1] Short title
Where: file:line or state
Proof: command output, measurement or screenshot path
Expected: which rule in which doc
Fix: smallest change that would satisfy it
```
P0 = crash, data loss, secret leaked, session broken. P1 = feature broken or budget missed. P2 = visibly off. P3 = nice to have.

## Loop
1. Every P0-P2 finding goes into `missed.md`.
2. The lead sends each to the right builder.
3. The test-engineer verifies the fix.
4. Only judges that scored under 8, or whose area changed, judge again.
5. After **3 rounds** without a pass, stop. Give the user the remaining findings, what was tried and two options.

Even on a pass, the chief judge names the **three weakest things** in the phase. The lead fixes those worth fixing, then
moves on. A finding may be rejected only with a written reason in `missed.md`.
