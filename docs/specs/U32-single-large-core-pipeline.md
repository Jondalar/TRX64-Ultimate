# U32 — the pipeline for a single large core: fast, few tests, most effect

**Status:** 📝 draft 2026-12-05 (TRX64-Ultimate with the Kawari session's figures). Nothing here is built; every step in §6 is a decision
with Alex first (§5).
**Scope:** a repository that builds ONE flat bitstream and ONE application for it: TRX64-Ultimate (`c64_basic`, `trx64u.cor`) and Kawari
(`trx64uk`). MultiCore (many cores, DFX) is the source of several parts (T215), not the target.

## 1. Origin

Alex, 2026-12-05, after a merge whose only content was a mouse default sat behind 11 benches and a comment fix had cost a bitstream: "Kommentare
sollten GAR KEINE Builds, keine Simulationen UND keine Benches starten", and: a spec for the ideal pipeline of a single large core that a) is
fast and b) runs the fewest tests with the most effect. Comments and documentation are U31 (MultiCore T215 ported); this spec is the rest.

## 2. Measured (GitHub, 2026-11-25 .. 12-05)

| Stage | TRX64-Ultimate | Kawari |
|---|---|---|
| Dispatcher, lint (every push) | 0-1 min; core lint 4-7 min (TOML A `rtl_check`, reverse lint) | 1 min; core lint 4 min |
| Vivado on Hetzner (new gateware key) | 71-122 min: up to three implementation passes **one after another** (`ExtraTimingOpt`, `AltSpreadLogic_high`, `ExtraNetDelay_high`); three of the last four builds needed the third pass, WNS +0.024 .. +0.099 ns at 87.6 % LUT | 14-16 min plus 1-2 min server start: **one pass** met timing in each of the last three builds at 88.2 % LUT, WNS +0.018, +0.072, +0.126 ns |
| App, `.cor`, ops/heap checks, emulator | 1-2 min | 1 + 1 min |
| Sims | branch: none; integration after every merge: 15-152 min (U29 152, U30 117) | `[sims]` in a main push and tags: 95-238 min; scaler 68 min alone |
| Scheduled runs | none: the Nightly workflow is disabled | none (K1 D25, Alex 2026-12-01: no scheduled runs; only the Hetzner sweep's hourly cron, which deletes orphaned paid servers) |

- **What the benches caught:** on TRX64-Ultimate's integration, nothing: every run since 2026-11-25 is green (12 runs). Benches caught
  things while a change was built, before the push (U29 `pot` and its six negative controls, U30 `hdmi_iec`). At Kawari: `kw_eeprom`
  (a signal used before its declaration) and `pixlayer` (a fix of ours not taken). `scaler` and `avout` caught nothing and timed out three
  times on runner speed.
- **What no bench caught:** the HDMI IEC 60958 block (a strict TV at MultiCore; MultiCore's `tb_hdmi_enc.v` shows it in one run, U30 now has
  `hdmi_iec`), Kawari's turbo answering $D02F-$D03F (the board, `ball.prg`), U29 D8's crossed ports (a wrong reading, settled on the board).
- **What costs the time:** (1) here, Vivado's serial passes at a thin margin (Kawari meets timing in one pass at the same density; why is
  open, §6 step 3); (2) the benches after the merge, chosen by directory (`@vcore` = all of `cores/icepi` and `cores/trx_sid`) or by the
  whole tree (`statebus`, `ultsys`, `ring_core` have no line in `ci/sims.deps`), on raw bytes; (3) at Kawari, whose bench keys are already
  code-hashed (K3): red benches rerun every time (only a PASS is cached), directory dependencies rerun 10-11 benches for one real change
  (`cores/icepi/hdmi/packet_picker.sv` on 2026-12-04, `cores/trx_sid` for D9), and runner speed turns long benches into timeouts.

## 3. The pipeline

One rule: **a stage runs when its key is new, and a key is the normalised content of exactly what the stage reads** (U31). Everything else
follows from where the keys are cut and when the stages run.

### 3.1 Per push (branch and pull request)

1. **Plan (under 1 min).** Normalised diff against the base: which keys are new. Comments and documentation only: the run is green and
   nothing else starts.
2. **Lint (under 5 min), only for the kinds that changed** (RTL, TOML A, app, CI).
3. **In parallel, each only with a new key:**
   - **Vivado:** the implementation passes run **side by side** (one server with the cores for three, or three servers); the first pass that
     meets timing is taken, the others are stopped. A pass whose post-place WNS is clearly negative stops at once (fpga-gateware §4).
     Wall time: synthesis plus one pass, about 35-45 min instead of 71-122 (estimate, to be measured, §6 step 3). The Hetzner server is held
     to minute 55 of its paid hour: a second gateware run within that hour costs no start.
   - **Unit benches** whose dependencies the change hits, with their negative controls.
   - **App, `.cor`, emulator smoke** on the real artifact (2 min).
