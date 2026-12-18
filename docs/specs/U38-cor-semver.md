# U38 — trx64u.cor carries a SemVer version on every build

**Status:** ✅ done 2026-12-15: in release v0.4.2 (`main` 1157c2e3); its tag run 49441833159 built the `.cor` `0.4.2`.
**Repo:** TRX64-Ultimate: `VERSION`, `ci/lib.sh` (`cor_version`), `ci/lane.sh` (steps package and deliver), `ci/cor.sh` (the Gitea stage),
`ci/lint.sh` (the check), `ci/test_builds.py` (fixtures), `tools/release_trx64u.sh` (its header names the rule).

## 1. Origin

Alex, 2026-12-14, in the MultiCore session (MultiCore relayed it; Alex's go here the same day): "We need SemVer .. they must catch up".
The shared registry workflow MultiCore builds (`publish-entry.yml` in `trx64-mc/registry`) reads the version from the `.cor` manifest and
turns red on one that is not SemVer. Until now `ci/lane.sh` gave `x.y.z` on a `v<x.y.z>` tag and `<branch>-<sha8>` (the branch cut to 14
characters) on every other build, e.g. `main-90ca62e6`. The hand-over contract's §2 already shows `x.y.z-dev+<sha8>` for a pin that is no
release; U18 listed the difference as open.

## 2. Design

- `VERSION` (the repository's root) holds the `x.y.z` being worked towards, one line. The docs commit after a release moves it to the next patch version (after v0.4.2: `0.4.3`).
- `cor_version` moves from `ci/lane.sh` to `ci/lib.sh`, in MultiCore's form (their `ci/version.sh`: `X.Y.Z-dev+<sha8>`, a tag `X.Y.Z`):
  - a `v<x.y.z>` tag gives `x.y.z`, and the tag must name `VERSION`'s version; another tag stops the build;
  - every other build (main, integration, branches, pull requests) gives `<x.y.z>-dev+<sha8>`, the commit's first 8 hex digits
    (`0.4.2-dev+90ca62e6`);
  - `VERSION` that is not `x.y.z` (no leading zeros, no suffix) stops the build, and so does a result longer than 23 bytes: the core app keeps
    the version in `char core_version[24]` (SDK `menusim/coreapp/src/ctx.h`), ue2emu's `--handover` refuses more (U33). The dev form is 18
    bytes for one-digit parts.
- `ci/lane.sh` step package passes it to `pack_cor.sh --version`, step deliver writes it into `deliver.json` (so `manifest.json` of the
  pre-release names it too); the deliver step now takes it in its own assignment, so a failure stops the step.
- `ci/cor.sh` (the Gitea stage, run only by hand since U20) packs `trx64u_<sha8>.cor` with the same version; its package version stays
  `<branch>-<sha8>`.
- Not changed: the pre-release's tag `fw-<branch>-<sha8>` and the Gitea package version `<branch>-<sha8>` are names of where the file lies,
  not the `.cor`'s version.
- Release step: the tag `v<x.y.z>` is set on a commit whose `VERSION` says `x.y.z`; after the release, `VERSION` goes to the next version in
  the docs commit that records the release.
- The hand-over contract needs no change: §2 describes the pins' `SEMVER=` and `x.y.z-dev+<sha8>`, and the release form (§2, the two cores)
  names no version form of the `.cor`.

## 3. Checks

- `ci/lint.sh` tree, check "cor_version (U38)", in a throw-away git repository: main and a branch give `0.4.2-dev+<sha8>`, the tag `v0.4.2`
  gives `0.4.2`; refused: the tag `v0.4.3` and a tag without `v`, `VERSION` `0.4`, `00.4.2`, `0.4.2-rc1`, `1000.1000.1000` on a branch (27
  bytes), no `VERSION`; the tag `v1000.1000.1000` passes; the repository's own `VERSION` is `x.y.z`. Run by hand on the branch: passes.
- `ci/test_builds.py` with the fixtures in the new form: all pass. `shellcheck -S error` on the four scripts: clean.
- On the branch: `cor_version` gives `0.4.2-dev+<sha8>`, with `CI_BRANCH=v0.4.2 CI_REF_TYPE=tag` `0.4.2`.

## 4. History

- **2026-12-15:** release v0.4.2: `main` run 49440246266 built `0.4.2-dev+1157c2e3`, the tag run 49441833159 `0.4.2` (the tag names
  `VERSION`), published from pre-release `fw-v0.4.2-1157c2e3`. `VERSION` moved to 0.4.3.
- **2026-12-14:** PR #35 merged; integration run 49393566684 (bb1b3b2b) green, its `.cor` `0.4.2-dev+bb1b3b2b`. Alex: release (v0.4.2).
- **2026-12-14:** MultiCore relayed Alex's decision; Alex's go here. Built on `u38-cor-semver` (from `rel-v041-docs`, PR #34).
  Branch run 49387617103 (7bf44250) green: lint "cor_version (U38)" ok; step package `version 0.4.2-dev+7bf44250`; the emulator test
  starts ue2emu with `--handover ...,version=0.4.2-dev+7bf44250` and `/v1/info` answers `core TRX64U 0.4.2-dev+7bf44250`; c64_basic WNS
  0.002 ns (the bitstream from the cache).
