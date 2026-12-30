# U39 — A published release hands its trx64u.cor to the registry of MultiCore cores

**Status:** ✅ done 2026-12-15: the publish of release v0.4.2 started `registry.yml` (run 49443075909), which opened registry PR #15.
**Repo:** TRX64-Ultimate: `.github/workflows/registry.yml` (new), `.github/workflows/pipeline.yml` (the tag-time job of the first build gone
again), `ci/prerelease.sh` (its step output gone again), `ci/lint.sh` (check "workflow"), `tools/release_trx64u.sh` (its header).

## 1. Origin

MultiCore T239.4.5: the registry of MultiCore cores (`trx64-mc/registry`) lists one entry per core; the MultiCore host installs from its
index. A first plan had each core repository build its own entry and pull request (here: U37, a local draft, never committed, discarded).
Alex, 2026-12-14 (MultiCore relayed it): one publish workflow in the registry instead, `publish-entry.yml`, called by each core repository.
The first build of U39 called it from the tag run with the CI pre-release `fw-v<x.y.z>-<sha8>` (PR #36). Then Alex, 2026-12-14: "Only
releases go into the registry. No pre-release stuff." The registry refuses pre-releases since `d7420ea1`. Alex's go here for the rebuild.

## 2. Design

- `.github/workflows/registry.yml`, triggers `release: published` and `workflow_dispatch` (input `tag`, a published release of this
  repository). Job `registry`, `if:` a dispatch or a release that is no pre-release, calls
  `trx64-mc/registry/.github/workflows/publish-entry.yml@d7420ea10abfd76618462859371049f34ea980a4` with
  - `release`: the release's tag (`github.event.release.tag_name`, or the input), the release and the project at their defaults (this
    repository),
  - `maintainer: Jondalar`, `maintained: trx64u` (state maintained, else experimental), `app-id` from the variable `REGISTRY_APP_ID`,
  - the secrets `REGISTRY_APP_KEY` and `REGISTRY_SSH_KEY` by name (`secrets: inherit` does not reach a workflow of another owner); job
    permissions `contents: read`.
- The release is the one `tools/release_trx64u.sh --publish` makes from the tag build's pre-release: it holds `trx64u.cor` and
  `SHA256SUMS`, which lists it. The script publishes with the person's `gh` login (a draft, then published); a release made with
  GITHUB_TOKEN would start no workflow.
- The called workflow reads `trx64u.cor` and `SHA256SUMS` of that release, refuses a pre-release, writes and signs `cores/trx64u.toml` and
  opens the pull request as the organization's App (`trx64-mc-publisher`). The `.cor`'s version must be SemVer (U38).
- The pin must be in the repository's allowed actions, and so must the actions inside the called workflow (`actions/checkout` at
  11bd7190, `actions/upload-artifact` at ea165f8d): otherwise GitHub refuses the run at its start. All three are in (read 2026-12-14).
- `pipeline.yml` and `ci/prerelease.sh` are as before U39 (the job `registry` and the output `tag` of job `prerelease` are gone).
- `ci/lint.sh` check "workflow": a job's `uses:` is a file of this tree or a workflow of another repository pinned by a 40-hex commit (from
  the first build). `tools/check_workflows.py` rule 4 demands the pin.

## 3. Checks

- `tools/check_workflows.py --selftest` and over `.github` (with `registry.yml`): ok. The check "workflow" of `ci/lint.sh`: ok; on a test file
  it refuses a workflow of another repository pinned to `main` and a missing `./` file and accepts a pinned one (first build).
- `bash -n`, `shellcheck -S error` on `ci/prerelease.sh` and `tools/release_trx64u.sh`: clean. `ci/test_builds.py`: all pass. Public tree:
  clean.
- The trigger, the call and the pull request: proven by the publish of v0.4.2 (section 4). `workflow_dispatch` can repeat a call for a
  published release.

## 4. History

