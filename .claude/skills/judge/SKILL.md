---
name: judge
description: Run the judge panel on the current phase or a named task, then work through what it finds.
disable-model-invocation: true
---

Review: $ARGUMENTS (if empty, the current phase in `docs/PLAN.md`).

1. Have the test-engineer finish its report. Stop if the build is broken.
2. Start judge-design, judge-performance, judge-code and judge-completeness in parallel. Give each the diff range, the
   phase, the test report and screenshot paths. Do not tell them what score you expect or what the others said.
   Run performance measurements while nothing else is building: if needed, run judge-performance alone first.
3. Give all four reports to chief-judge.
4. Log every P0-P2 finding in `missed.md`.
5. On MORE WORK: delegate fixes, have the test-engineer verify, rerun the judges the chief named. Three rounds at most.
6. Show the user the verdict, scores, what was fixed and what is still open. Then wait.
