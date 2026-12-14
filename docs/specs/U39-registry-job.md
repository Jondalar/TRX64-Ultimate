# U39 — A v* tag hands its pre-release to the registry of MultiCore cores

**Status:** 🔨 built 2026-12-14, on `integration` (PR #36), integration run 49393566684 green; open: the tag run of v0.4.2 (the first
real proof).
**Repo:** TRX64-Ultimate: `.github/workflows/pipeline.yml` (job `registry`, the output `tag` of job `prerelease`), `ci/prerelease.sh` (the
step output), `ci/lint.sh` (check "workflow").

## 1. Origin

MultiCore T239.4.5: the registry of MultiCore cores (`trx64-mc/registry`) lists one entry per core; the MultiCore host installs from its
index. A first plan had each core repository build its own entry and pull request (here: U37, a local draft, never committed). Alex,
2026-12-14 (MultiCore relayed it): one publish workflow in the registry instead, `publish-entry.yml` (registry PR #6, commit 5663938d), called
by each core repository after its release. Alex's go here for the call, with `maintained: trx64u`.

## 2. Design

- Job `registry` of `pipeline.yml`, only on a v* tag, after job `prerelease` succeeded: `uses:
  trx64-mc/registry/.github/workflows/publish-entry.yml@5663938db2bca7f919bdd478a17dfcc7d7abed52` with
  - `release`: the pre-release `fw-v<x.y.z>-<sha8>` (job `prerelease`'s new output `tag`, which `ci/prerelease.sh` writes after the publish),
  - `release-repository: Jondalar/trx64mc-builds` (the CI-made release; our GitHub release is made later by hand), `project:
    Jondalar/TRX64-Ultimate`, `maintainer: Jondalar`, `maintained: trx64u` (state maintained, else experimental),
  - `app-id` from the variable `REGISTRY_APP_ID`, the secrets `REGISTRY_APP_KEY` and `REGISTRY_SSH_KEY` by name (`secrets: inherit` does
    not reach a workflow of another owner); job permissions `contents: read`.
- The called workflow reads `trx64u.cor` and `SHA256SUMS` of that pre-release, writes and signs `cores/trx64u.toml` and opens the pull
  request as the organization's App (`trx64-mc-publisher`). The `.cor`'s version must be SemVer (U38), or it ends red.
- The pin must be in the repository's allowed actions, and so must the actions inside the called workflow (`actions/checkout` at 11bd7190,
  `actions/upload-artifact` at ea165f8d): otherwise GitHub refuses every run of the pipeline at its start (`startup_failure`), on every branch.
  Alex added the pin 2026-12-14 (8 patterns); the two actions were already in.
- `ci/lint.sh` check "workflow": a job's `uses:` is a file of this tree or a workflow of another repository pinned by a 40-hex commit
  (before, every job `uses:` had to be a file). `tools/check_workflows.py` rule 4 already demands the pin.
- Result: job `Result` needs `registry` too (skipped on every ref but a v* tag).

## 3. Checks

- `tools/check_workflows.py --selftest` and over `.github`: ok. The check "workflow" of `ci/lint.sh` over the tree: ok; on a test file it
  refuses a workflow of another repository pinned to `main` and a missing `./` file and accepts a pinned one.
- `bash -n`, `shellcheck -S error` on `ci/prerelease.sh` and `ci/lint.sh`: clean. `ci/test_builds.py`: all pass.
- The selected-actions list holds the pin and both actions (read 2026-12-14).
- Not provable before a tag: the call itself, the output `tag` (the prerelease job runs on main and tags only), the pull request.

## 4. History

- **2026-12-14:** PR #36 merged; integration run 49393566684 green (job `registry` skipped there). The registry's URL rule takes any
  GitHub release since its PR #4. Alex: release (v0.4.2), whose tag run is the first call.
- **2026-12-14:** MultiCore cancelled the per-repository step (U37's draft stays uncommitted, nothing pushed) and sent the call after
  registry PR #6. Alex: go, with `maintained: trx64u`. Built on `u39-registry-job`.
  Branch run 49391480356 (c7e874f9) green: GitHub started it (no `startup_failure`: the pin is allowed), lint "workflow" and
  "workflow lint" ok, job `registry` skipped on a branch as its `if:` says, the `.cor` `0.4.2-dev+c7e874f9` through the emulator test.
