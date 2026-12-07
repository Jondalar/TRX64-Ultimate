# U34 — The benches beside Vivado, spread over runners

**Status:** ✅ done 2026-12-07: on `integration` (PR #26); run 47926598823 green in 41 min, the benches spread over 12 runners beside
the bitstream (§4). Kawari took it as K7 (Kawari main d91be34): a change here goes to Kawari too.
**Repo:** TRX64-Ultimate: `.github/workflows/matrix.yml` (jobs `dispatch`, `sims`, `bits`), `ci/dispatch.py`, `ci/sims.sh` (`--shards`);
comments in `ci/select.sh`, `.github/workflows/pipeline.yml`, `docs/specs/U20-github-home.md`.

## 1. Origin

Alex, 2026-12-07: the long benches run on every merge and before Vivado; a run takes hours. What the code did:

- `ci/select.sh sims-demand` gives tier 2 on every push to `integration` (Alex 2026-10-06: tier 2 before `main`); a bench whose code key
  has a PASS marker is skipped, so a change to `top.v`, `c64_core.v` or `trx_io.v` reruns most of them.
- One hosted runner (4 vCPU) ran all of them. Run 47535706668 (2026-12-05, every bench once after U31's new keys): 49 benches,
  26,984 s of bench time, 40 four at a time and 9 alone (timeout >= 2400 s, Alex 2026-11-01: the long ones alone), 4 h 41 min.
- The `bits` job needed `sims`: the bitstream report, the core build and the emulator test waited for every bench, and with the builder
  as `VIVADO_HOST` Vivado itself did.

## 2. Design (Alex 2026-12-07: option a)

- `bits` no longer needs `sims`. Vivado, the core and the emulator test run beside the benches. The Result (the matrix) still needs
  every job, so a red bench keeps the run red and `pipeline.yml`'s Pre-release (which needs the matrix green) does not happen.
- `ci/sims.sh -t TIER --shards N` prints the runners: each long bench (timeout >= `SOLO_TIMEOUT`, 2400 s) on a runner of its own, named
  after it (the Langläufer stay alone); the others in N groups, the longest timeout first into the group with the least sum of timeouts.
  `ci/dispatch.py` turns it into the output `sims_shards` (N = `SIMS_GROUPS` = 3); the `sims` job is a matrix over it and runs
  `ci/sims.sh -t TIER <benches>` on each runner, four at a time there as before.
- Tier 2 today: 9 runners of one bench, 3 groups of 14. With run 47535706668's times the groups take 15, 21 and 28 min (4 at a time);
  the longest single bench is `turbo`, 56 min. The benches end after about an hour plus the container start, beside Vivado's hour on Hetzner.
- The PASS markers stay in GitHub's cache, one entry per runner (`ci-cache-sims-<bits>-<shard>-<sha>`). A runner without its own entry
  restores the lane's newest (`ci-cache-sims-<bits>-`); the first run after this change restores the old single-runner entry, which
  holds every marker. A marker is keyed by the bench's code, so a foreign entry never passes a bench, it only costs a rerun; when
  `ci/sims.txt` changes and a bench lands in another group, it runs once more.
- Unchanged: the tier rules (`ci/select.sh`), `ci/sims.txt` and its timeouts, the verdicts (`KEY_EPOCH` stays 1), `nightly.yml` (not
  run, Alex; it still runs every bench on one runner), the Gitea pipeline (by hand only, U20 E).
- Cost: the repository is public, hosted runners cost nothing; 12 sims runners at once, within GitHub's limit of concurrent jobs.

## 3. Checks

- `ci/sims.sh -t 2 --shards 3`: 9 single runners (ring_core, slot, turbo, ddr2_test, ddr2_traffic, pixlayer, scaler, still60,
  text_geom) and group1-3; `-t 1`: 2 single runners and the groups; `--shards x` exits 2.
- `ci/dispatch.py --tier 2` prints `sims_shards` (12 entries); `--tier 0` prints `sims_shards=[]`.
- `tools/check_workflows.py`, the `needs` check of `ci/lint.sh`, `shellcheck -S error`, `py_compile` and `ruff` as lint runs them: clean.

## 4. History

- **2026-12-07:** Alex: "Und warum laufen diese vielen, lange benches jedes mal immer noch, und immer VOR dem build von vivado .. das
  dauert STUNDEN so .. No Go !" Options a (beside Vivado, spread over runners) and b (benches on `integration` only with `[sims]`);
  Alex: a. Built on `u34-sims-split`; branch run 47924625966 green (sims skipped, no `[sims]`), PR #26. `integration` run 47918405229
  (tier 2 on one runner, after PR #25) cancelled on Alex's word; the first split run after the merge runs U26's benches.
- **2026-12-07:** merged (PR #26, 21:46). `integration` run 47926598823, the first with the split: green in 41 min (21:46-22:27). The
  bitstream (key released, no Vivado), the core and the emulator test were done at 21:53. Benches: the three groups 5-9 min, `pixlayer`
  17, `ring_core` 11, `slot` 33, `turbo` 40; `scaler`, `still60`, `text_geom`, `ddr2_test`, `ddr2_traffic` cached PASS (the old
  single-runner cache entry restored, §2). Kawari took U34 as K7 (d91be34, its own `ci/sims.sh` from MultiCore with the `--shards` block).