4. **Machine benches** (the whole C64: `uci_core`, `steal`, `reu`, `statebus`, ...) only when their dependencies are hit, inside Vivado's
   window: they cost no wall time while Vivado runs.

The pull request is green when this run is green. Benches run **before** the merge, on the code that is merged.

### 3.2 Merge into integration, integration into main

The merge commit has the tree of the green pull request head (the branch is up to date with integration before the merge): every key is
known, nothing runs again. integration into main publishes the pre-release (under 1 min). Today the benches run here, after the merge: 15-152
min that found nothing.

**Kawari** has no integration branch and no pull requests: the session pushes to main, every main push publishes a pre-release
`uk-main-<sha8>`, and a release is a tag (`tools/release_trx64uk.sh`). There §3.1 is the main push, and "benches before the merge" means
the benches before the tag.

### 3.3 Before a release, and when Alex starts it

No schedule: neither repository runs benches on a timer (§2), and this spec does not bring one back. The long benches (`turbo`, `slot`,
`ring_core`, `ddr2_*`, `still60`, `pixlayer`; Kawari's `scaler`, `avout`), every bench once (`-f`), and the bench ledger (§4.5) run before a
release (here the integration -> main pull request, at Kawari the tag) and when Alex starts the Nightly workflow by hand. A failure opens a
TODO line; it does not block a pull request that does not touch the bench's dependencies.

## 4. Fewest tests, most effect

1. **A bench's dependencies are measured, not written.** The simulator names what it read (iverilog `-M`, GHDL's and Verilator's dependency
   output; `ci/sims.sh` already logs it through `SIM_DEPS_LOG` for `ci/sim_iv.sh` benches). The list is generated and checked every run: a
   bench without one, or one that reads more than it declares, is a lint error. No whole-tree fallback, no directory macros like `@vcore`.
2. **Every bench has a negative control** (a mutant it must catch), as `pot` and `hdmi_iec` do. A bench that cannot fail is removed.
3. **A red result is cached by its key too.** A known-red bench is not run again until its dependencies change; it shows as known red and
   blocks only the changes that touch it.
4. **Time budgets, not timeouts as tests.** A bench's timeout is twice its measured median; a bench over 20 min is split or goes to the
   release run (§3.3). Runner speed varies by a third (Kawari): a timeout is a runner fact, not a verdict.
5. **The ledger decides what runs per push.** Per bench: runtime, runs, real catches (a FAIL that led to a code fix). A bench without a catch
   in 60 days whose dependencies another, cheaper bench covers moves to the release run (§3.3).
6. **Gaps are closed where something escaped.** Every bug found on the board or by another session gets the cheapest bench that shows it,
   with a negative control (U30 `hdmi_iec` for the IEC block, which Kawari takes too: the same encoder fork; a register-read bench for
   Kawari's turbo at $D02F-$D03F, which does not exist yet).
7. **The emulator smoke on the real `.cor` is the one end-to-end test per push** (app, descriptor, operations, the bitstream's registers).
   Analogue facts (sound on a TV, a mouse's feel, a real 1351) stay board tests, listed in the spec of each change.

## 5. Decisions for Alex

1. Benches before the merge (pull request) instead of after it (integration).
2. Long benches only before a release and when Alex starts them (no schedule, as today: Kawari K1 D25).
3. Vivado passes in parallel: a larger Hetzner server (cost per hour) for a shorter wall time.
4. Known-red benches cached and shown, not rerun.
5. A LUT headroom target for `c64_basic` (today 87.6 %; at that density which pass meets timing is luck, and no pipeline fixes that).

## 6. Steps (each one measured before the next)

1. **U31:** keys over normalised content everywhere (bitstream, benches, app, changed checks, dispatcher). Effect: a comment or a document
   starts nothing.
2. **Generated bench dependencies** (§4.1): `@vcore` and the three whole-tree benches replaced by measured lists. Effect: a module change runs
   the benches that read it.
3. **Parallel Vivado passes with early stop** (§3.1). Effect: wall time of one pass. Measure on three builds.
4. **Benches on the pull request, none on integration** (§3.1, §3.2). Effect: a merge costs minutes.
5. **Red-result cache, time budgets, ledger, the release-run split** (§3.3, §4.3-§4.5).
6. **The gap benches** (§4.6).

At Kawari step 5 (the red-result cache) comes before step 2: its bench keys already follow `ci/sims.deps` and are code-hashed (K3).

## 7. History

- **2026-12-05:** draft after Alex's request; figures of both pipelines (Kawari's of runs 2026-12-03 .. 05). Waits for Alex's decisions (§5).
- **2026-12-05:** the Kawari session's review: no scheduled runs in either repository (§3.3), Kawari's one-pass Vivado, its main-push and tag
  flow (§3.2), its catches and reruns corrected (§2), `hdmi_iec` as its gap bench (§4.6), its step order (§6).
