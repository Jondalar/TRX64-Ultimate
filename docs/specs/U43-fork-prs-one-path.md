# U43 — A fork's pull request builds no gateware: one path for every bitstream

**Status:** 🔨 built 2026-12-16 on branch `u43-fork-prs-one-path`, branch run 49901573514 green (S3); on `integration` (PR #46,
2026-12-16); open: the first fork pull request after the merge (S4).
**Repo:** TRX64-Ultimate: `.github/workflows/matrix.yml`, `.github/workflows/pipeline.yml` (comment), `ci/order.py`, `ci/test_builds.py`,
`CONTRIBUTING.md`, this spec, U27 D4, U31 §5, `TODO.md`. Kawari takes the same in its repository (D5).

## 1. Origin and problem

Contributor PR #45 (issue #43, the REU's double start under turbo) was the first fork pull request since U31. Its run took the builder's
path for outside commits (U27 D4) and failed twice, on two gaps in the builder that U31 had left (§4): first the key run, then the build.
Each new attempt needed Alex's click at `vivado`, and the bitstream was built on the builder, not on Hetzner.

Alex, 2026-12-16: if he has to merge the pull request anyway, there should be no extra hurdles and no other procedure afterwards; he
expected the build on Hetzner. Asked why it was so complicated: it came in layers. The builder's path for outside commits (MultiCore T276
P5, D26) is older than Hetzner; U27 put our pushes on Hetzner and left fork pull requests on the builder (D4), derived from the code
without asking what Alex expects from a fork pull request. Alex: "Umbauen und Kawari anweisen das auch so zu machen."

## 2. Decisions

- **D1: a fork's pull request builds no gateware anywhere.** GitHub gives a `pull_request` run from a fork no secret, so it cannot start
  the Hetzner server (`HCLOUD_TOKEN`), and no fork code runs on the builder either. The dispatcher's host for such a run is `none`.
- **D2: what its run does.** Lint and the benches on GitHub's runners (as before). When the commit's bitstream entry is released already
  (a change that leaves the gateware as it is), the bitstream job fetches it through `bitstreams-hetzner` (no gate, no secret) and the core
  and emulator lanes run. When the entry is missing, the bitstream, core and emulator jobs do not run and the summary says why. No
  approval at `vivado`: there is nothing to approve.
- **D3: the maintainer's step, the only one.** Read the change. Then push its head commit, unchanged and with the contributor as author,
  to a branch of this repository:
  ```
  git fetch origin pull/<n>/head
  git push origin <sha>:refs/heads/contrib/pr-<n>-<sha8>
  ```
  That push is an ordinary run (Alex's account: no click; `VIVADO_HOST` decides where Vivado runs, Hetzner today). Its checks belong to
  the same commit, so the pull request shows them. Merge the pull request itself; then delete the `contrib/` branch. A new head commit of
  the pull request gets a new branch (its own `<sha8>`; no force push).
- **D4: the builder keeps its path for outside commits** (rule c, the scratch job), which MultiCore's rows use; this repository no longer
  sends it a fork's work order. The two gaps are fixed there anyway (§4), so a `VIVADO_HOST=builder` run of ours keys and builds again.
- **D5: Kawari does the same** (Alex): told by peer message on 2026-12-16; their repository, their change.
- Supersedes U27 D4.

## 3. Design

- `matrix.yml`, step "Where Vivado runs": `VIVADO_HOST` gives `builder` or `hetzner` as before; a `pull_request` event (pipeline.yml runs
  the matrix for a fork's pull request only) sets `none` and says so in the summary.
- `ci/order.py`: `ORDER_HOST=none` is allowed; the builder's work order is empty, the outputs still name the missing entries.
- Job `approve`: not for `vivado_host` `none`.
- Job `bits`: runs for `none` only when nothing is missing; its environment is `bitstreams` for the builder, else `bitstreams-hetzner`.
  `core` and `emu` need `bits` and follow it. The keeper (`pipeline.yml` `vivado_server`) skipped fork runs already.
- The work-order summary for `none` with a missing entry: "No Vivado in a fork's pull request ...".

## 4. Checks

- **S1:** `ci/test_builds.py` green with the new case "order: none -> the builder's order is empty" (empty order, outputs `missing=true`
  and the entry); without `none` in `order.py` the case fails. Done 2026-12-16.
- **S2:** `matrix.yml` parses (PyYAML). Done 2026-12-16.
- **S3:** the branch's own push run: host `hetzner`, unchanged behaviour for a push. Done 2026-12-16: run 49901573514 green, its dispatcher
  "Vivado host of this run: hetzner (VIVADO_HOST is hetzner)".
- **S4:** the first fork pull request after the merge: host `none`, no `approve`, lint and benches green; `bits`, `core`, `emu` as D2.
  A fork run takes the workflows of its merge with the base, so this shows only after the merge. Open.
- The builder's two gaps, found on PR #45 and fixed in `trx64mc-builder` `main`: b2d5ae6 (the key-code lists of the fw and Kawari rows
  name `ci/code_hash.py` and its pins; the builder's key run of PR #45 then passed) and da3e0cc (the scratch job mounts the pinned
  libraries read-only; tests pin its four mounts). U31 §5.

## 5. Open

- S4.

## 6. History

- **2026-12-16:** PR #45's run failed on the builder twice (key run, build); both gaps fixed in the builder; Alex's decision; built on
  `u43-fork-prs-one-path` (S1, S2); PR #46; branch run 49901573514 green (S3); merged into `integration` (PR #46, Alex).