- **2026-12-30:** the publish of v0.4.5 started run 52841799948 (success), the first with two files: registry PR #183 "trx64u 0.4.5 (v0.4.5)" names
  `trx64u.cor` as `[t50]` and `trx64u_100T.cor` as `[t100]`.
- **2026-12-22:** the publish of v0.4.4 started run 51023957230 (success), which opened registry PR #63 "trx64u 0.4.4 (v0.4.4)" for the
  release's `trx64u.cor`, SHA-256 80481432…, size 3974261; its checks passed and the registry merged it.
- **2026-12-27:** the pin moved to `7f571837` (U54): the same workflow file, its tools know both FPGA parts and make one entry with a table per part from
  `trx64u.cor` and `trx64u_100T.cor`. Allowed in this repository's actions the same day; it runs with the next release.
- **2026-12-20:** the publish of v0.4.3 started run 50623912116 (success), the first run on `publish-entry.yml@2a65fdb2`: jobs `check` and
  `send` passed, registry PR #48 "trx64u 0.4.3 (v0.4.3)" (url the release's `trx64u.cor`, SHA-256 18c1b2f3…, size 3935153), whose checks
  `check`, `decide` and `merge` passed and which the registry merged.
- **2026-12-18:** MultiCore T239.4.6 (Alex): an entry carries `listed` (hidden, test, stable); `publish-entry.yml` takes it from
  trx64-mc/registry 2a65fdb2 on, an id not named is stable. trx64u is stable (only releases go into the registry: Alex 2026-12-14, MultiCore T239.4.5 D13), so
  `registry.yml` passes no `listed`. The pin moved to `2a65fdb2` the same day (Alex: "Wir sind Client vom Workflow, wenn der sich
  ändert, müssen wir nachziehen"): MultiCore had put `publish-entry.yml@2a65fdb2` into this repository's allowed actions; the three
  actions it calls that were not allowed (`actions/checkout@3d3c42e5`, `actions/download-artifact@9000827c`,
  `actions/upload-artifact@cf430e03`; `sha_pinning_required`, selected actions) were added. Its jobs ask `contents: read`, as the caller
  gives, and take the same secrets. First run with v0.4.3 (2026-12-20, above).
- **2026-12-15:** `tools/release_trx64u.sh --publish` published v0.4.2; its `release: published` started run 49443075909 (success),
  `publish-entry.yml` at `d7420ea1` signed the entry and opened registry PR #15 "trx64u 0.4.2 (v0.4.2)" as `trx64-mc-publisher`: url
  the release's `trx64u.cor`, SHA-256 6da82473… and size 3961201 as the release, state maintained, idcode 0362c093; the registry's
  checks `check` and `decide` passed (its merge is the registry's).
- **2026-12-14:** Alex: only releases go into the registry. Rebuilt on `rel-v042-docs` (PR #37): `registry.yml` on a published
  release, pinned to `d7420ea1` (the registry refuses pre-releases from it); the tag-time job and the prerelease output gone again.
  Branch run 49402349447 (00ea26a9) green: lint "workflow" and "workflow lint" ok, the `.cor` `0.4.2-dev+00ea26a9` through the
  emulator test. `registry.yml` is not on the default branch yet, so GitHub lists no workflow of that name (404) until the merge into main.
- **2026-12-14:** PR #36 merged; integration run 49393566684 green (job `registry` skipped there). The registry's URL rule takes any
  GitHub release since its PR #4. Alex: release (v0.4.2), whose tag run is the first call.
- **2026-12-14:** MultiCore cancelled the per-repository step (U37's draft stays uncommitted, nothing pushed) and sent the call after
  registry PR #6. Alex: go, with `maintained: trx64u`. Built on `u39-registry-job`.
  Branch run 49391480356 (c7e874f9) green: GitHub started it (no `startup_failure`: the pin is allowed), lint "workflow" and
  "workflow lint" ok, job `registry` skipped on a branch as its `if:` says, the `.cor` `0.4.2-dev+c7e874f9` through the emulator test.
