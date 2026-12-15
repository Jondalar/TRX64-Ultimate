# U40 — The documents describe TRX64 Ultimate as a core of MultiCore only

**Status:** ✅ done 2026-12-15 (branch `u40-docs-multicore-only`); the wiki is pushed with it.
**Repo:** TRX64-Ultimate: `INSTALL.md`, `README.md`, `CONTRIBUTING.md`, `.github/ISSUE_TEMPLATE/bug.yml` and `config.yml`, `docs/manual/*`
(a banner); the wiki (every page).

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
- Not changed: history (specs, ADRs, `docs/todo`, test records), code, and `docs/contracts/trx64u-firmware-handover.md` (both sides
  with Alex; its §2 still names the Gitea package and the stand-alone updater files).

## 3. Open

- The core's own F3 browser still offers "Run update" on a `.cfw` (`software/trx64u/base/menu.toml`, `base/cfwrun.cc`): code, not this
  item; Alex decides.
