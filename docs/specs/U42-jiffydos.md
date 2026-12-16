# U42 — JiffyDOS in trx64u: the switch "ROM set" (Standard / JiffyDOS), ported 1:1 from Kawari's K11

**Status:** 🔨 spec 2026-12-15, Q2 answered 2026-12-16; waits for Kawari's K11 commit.
**Repo:** TRX64-Ultimate: `software/trx64u/base/` (`trx64u_ops.cc`, `menu.toml`, `lib_trx64u.cc`, `trx64u_ops.h`, `ops_trx64u.txt`),
`software/trx64u/tools/emu_ops.py` (the emulator test), the docs. No gateware change.
**Source (read only):** TRX64-Ultimate-Kawari K11 (`docs/specs/K11-jiffydos.md`, their main 97bea40), which follows MultiCore's T185
(the C128 core's "ROM set") and T182 D5.

## 1. Origin and problem

Alex, 2026-12-15: JiffyDOS in trx64uk (Kawari's K11, "the full version with a switch"); asked whether trx64u gets it too: "gerne. dann
macht ihr das beide bitte". Both cores share `base/` (`fx_roms`, `fx_drive_misc`, `op_after_roms`, `op_set_rom_store`, the `menu.toml`
rows) and `cores/icepi/c64_turbo.v`, so the port is 1:1.

Today a JiffyDOS KERNAL and drive ROM can be set by hand only ("Kernal ROM", "ROM for 1541/1581 mode"), two changes to go there and two
to go back. P1-P5 as K11 §1: one switch for KERNAL and drive A's ROM together; the person's own files, never shipped or searched; drive A
takes the JiffyDOS ROM of its type when one is selected; a missing or refused file falls back to the normal ROM with a message; Standard
is unchanged.

## 2. Design

K11 §2, unchanged except the settings file (`trx64u.cfg`):
- F5 > C64 > Machine, after "Char ROM": "ROM set" (Standard / JiffyDOS, default Standard), "JiffyDOS Kernal" (8 KB file).
- F5 > C64 > Drive extras, after "ROM for 1581 mode": "JiffyDOS 1541 ROM" (16 or 32 KB), "JiffyDOS 1581 ROM" (32 KB).
- F3: "Set as JiffyDOS Kernal / 1541 ROM / 1581 ROM", as "Set as 1541 ROM" does (copied into the ROM folder, name stored).
- `fx_roms`, `fx_drive_misc` and "Reload ROMs, reset" take the JiffyDOS file while the set is JiffyDOS and the file passes the check
  (size; reset vector into the ROM), else today's rows.
- Standard stays the default (MultiCore T185 D4).
- The switch takes effect at the next reset (Q2): "ROM set" and the three JiffyDOS file rows carry `when = "reset"`, so the base
  draws its ring mark on "ROM set" (Alex: "denk an den Kringel im UI"); at the menu's Reset the base holds the core, applies the
  reset-time settings and releases it, KERNAL and drive ROM switch together. The code reads the set applied at the last start or reset,
  not the stored value, so a live apply of another ROM row does not pull a new set in early.
- The turbo: no change planned (K11 §2: the IEC window in `c64_turbo.v`); S6 on the board decides.

## 3. Questions

- Q2 (shared with K11): at once or at the next restart? Alex, 2026-12-16 (relayed by Kawari, one answer for both cores): at the next
  reset, as the C128 core (MultiCore T185 D3).

## 4. Scenarios and tests

K11 §4 S1-S6 (a test drive ROM with a marker must keep the 1541's power-on checksum: the marker is paid back in filler bytes), in lane `core:trx64u` step 12 (`emu_ops.py`) for S1-S4 and on the board (Alex's own kit) for S5-S6. The ops golden
`base/ops_trx64u.txt` follows the new ops.

## 5. Status and history (newest first)

- 2026-12-16: Q2 answered (next reset, ring mark); Kawari builds K11.
- 2026-12-15: spec written; Alex's yes; Kawari sends the K11 commit when built and relays Q2.
