# U40 — TRX64 Ultimate is a core of MultiCore only: the documents, and no `.cfw` run in the core

**Status:** 🔨 built 2026-12-15 on branch `u40-docs-multicore-only` (PR #41), branch run 49534585859 green, the wiki pushed; open: the
merge.
**Repo:** TRX64-Ultimate: `INSTALL.md`, `README.md`, `CONTRIBUTING.md`, `.github/ISSUE_TEMPLATE/bug.yml` and `config.yml`, `docs/manual/*`
(a banner); the wiki (every page); `software/trx64u`: `base/cfwrun.cc` (gone), `base/menu.toml`,
`base/lib_trx64u.cc`, `base/trx64u_ops.h`, `base/ops_trx64u.txt`, `app/toml_b.toml`.

## 1. Origin

Issue #40 (2026-12-15): a tester followed `INSTALL.md` ("File browser → the `.cfw` → Run Update", the TRX64 Ultimate Updater) on a
MultiCore host, whose file browser offers only A, S and P on a `.cfw`. Alex (MultiCore relayed it, then go here): this repository is no
stand-alone artefact, it runs only through MultiCore; we build no `.cfw`/`.ue2` and no Gideon UI any more. Alex's correction (via
MultiCore): MultiCore's own `.ue2`/`.cfw` is still the first installer from the original firmware, so a link to it stays.

## 2. What changed

- `INSTALL.md`: a guide to MultiCore's manual: first installation (MultiCore's installer, chapter 2), starting the core (4, 11.2, 12),
  updating (`.txu`, F3 → U, 9.3), the way back (R, chapter 14); a closing section on the stand-alone line up to 0.3.1 and that its update
  files are not supported.
- `README.md`: a core of MultiCore, not a firmware of its own; the monitor's RPC server answers while the core runs (it is a library
  of the core's app, `software/trx64u/README.md`), no "booting from flash"; the links: INSTALL, MultiCore 11.2, the old manual.
- `CONTRIBUTING.md` and the bug template: the release is trx64u's version and MultiCore's release; no `TRXBK` backup files; installing
  and updating go to MultiCore's issues; the area "installing, update or backup" is gone. `config.yml`: INSTALL and MultiCore 11.2.
- `docs/manual/*` and the wiki's pages: a banner "old state, no longer built" (release 0.3.1, the stand-alone firmware); "Run Update" on
  `.cfw`/`.ue2` gone from the file types; the updater's lines gone from the wiki's Capabilities, Architecture and Resources. The wiki's
  Home is rewritten (a core of MultiCore, the four links to MultiCore's manual, status 0.4.2).
- The core's own F3 browser offered "Run update" on a `.cfw` (op `update.run_record`, `base/cfwrun.cc`: it loaded the `.cfw`'s
  records to the DDR2 and jumped into the updater). Alex: it goes. Gone: the file, the `.cfw` file type of `menu.toml`, the op in
  `lib_trx64u.cc` and `trx64u_ops.h`, its line in `ops_trx64u.txt` (the emulator test checks the app's ops against it both ways), the
  source in TOML B. A `.cfw` in the core's F3 offers nothing now; MultiCore's host menu keeps its own A, S, P, U, R.
- Not changed: history (specs, ADRs, `docs/todo`, test records), code, and `docs/contracts/trx64u-firmware-handover.md` (both sides
  with Alex; its §2 still names the Gitea package and the stand-alone updater files).

## 3. Checks

- No reference to `cfwrun`, `run_record` or "Run update" left in `software`, `ci`, `tools`, `tests`. The branch run builds and links
  the app and runs the emulator test against `ops_trx64u.txt`.
- Branch run 49534585859 (c3aa0b34) green: the app links, the `.cor` `0.4.3-dev+c3aa0b34` (3958240 bytes, record 6 110 bytes smaller),
  the emulator test's ops check 420 lines against the app's 420.
