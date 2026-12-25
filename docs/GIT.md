# Git and GitHub

## Remotes
| Remote | Repo | Use |
| --- | --- | --- |
| `origin` | The user's own GitHub repo | Push here |
| `upstream` | The project we started from, see `ACKNOWLEDGEMENTS.md` | Fetch only. Never push or open PRs there |

First-time setup, done by Claude:
```bash
gh auth status                      # if this fails, stop and ask the user to run: gh auth login
git remote rename origin upstream   # only if origin still points at the original
git remote set-url --push upstream DISABLED
git config core.hooksPath .githooks
git switch main
gh repo create angland --private --source=. --remote=origin
git add CLAUDE.md PROMPT.md missed.md docs .claude .githooks scripts/perf.sh
git commit -m "docs(main): add project rules, plan and judges"
git push -u origin main
```
If the name `angland` is taken, ask for another. Never overwrite an existing repo. The repo starts private; only the user
makes it public. Keep `LICENSE` and the upstream credit.

## Branches
One branch per module, named after the module. Lowercase, one plain name. **No prefix and no slash.**

| Right | Wrong |
| --- | --- |
| `wifi` | `feat/wifi`, `feature/wifi`, `phase-5`, `Wi-Fi` |

Names: `baseline` `config` `ipc` `activities` `tests` `motion` `glass` `settings` `music` `visualizer` `hud` `wifi`
`bluetooth` `power` `notifications` `timer` `privacy` `calendar` `weather` `clipboard` `shelf` `launcher` `polish`.
Add a name when a new module needs one. A phase usually has several branches.

## Commits
`type(branch): what changed`. The brackets always hold the current branch.
```text
feat(wifi): add password field with reveal button
fix(wifi): stop spinner after a failed join
perf(visualizer): stop capture when music is paused
```
- Types: `feat` new behavior, `fix` a bug, `perf`, `refactor`, `test`, `docs`, `chore`.
- One change per commit. Present tense, lowercase, under 72 characters. Explain *why* in the body when it is not obvious.
- Every commit builds. `missed.md` changes go in the same commit as the work.
- No co-author or attribution lines: the director is the only contributor.
- `.githooks/commit-msg` enforces the format. Never skip it with `--no-verify`.

## Flow
1. `git switch main && git pull --ff-only && git switch -c wifi`
2. Commit as you go. Push after every finished task: `git push -u origin wifi`.
3. When the module is done and tested, open a PR into `main` with `gh pr create`: what changed, how it was tested, perf
   before and after, screenshots, what is UNVERIFIED.
4. Merge only after the required review passes and the user says yes: `gh pr merge --merge --delete-branch`.
5. Never commit product code to `main`. Never force-push (the director had it done on 2026-12-25 only, to leave out
   the history from before Angland and the attribution lines). Never delete unmerged work.
6. Before every push, read the diff for passwords, tokens, SSIDs, private paths and screenshots with personal content.
7. If a module needs another unmerged branch, merge that one first. Do not stack branches.
