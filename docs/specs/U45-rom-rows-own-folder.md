# U45 — trx64u's ROM rows: the core's own roms folder and the file selector

**Status:** ✅ done 2026-12-18: step 1 (#48, PR #50) and step 2 (#49, PR #51) on `integration`, SDK 0.6.7; board S4 passed
(Alex). In release v0.4.3 (`main` 70db4608, PR #54).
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
    `set_text` appended to the table; Alex: MultiCore builds it, after its #377, and says when an SDK release carries it) and the pin has moved: SDK 0.6.6 carries it (T323); pinned 2026-12-18 as 0.6.7, which also packs a file row (D8 F1). Kawari's trx64uk takes both steps 1:1.

- **D8 Step 2 as built (2026-12-18), where it differs from or adds to D2-D4.**
  - The operations, one per row: "Kernal ROM" `c64.set_kernal_rom`, "Basic ROM" `c64.set_basic_rom`, "Char ROM" `c64.set_char_rom`, "ROM for
    1541 mode" `drive.set_1541_rom`, "JiffyDOS Kernal" `c64.set_jiffy_kernal`, "JiffyDOS 1541 ROM" `drive.set_jiffy_rom` (the last two keep the
    names of their F3 operations). Gone: `c64.fx_roms` (no row's apply; `fx_roms` stays as the function `fx_romset`, "Reload ROMs" and the
    three rows call), `c64.fx_jiffy_file`, `drive.set_rom_store`, `c64.set_rom` and the six states `c64.roms_*`, `drive.roms_*`.
    `drive.fx_misc` stays for the other drive rows. Their argument is a string `path` (519 characters), not a path argument: the registry
    refuses an empty path argument (`ops.cc`), and "No file" passes "" (`menuctl.cc` `pick_take`); `desc_check.cc` asks for a string.
  - D4 covers "Set as Kernal / BASIC / char ROM" too: `c64.set_rom` went through `settings.set` (63 characters) and then called
    `c64.fx_roms`, which no row names any more; every "Set as ..." binds its row's operation (as MultiCore's C128: "Use as JiffyDOS C64 ROM"
    is `c128.use_jiffy_c64`, the row's operation). F3 "Set as 1541 ROM" checks the reset vector now (the row's check).
  - A bare name given to the operation (REST, a staged `.cfg` line) is checked in the own roms folder and kept as it is (D1).
  - A file row has no default (`descrec.py`): "ROM for 1541 mode" loses "1541.rom"; a `.cfg` that holds it, read at the start or by "Load
    settings", still runs the built-in ROM (`fx_drive_misc`); a staged `.cfg` line runs the operation, which takes it when the roms folder
    has a `1541.rom` (the file the start finds first) and refuses it otherwise, the row unchanged. An empty row reads "Not selected" (the SDK's text for kind 3, `menuctl.cc`), not "Built-in" / "None"; "No file" says
    "<row>: no file (the built-in ROM)". The JiffyDOS rows have `when = "reset"` (as the C128's); the base draws its ring on a choice row only.
  - The base keeps a file row's text without its operation in "Load settings" (F3 on a `.cfg`, `settings_ops.cc` `load_item`) and
    "Discard": "Kernal / Basic / Char ROM" from such a `.cfg` come in at the next reset (`fx_romset`), "ROM for 1541 mode" at once (the drive
    rows' live apply `drive.fx_misc` reads it). A `.cfg` beside a program is loaded before the run's reset, which takes them in.
  - `setlists.py` leaves file and folder rows out (they have no values).
  - F1 (found): SDK 0.6.6's `descrec.py` `check_ops` (`_setting_problem`, used by `cor_pack.py pack` and `check` with `--ops`) asks every
    `core_setting`'s operation for one int or enum `value`, a file row's too, while the base at run time (`desc_check.cc`) asks a file row's
    for one string `path`. Both cannot hold: `pack_cor.sh` stops with "6 problem(s) against the application's operations". MultiCore's C128
    has file rows but no ops golden, so this check never ran on one (their main and integration of 2026-12-18 unchanged). The fix is
    MultiCore's (`check_ops`: a file row's operation takes one string `path`). Asked 2026-12-18 (Alex's go); fixed in SDK 0.6.7
    (MultiCore T239.3 D17: `check_ops` asks a file row's operation for one text `path`, as `desc_check.cc`), pinned the same day.

## 4. Checks

| # | What | How |
|---|---|---|
| S1 | lint, the app's build and link | branch run |
| S2 | the ops golden follows the operations and states (step 1: none expected to change) | `base/ops_trx64u.txt`, emulator test |
| S3 | step 1: the lists name the own folder's files; a bare name and a path read; F3 stores the path, no copy; JiffyDOS as U42 S1-S4. Step 2: each row set by path through REST, a wrong size refused and the row unchanged | emulator test (`emu_ops.py`) |
| S4 | the board: a file in `/SD/cores/<core>/roms/` offered and chosen in each row (step 2: with the selector); U42 S5 and S6 with the JiffyDOS files there | board (Alex) |

## 5. History

- **2026-12-20:** in release v0.4.3 (`main` 70db4608, PR #54); issues #48 and #49 closed by that merge.
- **2026-12-18:** S4 passed: Alex, 2026-12-18, on the board with `trx64u-u45b` (integration c467a06, SDK 0.6.7): "passt alles" to the list: the selector on "JiffyDOS Kernal" and "JiffyDOS 1541 ROM"
  from `/SD/cores/trx64u-u45b/roms/`, the wrong file refused with the row unchanged, ROM set JiffyDOS after the reset, "Kernal ROM"'s
  selector and "No file", and U42 S5/S6. PR #51 merged (c467a06; integration run 50311584089 green on its rerun), PR #52 (contract T287,
  registry pin, the CI token) merged (bb3cbf4).
- **2026-12-18:** Alex accepts MultiCore's T287 ("Joystick in menus", the host's F8 setting, Off by default) that the pin brings into
  trx64u's menu (0.6.5, `run.cc`): `docs/contracts/trx64u-firmware-handover.md` takes MultiCore's text with "Proposal" struck on both
  sides (and its T285 lines: `trx64g.cor` left MultiCore's package 2026-12-04).
- **2026-12-18:** step 2 on SDK 0.6.7 (`sdk.pin`: release `sdk-0.6.7`, MultiCore main 2fa7d7f0, base 4.3; tarball SHA-256 as GitHub's digest
  and the release's SHA256SUMS; API headers as 0.6.6; `libs/shared.toml` unchanged). 0.6.7 has F1's fix (`descrec.py` `check_ops`) and T321
  S11 (a core without the library `mouse` drops USB mouse reports; `app/toml_b.toml` links it, so not trx64u). `pack_cor.sh` with the SDK's
  own tools: the app links, `trx64u.cor` packs (`--ops`, heap 0x9352A0) and passes `cor_pack.py check` (sha256 f5ebf535); `--emu`: `u45`
  50/50 and `k11` 25/25 ok, the ops list 433 lines, 0 missing, 0 not in the golden (S2, S3).
- **2026-12-18:** step 2 built (D2, D3, D4; D8): the six rows `file = true` with their own operations (`trx64u_ops.cc` `rom_row`: the check,
  `set_text` behind `SVC_HAS`, then `fx_roms` / `fx_drive_misc`, the JiffyDOS rows nothing), F3's "Set as ..." bound to them, the pick lists
  and states gone, `jiffy_file` and the drive's last-ROM buffers 128 characters, `c64_set_rom` (`c64core.cc`) gone, `setlists.py` skips
  file rows. The golden 433 lines (4 operations added, 4 operations and 6 states removed, 2 operations changed to a string `path`). Checks: `fetch_sdk.sh
  --release`; the app builds and links in `u64-build-env` (bitstream of `fw-bit-c64u-2cb4558165227250`, commit 4070f777), but `trx64u.cor`
  does not pack on the pinned SDK: F1. With `descrec.py` patched in a copy mounted over the SDK's `tools/` for the probe (a file row's
  operation checked for one string `path`; the `.sdk` itself untouched) it packs (symcheck, `--ops`, heap 0x935340) and passes `cor_pack.py
  check`, sha256 b7a570fb...3e73; `rtl_check.py lint-src` (68 files), ruff (CI's selection) and `py_compile` clean. Emulator on that `.cor`:
  the ops list 433 lines (215 operations, 218 states), 0 missing / 0 extra (S2); `u45_checks` 50 lines ok (each row empty at the start;
  a wrong size refused for all six and a missing reset vector for the four KERNAL and drive rows, the row unchanged; each set by path
  through REST kept, the text the path; Kernal, Basic, Char markers at once, the 1541's at the drive's reset; "" clears each row and the
  built-in ROMs run again; a bare name through the operation; `old.cfg` through "Load settings": the 1541 at once, the KERNAL at the reset;
  `std.cfg`'s "1541.rom" the built-in ROM; F3: an 8 KB file refused, a 73-character path refused by REST `settings.set` and kept by F3, a
  141-character one refused ("127 characters"); F3 "Set as Kernal ROM" at once) and `k11_checks` 25 lines ok (S4's refused KERNAL now
  reaches the row through a `.cfg`: the operation refuses it). Negative control: the operation without `set_text` fails the test at the
  first path ("the row could not keep the path", exit 2); restored, the rebuilt `.cor` is b7a570fb...3e73 again. The menu in the emulator
  (PNGs): F5 > C64 with the six rows, RETURN on "JiffyDOS Kernal" opens the selector at the stick ("No file" on top), a 3.9 MB file refused
  with the reason, `k11/jk.bin` taken (the row reads `jk.bin`, the text `/usb0/k11/jk.bin`), "No file" on "Kernal ROM" clears it.
- **2026-12-18:** step 2, phase A (facts, no row changed): `sdk.pin` 0.6.6 (release `sdk-0.6.6`, MultiCore main 5e6bd9df, base 4.3; tarball
  SHA-256 as GitHub's digest and the release's SHA256SUMS; `VERSION`'s hashes). `fetch_sdk.sh --release`, the app's build and link in
  `u64-build-env`, `trx64u.cor` packs (ops and heap checks) and passes `cor_pack.py check`; `rtl_check.py lint-src` and `check` (42 blocks, 142
  properties), the monitor gate test (41 checks), ruff and `py_compile` clean. Emulator: `u45_checks` and `k11_checks` every line ok; the ops
  list 439 lines, 0 missing, 1 not in the golden: the base's `config.load_job` (T312, SDK 0.6.4), which the golden now lists (S2). Found: the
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
