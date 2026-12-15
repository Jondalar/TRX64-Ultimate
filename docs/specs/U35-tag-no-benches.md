# U35 — A tag build runs no benches

**Status:** ✅ done 2026-12-14: on `integration` 2026-12-09 (PR #29); the next tag's run (v0.4.1, 49376927243) ran no bench.
**Repo:** TRX64-Ultimate: `ci/select.sh` (`sims-demand`), `ci/lint.sh` (its answers); comments in `.github/workflows/matrix.yml`,
`docs/specs/U20-github-home.md`.

## 1. Origin

Alex, 2026-12-08, on the tag build of v0.4.0: "Warum benches wenn die doch schon gelaufen waren ????!" What the code did:

- `ci/select.sh sims-demand` gave tier 2 on a tag (`GITHUB_REF_TYPE=tag`, MultiCore's rule).
- The benches' PASS markers are in GitHub's cache (U34). A run on a tag restores only entries of its own ref and of the default branch
  (`main`). The benches ran on `integration` (run 47926598823 and later), whose entries a tag run does not see; a push to `main` runs no
  benches, so `main` has none either.
- So the tag run of v0.4.0 (47992000066, on main's merge 20e62b36) ran every tier 2 bench again: 46 min (05:09-05:55 UTC), against
  11 min for the `main` push of the same commit (47990491689, no benches). The bitstream was its key's release (no Vivado run).

## 2. Design (Alex 2026-12-08)

- `sims-demand` answers 0 on a tag. Alex tags the merge of `integration` into `main`; that `integration` push ran tier 2.
- A dispatch with `extra` = sims still runs the benches, on a tag too (`SIMS_INPUT=true` is asked first).
- Unchanged: `integration`, `integ-*`, `release/*` and `[sims]` give 2; `main` and other branches 0; `sims-tier` (Gitea) and `ue2`
  keep their answers.
- Not enforced in the code: that the tagged commit is such a merge, and that its `integration` run was green (`main`'s ruleset has no
  required check; Alex merges). The `v*` tag ruleset lets only Alex's account create a tag.
- MultiCore's rule says 2 on a tag; this is our deviation (U20 §4 names it).

## 3. Checks

- `ci/lint.sh`'s `select.sh` check: a tag push gives 0, also with `[sims]` in the message; a tag dispatch with sims gives 2;
  `release/1` gives 2; the other answers as before. Run by hand on the branch: all pass.
- `shellcheck -S error ci/select.sh ci/lint.sh`, `tools/check_workflows.py`: clean.

## 4. History

- **2026-12-14:** v0.4.1's tag run 49376927243 (on `main` 90ca62e6, PR #33): `sims-demand` gave 0, the bench jobs were
  skipped, the run took 9 min (bitstream from the cache, WNS 0.002 ns) and published pre-release `fw-v0.4.1-90ca62e6`. Done.
- **2026-12-09:** PR #29 merged into `integration`.
- **2026-12-08:** the v0.4.0 tag run ran every bench again (§1). Alex: build it after that run. Built on `u35-tag-no-benches`.
