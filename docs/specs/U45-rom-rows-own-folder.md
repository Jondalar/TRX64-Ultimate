# U45 — trx64u's ROM rows: the core's own roms folder and the file selector

**Status:** 🔨 spec 2026-12-17 (issues #48, #49, Alex); branch `u45-rom-rows-own-folder`.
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

## 4. Checks

| # | What | How |
|---|---|---|
| S1 | lint, the app's build and link | branch run |
| S2 | the ops golden follows the new operations and the states that go | `base/ops_trx64u.txt`, emulator test |
| S3 | each row set by path through REST: a right file kept, a wrong size refused and the row unchanged; JiffyDOS as U42 S1-S4 | emulator test (`emu_ops.py`) |
| S4 | the board: a file in `/SD/cores/<core>/roms/` chosen with the selector in each row; U42 S5 and S6 with the JiffyDOS files there | board (Alex) |

## 5. History

- **2026-12-17:** spec; issues #48 and #49.
