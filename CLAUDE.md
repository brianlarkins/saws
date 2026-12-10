# CLAUDE.md — SAWS / LAWS working state

## Project
Scioto-derived task collections on OpenSHMEM (`libtc`), with two queues:
**SDC** (lock-based split deferred-copy, the baseline) and **SAWS** (single-atomic
steal claims, ICPP'21). Current research: **LAWS**, locality-aware work stealing
on top of SAWS, developed on the **`laws`** branch (created from `master` on
2026-11-18).

The design lives in `<docs>/laws-design` (see its `CLAUDE.md`, and
`laws-directions.pdf` for the full plan; `<docs>` and other names are explained below). This file tracks code and progress.
Keep both current; either folder should be a valid starting point.

**Prior work is in `notes/experiments.md`:** every completed experiment (E0 through e3r) with its setup, job IDs, inputs, and
results, and the PI decisions made along the way, in order. Read it when you need an earlier job or result, or why a default
or decision is what it is. This file keeps only what is current: code, how to run things, standing decisions, and open work.
Since draft v0.7 the design doc has numbered definitions, each followed by its motivation, for every
term, symbol, and policy name used here (occupancy, ρ, peeks, lp<p>, laws<p>, the pk and e suffixes, …),
and a notation table after its contents. Use those names, and add a definition there for any new policy variant.
Since draft v0.15 (2026-12-10) the design doc runs background, hypotheses (H0–H5 with where each stands, §6), mechanisms and
policies (§8–9), experiments (§10–14), and open questions (§15), then an appendix: A, resolved questions (v0.14 on), and B,
negative results; its `CLAUDE.md` has
the full map.

Related: `<docs>/saws` (ICPP'21 paper), `saws-gpu` (GPU SAWS, PI's `~/research/saws-gpu`;
Thrust B there is the GPU counterpart of LAWS).

## People, paths, and asking for help (PI, 2026-12-08)
- **Two people use Claude on this project:** Brian Larkins (**the PI**) and **Remy**, an undergraduate student. Both work in this repo
  and in the design docs. If it isn't clear whose session this is, ask (`git config user.name` is a hint). Write "the PI" or "Remy",
  not "the user", in notes that both will read.
- **Decisions.** Decisions marked "PI, <date>" bind every session, Remy's included. Implementation choices are fine in either session.
  A change to an approved design, the experiment plan, the reference set, or a conclusion in the design doc goes to the PI first:
  add it to the design doc's "Questions for you" list (say who raised it), or tell Remy to raise it.
- **Paths differ per person.** These files name locations relative to two repositories, not anyone's home directory:

  | name | what | remote | PI's checkout |
  |---|---|---|---|
  | `<saws>` | this repo: libtc, apps, run scripts, project state | `git@github.com:brianlarkins/saws.git`, branch `laws` | `~/research/saws` |
  | `<docs>` | docs repo; the LAWS design is `<docs>/laws-design` | `git@github.com:brianlarkins/docs.git` (private), branch `laws` | `~/research/docs` |
  | `$E0_ROOT` | per-person tree on lotus: sources, builds, jobs, results | none | `/home/brian/laws` |

  On the PI's Mac `~/research` is a symlink into Dropbox. Older entries below say `~/research/...` or `~/laws/...`: read them as
  `<saws>`, `<docs>`, or that person's `$E0_ROOT`. Find the sibling repo next to this one, or ask where it is; don't create `~/research`.
  `~/research/saws-gpu` (GPU SAWS) and `<docs>/saws` (the ICPP'21 paper) may exist only on the PI's machine.
- **Lotus is per person.** `ssh lotus` is an ssh alias; each person logs in with their own account. The run scripts default to
  `E0_ROOT=$HOME/laws`, so builds, jobs, and results never collide. Don't write into the other person's `$E0_ROOT`. The PI's results
  can be read by full path, `/home/brian/laws/results/<suite>/` (the home directory itself can't be listed). The site's default
  `openshmem` module is SOS-xpmem for every account, and `runs/e0/env.sh` loads it explicitly. When you log jobs below, give the
  account (e.g. "jobs 29182–29184, brian"), because their results live under that account's `$E0_ROOT`.
- **This repo is public on GitHub** (the docs repo is private). Keep anything that shouldn't be public, such as unpublished drafts
  or other people's details, in `<docs>`.
- **One branch, coordinated by people (PI, 2026-12-08).** The PI and Remy both commit straight to `laws`, in this repo and in
  `<docs>`. They coordinate between themselves to avoid conflicts over lotus nodes and over edits. A session's part:
  - Pull (`git pull --rebase`) before starting work and again before pushing, and push small commits soon after making them.
  - If a pull conflicts with the other person's work, stop and say so; don't resolve their changes on your own. The one
    exception is the design PDF: rebuild it from the merged `.tex`.
  - Before submitting multi-node jobs, check `squeue` for the other person's jobs and say if yours would compete with theirs.
  - Date status entries and say whose they are. Keep in-flight work (running jobs, uncommitted code, side builds) listed here,
    so the other session doesn't redo or clobber it.
- **Ask for what you need.** If clean progress needs a tool, access, data, or a decision you don't have, tell whoever you're working
  with (the PI or Remy) exactly what is missing, and don't work around it. Examples: a clone of the other repo, a lotus account or ssh
  alias, GitHub access, the other person's results, a TeX install, or a choice only the PI can make. Never fill a gap with numbers from
  memory or a guess: quoted results come from runs.

## Branches
- `laws` — active work, pushed to `origin/laws`. The PI and Remy both commit straight to it (PI, 2026-12-08).
- `locality_alt`, `origin/locality` — 2024 student prototype (SDC-based, node-root
  byte flags, first-fit target). Reference only; see table 1 of the design PDF.
- `gpu_saws`, `old-collectives` — unrelated or older.

## Code map (libtc)
- `saws_shrb.{c,h}` — SAWS queue. `steal_val` packs asteals:24 | valid:2 |
  itasks:19 | tail:19. A steal is `fetch_add(1<<40)` + `getmem_nbi` + `quiet` +
  `atomic_add` into a per-epoch completion array. There are 2 epochs. The owner's
  release and reacquire are also SHMEM atomics on its own word (HCA loopback).
- `collection-saws.c` / `collection-sdc.c` — get_buf loops, progress, stats.
- `common.c` — target selection (random / round robin), `gtc_steal_tail`,
  `gtc_try_steal_tail` (SDC's default path), stats (`gtc_print_stats`).
- `init.c` — `gtc_init`. Rank 0 prints `SCIOTO build/shmem/onnode/nodes/timing` provenance
  lines (libtc rev, SOS install, libsma path, UCX version, shared-team size, shmem_ptr,
  node layout, timer mode). `gtc_ldbal_cfg_env` applies `GTC_TARGET` and related overrides.
- `laws.c` (E2) — node work bitmap (owner-only bits), `gtc_laws_select` (bitmap, then remote bitmaps,
  then a blind probe; E2c adds a far share, `laws_near_pct`), `gtc_laws_eager_clear` (E2c). SAWS peeks are in
  `saws_shrb_pop_n_tail_impl`.
- `locality.{c,h}` (E1) — node membership from host-name hashes (works for any placement and
  build; cross-checked against `SHMEM_TEAM_SHARED`), `_c->loc` (node id, node_pes, node_of[],
  ptr_ok, node team when placement is block), `gtc_is_near(pe)`, random near/far peers, and
  `gtc_near_ptr_table(symaddr)`. `GTC_DEBUG_LOCALITY=1` prints per-rank start-up stages.
- `laws_shrb.{c,h}` + `collection-laws.c` (E3, M2) — the **two-door queue** `GtcQueueLAWS` (design doc §8.3, notes §8.3.7).
  Far door = SAWS's `steal_val`/completion arrays (SHMEM domain); near door = `near_sv` + `ncompleted[2]` (CPU domain,
  node-mates via `shmem_ptr`), each on its own cache lines. Ring `tail ≤ fsplit ≤ split`. Owner ops: release (far share
  max(1,⌈ρr⌉)), near reacquire (CPU only), collapse + SAWS far reacquire, refill, re-split, maintenance check (every
  `GTC_LAWS_POLL` progress calls while a door is live). Ring is 2× the request when ρ < 1. ρ = 1 never touches the near door.
  `GTC_LAWS_CHECK=1` verifies invariants at every owner op (tests only). **Near-bit refresh** (commit `0ead7e4`; default off again after e3r):
  `gtc_progress_laws` calls `laws_shrb_near_refresh` while the owner's near bit is set, clearing it as soon as the near door is drained. Door-aware selection: `gtc_laws_select_doors` in
  `laws.c`; bitmaps word [0] = B_far (= SAWS's bit, the word other nodes read), word [1] = B_near.
- Apps: `examples/uts` (`-Q B|H|L`), `examples/bpc` (`-B|-H|-L`), `examples/madness`
  (`-B|-H|-L`); tests `tests/test-tasktree{,-twotc}` (`-B|-H|-L`). B = SDC, H = SAWS, L = two-door.
  Tests: `test-laws [-L]`, `test-laws-shrb` (E3.0/E3.1: scripted unit test + randomized exactly-once stress, `-c k` = only every
  k-th PE creates tasks). `runs/e3/validate.sh` runs the E3.1 matrix.

## Lotus (cluster)
- `ssh lotus`. Compute nodes: 2 × EPYC 7352 (48 cores, 2 NUMA, 16 CCX of 3), EDR IB, 44 nodes
  (about 43 active). Large jobs preempt OSG jobs, so full-machine runs are allowed (PI).
- Default `module load openshmem` = **`openshmem/SOS-xpmem`**
  (`/opt/tools/modules/sandia-openshmem-xpmem`, SOS 1.5.3, UCX 1.20.1 + XPMEM).
  `openshmem/SOS-main` is the old UCX-only build, used for comparison. Do not use
  `~/opt/sos-xpmem` or `~/src/SOS-xpmem`.
- Modules: `gnu14 hwloc pmix ucx openshmem/...`. Launch with
  `srun --mpi=pmix --cpu-bind=cores` (the old scripts' `--mpi=pmi2` is wrong now).
- In Slurm jobs, `/etc/profile.d/lmod.sh` is a no-op, and jobs submitted from the
  user's zsh have no bash `module`. `runs/e0/env.sh` initializes Lmod itself.
- `~/saws` on lotus is an older checkout (branch `locality`, local edits). Leave it alone.
  LAWS work uses `~/laws`.

## Running experiments
Workflow:
```
rsync -a --delete --exclude .DS_Store <saws>/ lotus:laws/src/      # from your machine; lotus:laws = your $E0_ROOT
ssh lotus 'cd ~/laws/src && bash runs/e0/build.sh xpmem && bash runs/e0/build.sh main'
ssh lotus 'cd ~/laws/src && bash runs/e0/gen.sh <suite> [nodes...]'  # → ~/laws/jobs/<suite>/
ssh lotus 'for f in ~/laws/jobs/<suite>/*.sh; do sbatch $f; done'
# results: lotus:~/laws/results/<suite>/<input>.<variant>.<policy>.<queue>.<npes>.<rep>.out (no <policy> before E1)
```
Suites (smoke, small, scale, e0b, e1, …, e3r) and policy names (`laws50ep256-nf-r50` and the like) are documented in the
header of `runs/e0/gen.sh`.

Parse: `rsync -a lotus:laws/results/<suite>/ <dir>/ && python3 runs/e0/parse.py <dir> [--csv f]`
prints medians per (input, npes, variant, queue) and lists failed or incomplete runs.

Inputs (PI): UTS small = T1L/T1XL, scaling = T1XXL (≤ 8 nodes) and T1WL (≥ 8 nodes);
MADNESS small = `-t 10e-6`, scaling = `-t 10e-9`; BPC scaling = `-d 500 -n 8192 -b`
(ICPP'21); BPC small = `-d 100 -n 1024 -b` (my choice).
**MADNESS is off the critical path** (PI, 2026-11-18): it has large compute-heavy tasks and
is unlikely to benefit from cheaper steals, and bitrot is possible (treat
very long runs as a likely benchmark bug). It is kept only in the small suite as a
regression check; `E0_MADNESS=1 gen.sh scale` re-enables it. Earlier one-node times: T1WL about 36 min,
BPC d500 about 7 min, MADNESS 10e-9 about 2 min. Hence no T1WL below 8 nodes. The scale suite
stops at 32 nodes to avoid holding the whole cluster.

**LAWS reference set (accepted by the PI, 2026-11-18):** steal-bound runs use **UTS T3XXL** (4–32
nodes), **UTS T3WL** (16–32), and **BPC fine** (`-d 2000 -n 1024 -p 0.1 -c 0.5 -b`, 4–32). Controls,
which LAWS must not slow down, are **UTS T1WL** and **BPC d500** (`-d 500 -n 8192 -b`).

What past runs teach (details in `notes/experiments.md`):
- Compare variants within one suite, on one allocation. Baselines move between allocations: lp50pk on BPC fine at 32–40
  nodes was 9–12% slower in E2c than in E2, and SAWS laws50ep256 at 1536 PEs has been slow in every allocation since e3s.
  BPC fine is noisy (rep spreads up to 11% at 1536 PEs in e3n); check whether reps overlap before calling a difference.
- Per-task-path work is never free, and T1WL is the control that shows it: timers there cost about 7% on UTS (E0), checking
  the owner bit on every progress call +1.1% (job 28525), the lazy check every 16 calls +0.4–0.5% (e2p), and the near-bit
  refresh +3.4% (e3r).

On lotus:
- Builds (account brian): `~/laws/src` and `~/laws/build-xpmem` are rev `31f7f8fdb2` (refresh off by default), validated by
  job 29228 (1 node, 163/163). The side builds `~/laws/build-xpmem-e3`, `-e3b`, and `-e3c` hold the older states that finished
  suites used (see the notes); `E0_BUILD_SUFFIX=-e3c` (for example) selects one in `env.sh`, `build.sh`, and the job scripts.
  Each build so far was validated with `runs/e3/validate.sh` (1 node; exits non-zero on any failure) before suites ran on it.
  Don't rebuild a build dir while a job uses it.
- Job scripts give every run a time limit (`E0_STEP_MIN`, default 15 min) and a start-up hang watchdog: if no `SCIOTO build`
  line appears within `E0_HANG_SEC` (90 s), the step is killed and retried once, and the file records `# start-up hang on try N`.
- **Known SOS issue:** with `--distribution=cyclic`, start-up hangs intermittently inside the first `shmem_malloc` after
  `shmem_init` (before any libtc logic). Use block placement (the default).

## Runtime switches and stats
- Environment switches, with their ranges, are documented at `gtc_ldbal_cfg_env` in `libtc/init.c`. They override the
  application's config at `gtc_create`, and bad values abort. Library defaults: `GTC_TARGET` random, `GTC_LOCAL_PCT` 75,
  `GTC_SWEEP_FAR` 16, `GTC_NEAR_PEEK` 0, `GTC_FAR_DIR` 1, `GTC_FAR_DIR_TRIES` 2, `GTC_LAWS_POLL` 16 (runs use 256: the `p256`
  policy names), `GTC_LAWS_NEAR_PCT` 100, `GTC_LAWS_EAGER` 0, `GTC_LAWS_RHO` 0.5, `GTC_LAWS_DOORS` near-first,
  `GTC_LAWS_REFILL` and `GTC_LAWS_RESPLIT` 1, `GTC_LAWS_NEAR_FRESH` 0.
- Other switches: `GTC_FULL_TIMING=1` turns the per-task-path timers back on (off by default; no rebuild), `GTC_LAWS_CHECK=1`
  verifies the two-door invariants at every owner op (tests only), `GTC_LAWS_FAR_SYNC=1` adds a `shmem_quiet` after each far
  publish (experiment; off), and `GTC_DEBUG_LOCALITY=1` prints per-rank start-up stages. `GTC_TARGET=laws` falls back to random,
  with a warning, without SAWS or `shmem_ptr` (as on SOS-main).
- Stats: besides the queue's gstats, the output has `: steal ops` (`common.c`), `: steal scope near … | far … | target <policy>`,
  `: laws bitmap reads …` (peeks, remote bitmaps, bit writes, occupancy buckets, near skip, eager clears, dry with bit), and the
  two-door `: laws2` line (`collection-laws.c`; fallback and refresh counters at its end). `runs/e0/parse.py` parses all of them.

## Standing decisions (PI)
These bind every session (see "Decisions" above). The measurements behind them are in `notes/experiments.md`.
- **2026-11-18:** MADNESS is off the critical path, and the reference set is as above. E2b (remote bitmap reads) is in; if
  results disappoint and hot-spotting at node leaders is suspected, back off to M1 (`GTC_FAR_DIR=0`). Bitmap bits are
  **owner-only** (no initiator writes). **SDC is left alone** (the bitmap over SDC may come later as an ablation). Full-machine
  runs on lotus are fine.
- **2026-11-19:** the owner sets its bit at release (an event) and clears it lazily from the progress engine. Terminology:
  initiator and target (Conventions).
- **2026-11-20:** E3 baselines are both laws50e and laws90e (different strategies for different problem types is an
  acceptable story). **E4 is deferred:** no E4 work until the PI revisits it. M2 is one queue with two adjacent doors (far door
  older, near door newer); revisit two rings only if thrashing under re-splits is suspected. The M2 design (design doc §8.3) is
  approved as written: refill and re-split in v1 and on by default, far share max(1,⌈ρr⌉), the E3.4 matrix, a new queue type
  with its own flag.
- **2026-12-08 (question 8):** go with the recommendations: screen near-fallback first (e3n), then the ρ sweep (e3r); k = 256
  for the maintenance check; the far publish stays non-blocking (`GTC_LAWS_FAR_SYNC` off). **The near-bit refresh is off**
  (`GTC_LAWS_NEAR_FRESH=0`, commit `5058137`), and its switch and code stay; the notes give both undo routes.
- **2026-12-09:** commits and pushes (Conventions).

## Current state and next steps
**Next: question 9 of the design doc, open for the PI (2026-12-08).** (a) E5 configs — proposed laws90ep256-nf ρ = 0.5 (UTS-like) + laws50ep256-any
ρ = 0.25 (BPC-like), or laws50ep256-nf ρ = 0.25 for both; (b) a confirmation suite first (16/32 nodes, 3 reps, refresh off; the three variants at
ρ 0.1 (`-r10`) and 0.25, laws90ep256-nf at 0.5, SAWS ×2, L ρ = 1; controls at the same points except 0.1; BPC fine laws50ep256-nf/-any ρ = 0.25 at
k = 1); not in gen.sh yet; (c) revised E5 list (design doc §10); (d) k = 256 stays; a time-paced maintenance check only if k = 1 adds to low ρ.
Lotus is ready for (b): `~/laws/build-xpmem` = rev `31f7f8fdb2`, validated (job 29228). State at the end of the PI's session (2026-12-08,
late): everything committed and pushed; design doc v0.12; question 9 unanswered; no LAWS suites running (job 29227 `pmixrepro` is the PI's
unrelated MPI debugging). 2026-12-10 (the PI's session): design doc v0.13, a reorganization with no new results;
v0.14 moved the answered questions to appendix A;
v0.15 put the mechanisms (Part III) ahead of the experiments (Part IV).

Small follow-ups: the bitmap over SDC as an ablation, and a calibrated busy-wait for sub-ms BPC tasks.

## Conventions
- Add experimental results to the design doc
  (`<docs>/laws-design/laws-directions.tex`) as they become meaningful, with
  job IDs, inputs, and limits. Rebuild the PDF and check the renders. Results go in their experiment's section of the
  doc's Part IV; a tested idea that did not pan out goes in its appendix B, with a short pointer in the main line, and an answered
  question moves from §15 to appendix A with its number (PI, 2026-12-10).
- When an experiment closes, move its entry from this file to `notes/experiments.md`, dated and saying whose it is, and keep
  here only the current state, in-flight work, and standing decisions.
- Commits and pushes (PI, 2026-12-09), always after `git pull --rebase`:
  - Without asking: commit and push changes to `CLAUDE.md` and `notes/`, and updates to changes already made in this session.
  - Ask before committing changes to `libtc/` code.
  - Anything else: ask before committing.

  Commits and PRs carry **no Claude attribution** (no co-author or session trailers). This is set in `.claude/settings.json`
  here (tracked, so it applies to every session) and in the PI's global settings.
- Don't touch `locality_alt` or lotus `~/saws`.
- Terminology (PI, 2026-11-19): **initiator** and **target**, not thief and victim, in code comments,
  notes, and docs, to match one-sided communication. "Steal" stays. See Def. 2 of the design doc.
- When quoting measurements, give their source (probe, job, or results file) and limits.
- `-Werror` is on (`tc.mk`). Build on lotus; local machines have no OpenSHMEM, so editor
  diagnostics about a missing `shmem.h` are expected.
