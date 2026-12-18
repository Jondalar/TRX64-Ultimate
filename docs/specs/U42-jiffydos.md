# U42 — JiffyDOS in trx64u: the switch "ROM set" (Standard / JiffyDOS), ported 1:1 from Kawari's K11

**Status:** ✅ done 2026-12-18: on `integration` (PR #44), the files read from the core's own roms folder since U45; board S1-S6
passed (S5, S6 on 2026-12-18, Alex).
**Repo:** TRX64-Ultimate: `software/trx64u/base/` (`trx64u_ops.cc`, `menu.toml`, `lib_trx64u.cc`, `trx64u_ops.h`, `ops_trx64u.txt`),
`software/trx64u/tools/emu_ops.py` (the emulator test), the docs. No gateware change.
**Source (read only):** TRX64-Ultimate-Kawari K11 (`docs/specs/K11-jiffydos.md`; the code d13ddfc on their main, CI run 49746165097
green), which follows MultiCore's T185 (the C128 core's "ROM set") and T182 D5.

## 1. Origin and problem

Alex, 2026-12-15: JiffyDOS in trx64uk (Kawari's K11, "the full version with a switch"); asked whether trx64u gets it too: "gerne. dann
macht ihr das beide bitte". Both cores share `base/` (`fx_roms`, `fx_drive_misc`, `op_after_roms`, `op_set_rom_store`, the `menu.toml`
rows) and `cores/icepi/c64_turbo.v`, so the port is 1:1.

Today a JiffyDOS KERNAL and drive ROM can be set by hand only ("Kernal ROM", "ROM for 1541/1581 mode"), two changes to go there and two
to go back. P1-P5 as K11 §1: one switch for KERNAL and drive A's ROM together; the person's own files, never shipped or searched; drive A
takes the JiffyDOS ROM of its type when one is selected; a missing or refused file falls back to the normal ROM with a message; Standard
is unchanged.

## 2. Design

K11's code, ported by a three-way merge of d13ddfc onto our files and by hand where the trees differ. One difference: drive A of trx64u
is Gideon's 1541 only (Kawari's K1.8 made theirs a 1541 or a 1581, `mm_drive`), so there is no "JiffyDOS 1581 ROM" row, no 1581 F3 action
and no 1581 in the row "In use". The rest as K11:
- F5 > C64, section JiffyDOS (`trx64u.cfg`): "ROM set" (Standard / JiffyDOS, default Standard; T185 D4), "JiffyDOS Kernal" (8 KB) and
  "JiffyDOS 1541 ROM" (16 or 32 KB), each a file of the ROM folder (since U45 step 1 the core's own roms folder) or a path, first choice
  "None" (U45 step 2: file rows, the SDK's file selector, "No file" clears them; their operation checks the file and keeps its path); the state row "In use" (what the KERNAL and the 1541 run, "JiffyDOS", "stock" or "stock (refused)", and what the next reset
  changes), hidden while Standard is in force and stays so (T185 D5).
- F3: "Set as JiffyDOS Kernal" on an 8 KB `.bin` / `.64c`, "Set as JiffyDOS 1541 ROM" on a 16 or 32 KB `.rom` / `.bin`: the file is
  checked, copied into the flash's ROM folder (where that is not writable its own path is stored) and its name stored in the row. U45 step 1:
  nothing is copied, the file's path is stored. U45 step 2: F3 is the row's operation (`c64.set_jiffy_kernal`, `drive.set_jiffy_rom`).
- At the next reset (Q2): "ROM set" has `when = "reset"`, so the base draws its ring on it and runs its apply `c64.fx_romset` at the start
  and at each menu Reset with the machine held. That apply takes the set and both file rows into force (`jiffy_set`, `jiffy_file`), then
  puts the KERNAL and the drive ROM of that set. The file rows are texts, live in the record whatever `when` says and without ring
  (T187 D9); their apply `c64.fx_jiffy_file` does nothing (U45 step 2: file rows without ring, whose operation keeps the path only). `fx_roms` and `fx_drive_misc` (and "Reload ROMs, reset") read only the set in
  force, so the live apply of another ROM row does not pull a new set in early.
- The check of a file: its size, and its reset vector (`$FFFC`) points into the ROM's own place ($E000 for 8 KB, $C000 for 16 KB, $8000
  for 32 KB). A missing or refused file: the normal ROM of that role ("Kernal ROM", "ROM for 1541 mode"), and the message says why.
- The turbo: no change (K11 §2: the IEC window in `c64_turbo.v`); S6 on the board decides.

## 3. Questions

- Q2 (shared with K11): at once or at the next restart? Alex, 2026-12-16 (relayed by Kawari, one answer for both cores): at the next
  reset, as the C128 core (MultiCore T185 D3).

## 4. Scenarios and tests

| # | Solves | Scenario | Test | Where |
|---|---|---|---|---|
| S1 | P5 | Standard: the KERNAL at $E4B7 and drive A's ROM at $FF80 (read by the drive's own "M-R") are the stock bytes; back to Standard after JiffyDOS: the same | emulator test | `emu_ops.py` `k11_checks` (lane `core:trx64u` step 12) |
| S2 | P1 | JiffyDOS with a test KERNAL (the stock one with a marker in filler bytes, made by the test): the C64 reads the marker after the Reset, not before; also when set by F3's operation | emulator test | same |
| S3 | P3 | JiffyDOS with a test 1541 ROM (marker paid back in filler, so the drive's power-on checksum holds): the drive reads its marker after the Reset | emulator test | same |
| S4 | P2/P4 | a KERNAL without reset vector: refused, the stock KERNAL runs, "In use" says "stock (refused)"; F3's operation refuses it | emulator test | same |
| S5 | P1-P3 | `LOAD"$",8` and a program load with JiffyDOS on both sides, faster than Standard | board (Alex's own kit) | board session |
| S6 | §2 turbo | S5 with "Turbo control" on (Manual, the highest speed) | board (Alex's own kit) | board session |

The emulator test resets through `PUT /v1/machine:reboot` with the token (`POST /v1/ops/machine.cold_reset` opens the menu's question)
and resets the drive once after it: ue2emu takes a new drive ROM only at a drive reset that starts after the put, and the menu's Reset
holds the drive in reset across it. The board's drive reads its ROM from DDR (S5 shows it). The ops golden `base/ops_trx64u.txt` follows
the new ops and states.

## 5. Status and history (newest first)

- **2026-12-18:** S5 and S6 passed: Alex, 2026-12-18, on the board with `trx64u-u45b` (integration c467a06, SDK 0.6.7): "passt alles" to the list that named S5 (`LOAD"$",8` and a program load with
  JiffyDOS, faster than Standard) and S6 (the same with Turbo control Manual, the highest speed), the JiffyDOS files chosen with U45's
  selector.
- **2026-12-17:** board, the core of `integration` a273ee8: with the C128 core's `jiffydos_c64.bin` and `jiffydos_1541.bin` (put
  into `/flash/roms`, the only folder the rows list: U45, issues #48 and #49) and the set JiffyDOS, the JiffyDOS KERNAL is up after the
  reset (its READY screen). S5's loads and S6 open.
- 2026-12-16: merged into `integration` (PR #44, Alex).
- 2026-12-16: branch run 49748765464 green: every k11 line of the emulator test ok (S1-S4), the ops list 0 missing / 0 extra.
- 2026-12-16: built from Kawari's d13ddfc (no 1581: drive A is a 1541); Q2 answered (next reset, ring mark).
- 2026-12-15: spec written; Alex's yes; Kawari sends the K11 commit when built and relays Q2.
