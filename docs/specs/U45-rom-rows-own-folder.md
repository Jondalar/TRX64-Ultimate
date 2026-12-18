# U45 — trx64u's ROM rows: the core's own roms folder and the file selector

**Status:** 🔨 spec 2026-12-17 (issues #48, #49, Alex); branch `u45-rom-rows-own-folder`. Built in two steps (§3 D7, Alex): step 1 (#48:
D1, D4 on the rows as they are) built 2026-12-17, emulator S2 and S3 of step 1 ok, branch run 50081940486 green (S1); PR #50 (on `integration`, 4f002b6); open: S4 (board). Step 2 (#49: D2, D3) on
branch `u45-step2-file-rows`: SDK 0.6.6 (MultiCore T323, `SvcSettings::set_text`) pinned 2026-12-18, built, emulator run (phase A, §5); the
rows themselves wait for Alex's decisions on the findings.
**Repo:** TRX64-Ultimate: `software/trx64u/base/menu.toml`, `trx64u_ops.cc`, `trx64u_ops.h`, `lib_trx64u.cc` (the operations' table),
`base/ops_trx64u.txt` (the golden), `software/trx64u/tools/emu_ops.py` (the emulator test), the docs that name `/flash/roms`.

## 1. Origin

Alex, 2026-12-17, the board test of U42 with the core of `integration` a273ee8: JiffyDOS files put into the core's own folder were not
offered, the rows listed `/flash/roms`, and a file not in the list had to be typed. "Der TRX 64 Ultimate Core soll alles so machen wie die
Nicht-Gideon-Cores. Das heißt, der muss seine ROMs suchen in seinem eigenen Ordner ROMs und nicht unter Flash-ROMs. Und zweitens, wenn ich
die ROM-Datei manuell auswählen will, dann muss ich sie mit der Hand den Pfad eintippen. Da soll ja dann eigentlich der Dateibrowser kommen
... mach dir Issues und bau das richtig." Issues #48 (the folder) and #49 (the selector). Kawari's trx64uk has the same rows and operations
(their check, 2026-12-17) and ports this 1:1 after the merge, its 1581 rows on top.

## 2. Today (the code of a273ee8)

- Six rows of `menu.toml`: "Kernal ROM", "Basic ROM", "Char ROM" (apply `c64.fx_roms`), "ROM for 1541 mode" (apply `drive.fx_misc`, default
  `1541.rom`), "JiffyDOS Kernal", "JiffyDOS 1541 ROM" (apply `c64.fx_jiffy_file`, which does nothing). Each is `text = true` with a `pick`
  state that lists the files of `/flash/roms` of the ROM's size (`rom_choices`); the SDK ends such a list with "Enter manually", its text
  editor.
- A name without `/` is read from `/flash/roms` (`load_rom`, `rom_path`, the drive ROM in `fx_drive_misc`). F3 "Set as 1541 ROM"
  (`op_set_rom_store`) and "Set as JiffyDOS Kernal / 1541 ROM" (`jiffy_store`) copy the file into `/flash/roms` and store its name.
- The start: the SDK finds BASIC, KERNAL, CHAR and the 1541 ROM by name (`[[rom]]` of `desc.toml`) in the core's own roms folder
  (`rom_own_dir`, SDK `romfind.h`, T148 D2). "ROM Set"'s apply `fx_romset` runs at the start and at every reset and calls `fx_roms` and
  `fx_drive_misc`, which put a chosen file over the built-in ROM.

## 3. Design

- **D1 (#48) The folder.** The core's own roms folder, `rom_own_dir(c->cor_path)` (`<dir>/<name>/roms` for `<dir>/<name>.cor`). Nothing in
  trx64u reads, lists or writes `/flash/roms` any more. A row's value is a path. A value without `/` (a `.cfg` from before: `1541.rom`, a
  name chosen from `/flash/roms`) is a name in the own roms folder; with no `.cor` (no own folder) it is no file, the row runs the built-in ROM
  and the message says why.
- **D2 (#49) The selector.** The six rows become file rows (`file = true`, the SDK's setting kind 3), as the file rows of MultiCore's cores
  (the C128's "JiffyDOS C64 ROM"): RETURN opens the SDK's file selector, "No file" on top clears the row. An empty row: Kernal, Basic, Char
  and 1541 run the built-in ROM (the file the start found in the own folder), the JiffyDOS rows have none. The pick lists and their states
  (`state_roms_*`) go.
- **D3 The rows' operation.** The apply of a file row takes `path` (the SDK calls it from the selector and from the REST setting call; a
  start or reset never runs it, SDK `regset.cc`). It checks the file (its size; a KERNAL and a drive ROM also the reset vector, `rom_ok`) and
  refuses a wrong one with the reason, the row unchanged; a kept file's path is stored in the row (as the C128's `use_kit`). Then as before:
  Kernal, Basic, Char and 1541 come into force at once (what `fx_roms` / `fx_drive_misc` did as the rows' apply), the JiffyDOS rows at the
  next reset (U42 Q2). The start and every reset: unchanged, `fx_romset` calls `fx_roms` and `fx_drive_misc`, which read the rows' paths (D1).
- **D4 F3.** "Set as 1541 ROM", "Set as JiffyDOS Kernal" and "Set as JiffyDOS 1541 ROM" call the row's operation with the file's path (D3);
  nothing is copied.
- **D5 Not changed.** F3 "Load Kernal" (this session only), the ROM set, the `[[rom]]` names of the start, the rows' keys (the REST names).
- **D6 Where the selector opens.** In the folder of the file selected now, else where the menu's browser is, else the first USB stick (SDK
  `begin_pick_file`, `start_path`): an empty row does not open at the own roms folder. That would be a change of MultiCore's SDK; not asked
  (no requests to MultiCore without Alex's go).

- **D7 Two steps (Alex, 2026-12-17).** SDK 0.6.3 gives a library core no way to keep a file row's path: the base only calls the row's
  apply (menuctl `pick_take`, `settings_ops.cc:37` REST, `:310` a staged `.cfg`), the apply must store the path itself, and the library's
  settings group (`include/svc_settings.h`) has no text write (`set` refuses a text; `settings.set` on a kind-3 key calls the apply again).
  The C128 stores it with the base-internal `c->settings->set_text`, outside the SDK's contract for a core (`include/`). So:
  - **Step 1 (#48), now:** D1 and D4 on the rows as they are (`text = true` with `pick`): the lists show the files of the own roms folder
    of the role's size (the library reaches it as `ctx->core_folder("roms")`, the same folder as `rom_own_dir`), a bare name is read
    there, F3 "Set as ..." checks the file and stores its path, nothing is copied. "Enter manually" stays until step 2.
  - **Step 2 (#49):** D2 and D3 when MultiCore has published an SDK whose settings group writes a text (asked 2026-12-17: an entry
    `set_text` appended to the table; Alex: MultiCore builds it, after its #377, and says when an SDK release carries it) and the pin has moved: SDK 0.6.6 carries it (T323), pinned 2026-12-18. Kawari's trx64uk takes both steps 1:1.

## 4. Checks

| # | What | How |
|---|---|---|
| S1 | lint, the app's build and link | branch run |
| S2 | the ops golden follows the operations and states (step 1: none expected to change) | `base/ops_trx64u.txt`, emulator test |
| S3 | step 1: the lists name the own folder's files; a bare name and a path read; F3 stores the path, no copy; JiffyDOS as U42 S1-S4. Step 2: each row set by path through REST, a wrong size refused and the row unchanged | emulator test (`emu_ops.py`) |
| S4 | the board: a file in `/SD/cores/<core>/roms/` offered and chosen in each row (step 2: with the selector); U42 S5 and S6 with the JiffyDOS files there | board (Alex) |

## 5. History

- **2026-12-18:** step 2, phase A (facts, no row changed): `sdk.pin` 0.6.6 (release `sdk-0.6.6`, MultiCore main 5e6bd9df, base 4.3; tarball
  SHA-256 as GitHub's digest and the release's SHA256SUMS; `VERSION`'s hashes). `fetch_sdk.sh --release`, the app's build and link in
  `u64-build-env`, `trx64u.cor` packs (ops and heap checks) and passes `cor_pack.py check`; `rtl_check.py lint-src` and `check` (42 blocks, 142
  properties), the monitor gate test (41 checks), ruff and `py_compile` clean. Emulator: `u45_checks` and `k11_checks` every line ok; the ops
  list 439 lines, 0 missing, 1 not in the golden: the base's `config.load_job` (T312, SDK 0.6.4); the golden is not changed (Alex). Found: the
  base adds the rows "ROM BASIC", "ROM KERNAL", "ROM CHAR", "ROM 1541 drive" (T311, `romfind.cc` `rom_choice_extend`); they exist
  (`settings.get`) but stand in no tab of our menu (every settings tab names its groups; the rows have no group and no apply, `menutree.cc`),
  and no `hide` reaches them (`contrib.cc` hides contributed and `base.*` rows only). A choice set through REST acts at once and is what
  "Built-in" means for us: "ROM KERNAL" = `jk.bin` with "Kernal ROM" empty runs `jk.bin`, also after the menu's Reset (our empty row calls
  `machine.put_builtin_rom`, which scans with the choice, `boot.cc`); "Kernal ROM" set wins; Auto runs the stock one again. T287: the menu
  reads no joystick line unless the host hands over "Joystick in menus" On (the log: `menus: joystick off`).
- **2026-12-17:** step 1: branch run 50081940486 (de766be7) green: lint, the `.cor`, the emulator test (S1). PR #50.
- **2026-12-17:** step 1 built (`trx64u_ops.cc`). `rom_dir` is `ctx.core_folder("roms")` (the folder `rom_own_dir` names); `rom_path` takes a
  path as it is and reads a bare name there. The six lists (`state_roms_*`) name the files of that folder of the role's size by their bare
  names (a pick row's value holds 66 characters, picklist.h; the row shows the short name), with a note when the core has no roms folder. A
  bare name is read there by `fx_roms`, the drive ROM of `fx_drive_misc` and the JiffyDOS files; without a roms folder it is no file: the
  built-in ROM runs (a JiffyDOS row: "stock (refused)") and the message says why. F3 "Set as 1541 ROM" (`drive.set_rom_store`, size 16 or
  32 KB) and "Set as JiffyDOS Kernal / 1541 ROM" (size and reset vector) check the file as before and store its path through
  `settings.set`, which takes at most 63 characters (`settings_ops.cc` set_args): a longer path is refused with the reason, the row
  unchanged. Nothing is copied. "Set as Kernal / BASIC / char ROM" (`c64.set_rom`) stored the path already: unchanged. `fx_romset` and
  "Reload ROMs" join what the ROM rows and the drive row say (`roms_and_drive`). No operation or state came or went. Comments fixed
  (`menu.toml` F3 and JiffyDOS rows, `desc.toml` ROM names), U42 §2 marked. Checks: the app builds and links in `u64-build-env` on SDK
  0.6.3 and `trx64u.cor` packs and passes `cor_pack.py check`; `rtl_check.py lint-src`, ruff and `py_compile` clean. Emulator (ue2emu
  starts the core from its `.cor`, so its roms folder is `/Usb0/cores/trx64u/roms`, holding the four start ROMs and the three k11 test
  files): the ops list 438 lines, 0 missing / 0 extra (S2); `u45_checks` (each list is the folder's files of its size; "Kernal ROM"
  `jk.bin` by bare name at once, empty again the built-in; "ROM for 1541 mode" `jd1541.bin` by bare name; F3 "Set as 1541 ROM" refuses an
  8 KB file and a 73-character path with the row unchanged, keeps a right file's path, the drive runs it) and `k11_checks` (U42 S1-S4 with
  the JiffyDOS KERNAL by bare name and the 1541 by path; F3 "Set as JiffyDOS Kernal" stores the path): every line ok (S3 step 1).
  Negative control: `rom_dir` pointed at the flash's old folder, the test fails at the first list (`basic.bin`, `kernal.bin` there, not
  the folder's `jk.bin`, `jkbad.bin`; exit 2). Not covered by the emulator: a core without its `.cor` (the test starts it from the `.cor`).
- **2026-12-17:** the build stopped at D3 before any change: SDK 0.6.3 has no text write for a library (D7). Alex: ask MultiCore for one,
  build #48 now (step 1). Asked MultiCore the same day.
- **2026-12-17:** spec; issues #48 and #49.
