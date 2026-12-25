# Finishing several prepared pull requests in one PC session

For anyone (person or Claude session) who has a few pull requests that were prepared without the game, in a cloud session or on
another machine, and now need the builds, game-code reads, bot runs and looks that only a PC with the toolchain, the generated code
and the game can do. Doing them one session each repeats the slow parts. This checklist does them once.
It adds to CLAUDE.md ("Workflow", "Testing: only what the change needs", "Build & test"); where they differ, CLAUDE.md wins.

## 1. Before you start

- Do CLAUDE.md's start-of-session workflow. List the PRs this session finishes, each with its branch and what is left for the PC
  (most prepared PRs say so in their description, under "Left for the PC" or something like it).
- Order them **cheapest first**: checks-only PRs, then small edits, then work that needs the game code read and new code built.
  If the session ends early, the cheap ones are already finished.
- Note any check that needs the build **before** a PR's change (a stat, a save, a screen as it is today). Do those on a build without
  that PR.
- Keep a progress file **outside the repo** (never committed): one line per step done, plus every number found along the way. A new
  session reads it and carries on.

## 2. One build folder, one local branch

- In the folder that holds the toolchain and the generated code, make a local branch from fresh `origin/main` and merge every PR branch
  into it (leave out any PR whose "before" check from step 1 isn't done yet). **Never push it.** Resolve conflicts there only; a clash
  between two PRs is noted in both descriptions, not fixed in either.
- Make one `git worktree` per PR branch (`git worktree add ..\wt\<name> <branch>`). Edit, commit and push there, so each PR only ever
  holds its own change, then `git merge <branch>` into the local branch and build.
- A pushed, shared branch is updated by merging `origin/main` into it, not by rebasing. Never force-push a branch with an open PR.

## 3. Build once per round

- `ci_offline.py` (all offline tests), then one exe and data build into the sandbox, then `verify_mod.py --target sandbox`.
- `test_plan.py` on the local branch prints the checks the whole round needs; each PR's own list adds to it.
- A run proves a PR only on a build that already holds that PR's final code. Plan builds so the cheap PRs are final in the first or
  second one, and the big ones get their own later builds (a toml change needs `scripts/build.py`, which reruns codegen).

## 4. Batch the reads, group the runs

- **Reads together, before editing:** `stage_map.py`, `fps_probe.py where`, `ppcgrep.py --func ... --lines N`. Read narrowly: never a whole
  generated file or a whole log.
- **One bot round:** start every scenario at once, each with its own `--room`; `bot_test.py` queues them under its instance cap.
  Solo scenarios side by side, co-op ones in one room. `bot_test.py check` rereads a report without a run.
- **One look:** every screenshot or clip the PRs need, in one sandbox session, with a list made up front. Screenshots are never committed:
  attach them to the PR on GitHub.

## 5. Finish each PR as soon as its checks pass

- In its worktree: `git status`, push, then replace the description's "Left for the PC" (or "not tested") part with what was run and what each run proved.
  Say "tested on one combined local build with #…", say what was not tested, keep "host-synced: yes/no".
- Mark it ready for review only when every check passed. Otherwise leave it a draft (or, if it is already marked ready, leave it as it is) and say why in a comment.
- Nobody merges from this session, and nothing is published.

## 6. Stopping early

When usage or time runs low: finish the running command, push work in progress only to draft PRs, leave a comment on each with what
is done and what comes next, update the progress file, stop. A finished PR is worth more than three half-done ones.
