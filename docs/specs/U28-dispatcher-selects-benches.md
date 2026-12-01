# U28 — the dispatcher decides which benches run

**Status:** 🔨 built 2026-12-01 on branch `u28-bench-select` (made from `origin/integration` 44de322, after PR #13); code, tests, these docs.
Real runs: §5. Not merged.
**Repo:** TRX64-Ultimate (`ci/benches.py`, `ci/dispatch.py`, `ci/sims.sh`, `ci/sims.deps`, `.github/workflows/matrix.yml`, `pipeline.yml`,
`nightly.yml`).
**Number:** U28 (registry: the TODO table in `TODO.md`).
**Replaces:** the per-bench PASS markers of T31 in GitHub's cache (U20 B, "3, images and caches": `ci-cache-sims-c64_basic-<sha>`).

## 1. Origin (Alex, 2026-12-01, through the TRX64U-FW session)

Run 46720641785 (pipeline, branch `u27-hetzner`, dispatched with `extra=sims`) ran **47 of 47** benches although the branch changed almost
nothing a bench reads: `Cache not found for input keys: ci-cache-sims-c64_basic-5ba77a03…`, started 18:58 UTC, cancelled at 20:34 after
1 h 37 min with 39 benches done (turbo alone 2370 s). Cause: `ci/select.sh sims-demand` only says *whether* benches run (tier 2 = every bench of
`ci/sims.txt`); `ci/sims.sh` skipped a bench only on a PASS marker restored by `actions/cache`, and GitHub's cache is scoped to the run's branch
and the default branch. The markers were on `integration`, `u24-c64re`, `u26-protopad` (`gh cache list --key ci-cache-sims`), none on
`u27-hetzner` or `main`; the nightly on `main` never saved any (it is red every night, and `actions/cache` saves only after a green job).

- *"das darf nicht der Buildrunner entscheiden, unser dispatcher muss sagen was gemacht wird, sonst ist der Flow kacke"* — the build runner
  must not decide this; our dispatcher says what is done.
- Asked "M = every bench whose files changed since the branch point from integration; proven = the benches of M that passed in the last green
  run of this branch and whose files have not changed since; run M minus proven; a bench outside M never runs (integration proved it); the
  dispatcher reads the passed list from that run's artifact by run id, not from a cache; the list goes into the run's summary" — *"Ja, das
  meine ich"*.
- After the integration run of 44de322 reran `statebus`, `ultsys` and `ring_core` (no `ci/sims.deps` line, so "the whole tree"; `ring_core` up
  to 90 min) for a merge that changed CI files only: *"NUR laufen lassen WAS WIRKLICH sich geändert hat. Kommentare oder Config vergessen sind
  KEINE Änderungen!!! das ist doch nicht so schwer"* and *"Bitte mach diese Zeilen"*.
- *"da sollte eine deterministische Prüfung her, was der Dispatcher kennen muss und was nicht"* — a deterministic check of what the dispatcher
  has to know.

## 2. Decisions

- **D1 (Alex): the dispatcher selects.** WHEN benches run stays `ci/select.sh sims-demand` (integration, integ-*, release/*, tags, the dispatch
  input `extra=sims`, "[sims]" in HEAD's message; else none). WHICH benches run is `ci/dispatch.py`'s answer (`ci/benches.py`): run = M minus
  proven. No cache decides; `ci/sims.sh` runs exactly the list.
- **D2 (Alex): a comment is no change.** A bench's files are compared without comments, blank lines and indentation (§3.2), for M and for the
  key alike: an edit of comments only after a green run keeps the bench proven.
- **D3 (Alex): a forgotten deps line is no reason to run.** A bench without a `ci/sims.deps` line (or with a wrong one: a macro that is not
  defined, a spec that matches no tracked file) is never selected and `ci/lint.sh tree` fails naming it (`ci/benches.py check`). There is no
  "whole tree" fallback any more. The three benches that had none got their lines (`statebus`, `ultsys`, `ring_core`, §3.6).
- **D4 (Alex): every bench runs in its copy.** `ci/sims.sh` runs each bench in a directory that holds only the files its line declares (and the
  ROMs of `ci/roms.txt` it names): T31's `--check-deps` is the only mode, in CI and on a desk. A bench that reads an undeclared file fails at
  once, so a line cannot be silently incomplete and M is complete by construction. `--whole-tree` runs in the checkout, for debugging only;
  refused when `CI`, `GITHUB_ACTIONS` or `GITEA_ACTIONS` is set, and it records nothing as passed.
- **D5: the list goes to the sims job in `plan.json`, not as a job output.** The sims job needs each bench's key and the proven entries (to
  write the next proof), structured data; `plan.json` is already the dispatcher's hand-over (artifact `plan`, read by the core lane). The job
  output `sims_run` carries only the count, for the job's name.
- **D6: the base on a proving ref** (integration, integ-*, release/*, a tag) is the commit of that ref's last green run with benches; none
  (the first run, or its commit gone from the history) = every bench is in M. Each green run there proves what changed since the one before;
  a tag's single run proves everything.
- **D7: proven = same key.** The key of a bench (16 hex) covers its files' normalised content, its line of `ci/sims.txt`, `KEY_EPOCH` of
  `ci/sims.sh` and the image of matrix.yml's sims job (the simulators: its digest pins them). The dispatcher computes it; the sims job writes the
  keys it was given into the artifact; the next dispatcher compares. Files are not diffed twice.

## 3. Design

### 3.1 The selection (`ci/benches.py`, called by `ci/dispatch.py` when `sims-demand` > 0)

- **base:** a branch (push, dispatch, pull request): `git merge-base HEAD origin/integration` (the dispatch job's checkout has `fetch-depth: 0`,
  so every branch is there). A proving ref: D6.
- **M:** the selectable benches whose inputs differ between base and HEAD: a changed file of its specs (`git diff --no-renames` names it, and its
  normalised content differs, or it was added, removed, or changed its mode), its `ci/sims.txt` line, `KEY_EPOCH`, the sims image.
- **last green run:** the newest run of `pipeline.yml` for this ref (`GET …/actions/workflows/pipeline.yml/runs?branch=<ref>&status=success`),
  only `push` and `workflow_dispatch` runs whose head repository is this repository, conclusion success, whose job `2 Sims (` succeeded (an
  empty list counts: the job runs and says so). `GITHUB_TOKEN` with `actions: read` (job-level on `dispatch` and on the calling job `matrix`;
  every other job keeps `contents: read`).
- **proven:** from that run's artifact `sims-passed` (by run id; the zip from the API's redirect, fetched without the token): the benches of
  M whose recorded key equals the current key. The record must be version 1 and name that run and its commit. No run, no artifact (expired:
  90 days; or a run before U28), an unreadable one, the API failing: proven is empty and the summary says why. An older run is never taken
  instead.
- **Pull requests:** a pull request's run takes no proven at all; and the lookup above ignores pull-request runs and runs of other head
  repositories, since a fork's pull request runs under its own branch name (`head_branch`) and could upload any artifact.
- **Summary** (the dispatch job): base and its rule, the last green run used (or none, and why), M, proven, to run, and the benches that are
  not selectable.

### 3.2 Comments are no change (`normalise()`)

Per file type, comments go, strings stay; whitespace around and between tokens goes; lines stay apart (a re-wrapped line counts as a change).
Verilog/SystemVerilog (`//`, `/* */`; strings, escaped identifiers kept), C/C++ (the same, character literals kept), VHDL (`--`, `/* */`;
strings with `""`, character literals, extended identifiers kept), Python (the tokenizer: comments and blank lines out, indentation compared
by structure, strings and docstrings kept, the shebang kept), shell (`#` at a word start outside quotes; heredoc bodies and quoted text kept,
the shebang kept), Tcl/XDC (a line whose first non-blank is `#`, unless the line before continues into it with a backslash; a script body in
braces is read the same way, as Tcl evaluates it), `ci/roms.txt`, `ci/sims.txt`, `ci/sims.deps` (their readers skip `#` lines). Any other
file (`.mem`, `.bin`, `.json`, `.asm`, …) counts byte for byte; a file its lexer cannot read too.

### 3.3 The sims job (`matrix.yml`)

Runs whenever benches are demanded, also with an empty list: `ci/benches.py list --plan plan.json` → `ci/sims.sh --only <list> --passed
<file>` → `ci/benches.py passed` writes `sims-passed.json` (what passed here with the plan's keys, plus the proven benches carried with their
equal keys and the run that ran them) → artifact `sims-passed`, 90 days. GitHub's cache keeps only the bench ROMs (`bench-roms-<hash of
ci/roms.txt>`, shared with the nightly).

**The nightly is off** (Alex, 2026-12-01: *"die Nightly raus aus dem Automatismus, bis das mal sauber ist alles"*; the workflow is
disabled in the repository: no schedule, no dispatch). Once he switches it back on, `nightly.yml` is the one run that runs every bench on purpose: `ci/sims.sh -t 2`, all 47, each in its copy, no marker cache
(before U28 it restored and saved the markers of `ci-cache-sims-c64_basic-*`; red every night, it never saved any). It runs only by its
schedule on the default branch (02:00 UTC) or when Alex dispatches it (Actions → Nightly); its input `benches` may name a few, e.g. to prove a
new `ci/sims.deps` line on the sim image. The push trigger for `scratch/nightly/**` (U20: "goes at the switch") is gone. It takes the
matrix's timeout factor (`CI_SIMS_TMO_PCT: 150`): without it, it ran red every night on timeouts (run 46559767403: dbgsess after 1200 s,
text_geom after 1800 s).

### 3.4 `ci/sims.sh`

`--only FILE` (exactly those names, whatever their tier; empty = none, exit 0), `--passed FILE`; the copy for every bench (D4), its size and
time in the log; the deps reader is `ci/benches.py specs` (one reader for the dispatcher and the runner; it agrees with T31's awk reader on all
47 benches). `-f` and `--check-deps` are refused with the reason. Gitea's sims stage (by hand only, U20 E) shares the script: it runs every bench
of its tier, each in its copy.

### 3.5 Cost of the copy

Measured on the Mac with the copy code of `ci/sims.sh`: at most 0.06 s (ultsys: 340 files, 3.1 MiB), median 0.01 s, 0.9 s for all 47. A bench
builds from scratch in its copy (as on a fresh CI checkout; on a desk the checkout's `build/` directories are not reused). Every copy's time
is in the job log (`--- start <bench> (…; its copy: …)`).

### 3.6 The three new lines

From their `build.sh`: `statebus` = `sim/statebus`, `@vcore`, `dma_win.v`, `trx_sys.v`, `c64_text.v`, `pal_ram.v`; `ring_core` = `sim/ring`'s
`build.sh`, `tb_ring.cpp`, `tb_ring_top.v`, `@vcore`, the same four, `trx_engine.v`, `cart_fill.v`, `@mig`, `gen_cart_descriptors.py` and
`tools/cart_descriptors`; `ultsys` = `sim/ultsys`, `ci/bootstate.sh` and the `ci/lib.sh` it sources, `sim/dbgsess/tb_dbgs_top.v`,
`sim/usb/unisim_sim.vhd`, `cart_fill.v`, `dma_win.v`, `trx_sys.v`, `ddr2_port.v`, `@bt_vhdl` (build.tcl's read_vhdl list), `@vcore`, `@gideon`.
Proven by running in their copies (D4, §5).

## 4. Checks

- `ci/test_benches.py` (in `ci/lint.sh tree`): 13 cases on fake git trees and a fake API, no network, and 30 negative controls (the same case on
  a copy of the code with one planted fault, which must fail): 1 a bench outside M does not run; 2 a bench of M that is not proven runs; 3 one
  proven with the same key is skipped; 4 a changed key (file, `ci/sims.txt` line, image) runs; 5 no green run (a red one, one without its sims
  job, one with it skipped, another branch's) → all of M; 6 the artifact missing (an older readable one is not taken) or unreadable (another
  run's record, no file in the zip, no zip) → all of M, the summary says why; 7 a bench without a line or with a path that is gone is never
  selected and `check` names it, a line for no bench too; 8 a fork's pull request under our branch name, and a pull request's own run → no
  proven; 9 end to end (run, the same commit again: nothing runs, once more: the proof carried; a new commit runs only what it touched; the CLI
  `list` and `passed`); 10 `ci/sims.sh --only` in a fake tree (exactly the list, a tier-2 bench without `-t 2`, an empty list, an unknown name,
  a bench reading an undeclared file fails in its copy, one without a line fails, `--whole-tree` refused under CI and recording nothing);
  11 the token goes to the API and not to the redirect's address; 12 a comment-only edit → not in M and still proven, a code edit → in M;
  13 the normaliser on 26 pairs (comment edits equal; changes inside strings, quotes, heredocs, `${#x}`, a continued Tcl line, a shebang, a
  `.mem` file differ).
- `ci/benches.py check` in `ci/lint.sh tree`: every bench of `ci/sims.txt` has a line that resolves to tracked files; every line names a bench.
- `ci/lint.sh tree` green; `bash ci/ephemeral/test_dryrun.sh` green; `tools/check_workflows.py` green.

## 5. Real runs

The branch's own diff touches no bench input (CI scripts, workflows, docs; the edits of `ci/sim_iv.sh` and the other bench inputs are
comment-only, and `ci/sims.deps` is no input), so its M is empty: the dispatches prove the path (dispatcher, API, artifact, an empty list), the
key and copy rules are proven by `ci/test_benches.py`.

- **Run 46745255955** (dispatch `extra=sims`, 5c5fe79): base 44de3220f84d (merge-base with origin/integration), last green run none ("no run
  of u28-bench-select on pipeline.yml is green with its sims job run"), M 0 of 47, proven 0, to run 0; job "2 Sims (bits:c64_basic, 0 to
  run)" green ("no bench to run: … is empty"), artifact `sims-passed` (0 benches) uploaded. No Vivado (work order empty: c64u-3db636b51bf15e4f
  is released). The run went red in step 12, the emulator: `cor_version` (`ci/lane.sh`) was `<branch>-<sha8>`, 25 bytes for this branch,
  and ue2emu's `--handover` takes at most 23 ("--handover version: 25 bytes, the field holds 23"); every branch name over 14 characters broke
  the emulator step. Fixed: the branch part keeps its first 14 characters (main, u27-hetzner, pr-N unchanged). Run 46747091262 (the same
  commit) cancelled before it started, it would have failed the same way.
- The nightly proof of every bench in its copy (run 46745262862, dispatched on the branch) was cancelled by Alex after 4 minutes; the copies
  it logged: reu and steal 189 files / 2.6 MiB, statebus 193 / 2.7 MiB, uci_core 317 / 3.9 MiB, each in 0 s.
- **Run 46748764664** (dispatch `extra=sims`, 8374f61): last green run none, M 0 of 47, proven 0, to run 0; the sims job green, artifact
  `sims-passed` uploaded; the emulator step green with the 14-character branch part; the run green.
- **Run 46748786162** (the same commit, dispatched after it): "Last green run used: run 46748764664 (8374f616348c)", M 0 of 47, proven 0,
  to run 0 ("no bench to run: … is empty"), `sims-passed: 0 benches proven for 8374f616348c`; the run green. The lookup of the last green
  run and the reading of its artifact work across runs; the path is proven.
- Not proven by a real run yet: a bench in M run in its copy and then carried as proven, and the new deps lines of statebus, ultsys and
  ring_core on the sim image (the branch's M is empty, the nightly is off). The first run whose M holds them proves them; a bench that
  reads an undeclared file fails in its copy and names it.

## 6. History

- 2026-12-01: built on `u28-bench-select` from `origin/integration` 44de322. The branch's own diff touches no bench input (CI scripts, the
  workflows, docs; `ci/sim_iv.sh` and the other comment edits are comment-only), so its M is empty: the real runs prove the path (dispatcher,
  API, artifact, empty list), the bench path is proven by the nightly dispatched on the branch (every bench in its copy).
- 2026-12-01, hand-over (the agent stops at its context limit). **Done:** in 5c5fe79 the selection (D1, D5-D7), the sims job and
  `ci/sims.sh --only/--passed`, the markers gone, and all three of Alex's additions: the deps lines for statebus, ultsys (with `ci/lib.sh`,
  which `ci/bootstate.sh` sources) and ring_core (D3, §3.6); no whole-tree fallback, a missing or wrong line is a lint error
  (`ci/benches.py check`, D3); comment-insensitive M and keys (D2, §3.2); every bench in its deps copy, `--whole-tree` refused under CI (D4).
  In 8374f61 the version fix of `ci/lane.sh` (§5), the nightly (no push trigger, input `benches`, off by Alex's decision). Checks green
  on the Mac: `ci/lint.sh tree` (43 bench-selection checks), `test_dryrun.sh`, `check_workflows.py`, the public tree. Push run of 8374f61
  (46748745472) green, the emulator step included. **Next:** the two proof runs on 8374f61, followed by the TRX64U-FW session:
  46748764664 (dispatch `extra=sims`) must show M 0 of 47, last green run none, sims job "0 to run" green, artifact `sims-passed`, the run
  green; 46748786162 (the same commit) must show last green run used = 46748764664 (its list read), M 0, proven 0, to run 0, the sims job
  green. Then §5 gets both ids. **Paths:** `ci/benches.py`, `ci/test_benches.py`, `ci/dispatch.py`, `ci/sims.sh`, `ci/sims.deps`,
  `ci/lint.sh`, `ci/lane.sh`, `.github/workflows/{matrix,pipeline,nightly}.yml`, this spec, `TODO.md`, U20 §6 B. **Open:** the three new deps
  lines and the copy mode are not yet proven by a real bench run on the sim image (no GHDL on the Mac; the branch's M is empty; the nightly is
  off) - the first [sims] run whose M holds them, or Alex's dispatch of the nightly with `benches="statebus ultsys ring_core"`, proves them;
  a bench that fails in its copy there names its missing file. The branch's diff against integration does not touch
  `designs/c64_basic/build.tcl` (only CI files and docs), so no bench was in M. Merge: Alex.

