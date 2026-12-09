# U26 — The USB pad as a Protopad (optional, beside the 1351 mouse)

**Status:** BUILT 2026-11-30 (P1-P3, P5); rebased onto `integration` 2026-12-07 (branch `u26-protopad2`, after U29 and U33: the registers
moved to 0x054-0x058), CI run 47900817068 green; on `integration` (PR #25), its tier 2 benches green in run 47926598823; in v0.4.0 (`main` 20e62b36, PR #28, 2026-12-08); P4 board test open (Alex). Spec 2026-11-29; Q1 answered from Steel Ranger 2's code, Q2-Q5
decided (D1-D4); no question open (§6). There is no Protopad (Alex 2026-11-29: only the design); games support it (Steel Ranger 2,
§2.1), so the guide and their code are the reference.
**Repo:** TRX64-Ultimate (RTL: `designs/c64_basic`, `cores/icepi`; trx64u: `base/menu.toml`, the TOML A, our library). MultiCore: no change
(the base's `[pad]` output "registers" exists; D2).
**Source:** Protovision, *Protopad Developer Guide* 2.2 (2023-06-18), handed over by Alex. **Number:** U26 (`TODO.md`).

## 1. Goal

The menu gets a setting **USB controller mode: Joystick / Protopad** (default Joystick, as today). With Protopad, the USB pad behaves in
the port picked by "USB Controller Port" as a Protovision Protopad does on a real C64:

- **General Compatibility Mode** (the pad's default): four directions and the primary action button on the five digital lines, the
  secondary and tertiary action buttons on POTX and POTY. A game without Protopad support sees a joystick; a game for multi-button
  sticks (Cheetah Annihilator) sees its extra buttons.
- **Native Mode**: a game that runs the guide's protocol reads all 12 buttons (D-pad, A, B, X, Y, L, R, Select, Start).

The 1351 mouse stays as it is. Joystick mode stays bit for bit what it is today.

## 2. What the guide fixes

**Compatibility mode (guide 3.1):** UP/DOWN/LEFT/RIGHT/ACTION primary = bits 0-4 of $DC00 (port 2) / $DC01 (port 1), 0 = pressed.
ACTION secondary = POTX ($D419), tertiary = POTY ($D41A), a value below $FF = pressed. PA6 / PA7 select port 2 / port 1 for the POT lines.

**Native mode (guide 3.2.1):** the five lines carry the protocol:

| Line | bit | Function |
|---|---|---|
| Data 0, 1, 2 | 0, 1, 2 | the C64 drives them low for the init, then reads them |
| Clock | 3 | C64 output; each toggle requests the next three buttons |
| Keep | 4 | C64 output; low keeps the transaction alive |

1. **Init:** the C64 drives bits 0-4 low (output, value 0). The pad latches its 12 buttons and holds bits 0-2 low as the handshake.
   The C64 releases bits 0-2 (input). If it reads 0 on all three, a Protopad is there; otherwise it ends and falls back to a joystick.
2. **Read:** with Keep low, each toggle of Clock puts the next three buttons on Data 2, 1, 0:

   | after | Clock | Data 2 | Data 1 | Data 0 |
   |---|---|---|---|---|
   | init | 0 | 0 | 0 | 0 |
   | toggle 1 | 1 | B | A | RIGHT |
   | toggle 2 | 0 | LEFT | DOWN | UP |
   | toggle 3 | 1 | START | SELECT | R |
   | toggle 4 | 0 | L | Y | X |

3. **End:** the C64 sets bits 0-4 to input. Keep goes high and the pad returns to compatibility mode.
4. **Timing:** the guide recommends 10 µs between port accesses (weak CIA drivers on a real port). Its fast routine reads
   one or two instructions after a write. We answer within a few C64 clocks of the write, so both of its routines work.

### 2.1 A game that reads it: Steel Ranger 2 (EasyFlash, Alex's copy)

Read with C64RE (scratch project `sr2`, finding "Steel Ranger 2 EF file 0 reads the Protopad natively").
- **Where:** directory entry 0 of the cartridge (bank 1 $8000, $233E packed bytes). The game's own LZ depacker (`$032A`) was run in
  the C64RE sandbox; the result runs at $0F80-$40EF.
- **The read ($407F-$40EE):** the guide's fast routine on port 2, byte for byte: DDR $00, value $00, DDR $FF, DDR $F8, the handshake
  `and #$07 / bne`, four reads with `asl x3 / eor $DC00`.
- **What it does with the bits:** `and #$20 / bne` tests bit 5 of the second pair, which is iteration 3's Data 2 = START. When that bit
  is **0**, it clears bit 4 (fire) of the joystick value it read before. So START works as fire, and **a 0 bit is a pressed button**.
- **No pad:** without the handshake it reads the joystick as usual.
- **File 1 (the game itself):** a second copy of the routine. Its packed bytes show `lda #$FF / sta $93` as the no-pad value of the extra
  buttons (all released), which also fits 0 = pressed. It was not unpacked: it spans several banks.
- **POT lines:** no access to POTX/POTY ($D419/$D41A) appears in the cartridge's bytes. They were scanned packed, so this is a hint,
  not proof. The game does not use the compatibility mode's extra buttons.

## 3. Where we were (code before U26, u24-c64re 8438e6f)

- **USB pad → C64, today:**
  - The base's pad service (`pad.h`) feeds `[pad] output = "joystick"`, `per_pad = true`, five buttons (`base/menu.toml:1030-1034`).
  - The joystick lines go through `c64_joy` (`gateware/c64_basic.toml`, 0x10180030/31, ultimate_sys) into `app_input.v`, where they are
    wired-ANDed with the physical port.
  - From there `c64_top.v:923-924` takes them into `.joy_a`/`.joy_b` as `{5'b0, ext_joy}`, and `c64_keyboard.v` merges them into the
    CIA's port lines. `joy_a` is port 1 (PB) and `joy_b` is port 2 (PA), `c64_keyboard.v:380-381, 412`.
- **POT:** `c64_keyboard.v:383-384` makes POTX/POTY "charged" from joystick bits 5/6, selected by PA6/PA7. The SID latches a charged line
  at once (`sid_pot.sv:64-68`), so a pressed button reads below $FF. `ext_joy` is 5 bits wide and never sets bits 5/6
  (`c64_top.v:923-924`; T47 §3), so today nothing reaches the POT lines from the app.
- **What the pad sees:** `c64_keyboard.v:83-84` holds the levels the CIA drives on the port lines.
  - `pa_out_od = ~ddra | pa_out` is port 2; `pb_out_biased` is port 1.
  - An input bit reads 1 (pulled up); an output bit reads its value.
  - These are the signals the native-mode responder must watch. They are internal to `c64_keyboard.v` today.
- **The base already carries 12 buttons:** `[pad] output = "registers"` with `regs` gives up to 16 buttons as a 16-bit word per player,
  written into TOML A properties (`descrec.py:1391-1410`, `pad.h` PAD_OUT_REGS).
  - `per_pad = true` keeps the one-port behaviour, and `pad.port` keeps picking register 0 or 1. So "USB Controller Port" still works.
  - T273 D4 checks only the shared Input rows (`descrec.py:672-692`); a row of the core's own may stand on the Input tab.
- **The real port:** `KBJOY_1_JOY` / `KBJOY_2_JOY` are FPGA inputs only (`top.v:72`, `pins.xdc:113-126`). A real Protopad plugged into the
  C64U never sees the C64's init, so it works there only in compatibility mode (§7).
- **Mouse:** the 1351 goes through the driver's port-1 output (`mouse_board.cc` BoardMousePots, `[mouse] kind = "pot1351"`).

## 4. Design

### 4.1 The word (menu, TOML A)

- `[pad]` (`base/menu.toml`) is `output = "registers"`, `per_pad = true`, 12 buttons:
  - names: `A, B, X, Y, L, R, Select, Start, Up, Down, Left, Right` (bit n = button n)
  - default: `face_right, face_bottom, face_top, face_left, l, r, select, start, up, down, left, right` (the SNES positions the Protopad copies)
  - `regs = ["trx_pad.port1", "trx_pad.port2"]`, resolved by descrec.py through `toml_a = "../gateware/c64_basic.toml"` at the file's top.
- TOML A block `trx_pad`, 0x101A0054, size 5, owner core: trx_io.v page 0 (byte registers on the app clock; 0x050-0x053 are U29's `pot`). trx_sys.v was not taken: its
  32-bit registers commit only on byte 3, and the base writes the word as two bytes.
  - `port1` (0x054-0x055), `port2` (0x056-0x057): the word, 1 = pressed.
  - `mode` (0x058): b0 port 1 is a Protopad, b1 port 2 (0 = joystick); b2 port 1's POT pulls off, b3 port 2's (D3).
  - `ident.caps3` b2 = 1: the bitstream has trx_pad. Our library writes nothing without it.
- `trx_io.v` hands `pad_cfg[27:0] = {mode, port2, port1}` to `top.v` → `c64_core.v` (`pad_cfg`) → `c64_top.v` (`ext_pad_cfg`).
  rtl_check covers the block.

### 4.2 The responder (`cores/icepi/c64_protopad.v`, C64 clock)

One instance per port in `c64_top.v` (`c64_protopad_1`: word [11:0], `drive` = CIA port B; `c64_protopad_2`: word [23:12], port A).
- The word, mode and POT-off bit cross from the app clock with two flip-flops.
- `drive` is the CIA's own drive of bits 0-4 (`~DDR | PORT`), taken in `c64_top.v` from the CIA's outputs.
- Outputs: five line pulls (ORed into `joy_a` / `joy_b` beside the physical port and `ext_joy`) and two POT pulls.

| State | Lines 0-4 | POTX / POTY | Leaves when |
|---|---|---|---|
| JOY (mode 0) | Up, Down, Left, Right, B | none | mode 1 |
| COMPAT | Up, Down, Left, Right, B (primary, D1) | A, Y (D1); none while the port's POT-off bit is set (D3) | `drive` bits 0-4 all 0 → NATIVE, word latched |
| NATIVE | bits 0-2: handshake 0 (pulled), then the table of §2 by the number of Clock changes; 3-4 not pulled | none | Keep (bit 4) driven 1 → COMPAT |

- The start is seen on the CIA's own drive, not on the merged line, so the pad's own pulls in COMPAT never start NATIVE.
- Data polarity in NATIVE: 0 = pressed (Q1, Steel Ranger 2 §2.1).
- After the fourth group, further clocks keep it: the guide does not define a fifth, and no pad exists to look.
- **Keyboard scans:** KERNAL's scan writes $DC00 = $00 (all columns low), which looks like a start. The real pad sees the same and
  reacts the same way: it pulls only bits 0-2, which the CIA already drives low, and the next column ($FE ...) raises Keep and ends it.
- **POT:** the POT pulls go into `c64_keyboard.v` on their own inputs (`pot_a`, `pot_b`), ORed with joystick bits 5/6 under the same
  PA6/PA7 select. They do not go through `joy` bit 5, which also presses SPACE (C64_FLAGS bit 8, joy_button_space).
  - Since U29, `c64_keyboard.v`'s `pot_x` / `pot_y` are `pot_port`'s `btn` (`cores/icepi/c64_top.v`, `cores/trx_sid/rtl/pot_port.v`): ORed
    with the comparators of the selected port, or on port 1 with the mouse's generator (POT_MODE b0). So D3's POT-off bit is still
    needed: without it A / Y would pull port 1's lines under the mouse's values.
  - The code selects `joy_a` (port 1) with PA6 and `joy_b` (port 2) with PA7. The guide's table says the opposite. The test PRG shows
    both selects (§5 P4) and the board answers which one is right.
- **Joystick mode** is the behaviour before U26: Fire = B, the default map (`face_bottom`).

### 4.3 The menu and our library

- Input tab (F5), two core settings, kept in the core's .cfg:
  - **USB controller mode** (`Joystick`, `Protopad`, default Joystick): `apply = "c64.pad_mode"`.
  - **USB controller port** (`Port 1`, `Port 2`, default Port 2): `apply = "c64.pad_port"`, which runs the base's `pad.port` (the
    register the pad writes), then our mode write. So the Protopad bit follows the port.
- `[poll] op = "c64.pad_pace"`: the base's `pad.poll` every 16 ms, and every 16th time (about 250 ms) the base's state `usb.mouse`.
  D3: while it is not "none", `mode` b2 (port 1's POT off) is set; it clears when the mouse leaves.
- `trx_pad.mode` is written only when the read value differs. A fresh bitstream (all 0) is set again within one mouse look.
- The operations are in `base/u64cfg.cc` (`op_pad_mode`, `op_pad_port`, `op_pad_pace`), registered in `base/lib_trx64u.cc`, and listed
  in `base/ops_trx64u.txt`.
- The mapping wizard ("Map buttons, port 2") asks for the 12 buttons in both modes (D2). In Joystick mode only the D-pad and B count.
- A custom map stored before U26 has 5 entries. It does not fit 12, so the base does not take it (`pad_map_from_text`) and the default
  applies once.

## 5. Plan

1. **P1 RTL — done:**
   - `cores/icepi/c64_protopad.v`.
   - `c64_top.v`: the CIA drives, the two instances, `ext_pad_cfg`.
   - `c64_keyboard.v`: `pot_a` / `pot_b`.
   - `trx_io.v`: the three registers (0x054-0x058 since the rebase), `pad_cfg`; `ident.caps3` b2 in `top.v`. The nine benches that instance `c64_core` tie `pad_cfg`
     to 0.
   - Bench `designs/c64_basic/sim/protopad` (`run.sh`, CI tier 1). It runs the guide's naive and fast routines as CIA writes and reads:
     every button alone, none, all and a mixed set; latching; the KERNAL scan; COMPAT POT and pot_off; JOY mode; the return to Protopad.
     Three mutants must fail (swap, keep, latch): good PASS, mutants FAIL 7 / 91 / 4.
2. **P2 TOML A — done:** block `trx_pad`, caps3 field `protopad`; rtl_check: 41 blocks, 190 properties agree.
3. **P3 menu — done:** `[pad]` registers and 12 buttons, the two rows, `[poll]`, the three operations, the golden list. Lint `core:trx64u`
   green; local pack checked; the emulator test green in CI (run 46559735972). ue2emu has no Protopad, so it only checks the menu side.
4. **P4 board (Alex) — open:**
   - `tests/protopad/protopad.prg` (source `protopad.asm`, `64tass -a`): per port the guide's fast routine, NATIVE YES/NO and the 12
     buttons (reversed = pressed); both joystick lines; POTX/POTY with PA6 and with PA7. Checked in the C64RE emulator: no pad there,
     so NATIVE NO, lines $1F, POT $FF.
   - Mode Protopad, port 2: NATIVE YES on port 2, every button lights its own label; port 1 NATIVE NO. The same with port 1.
   - Mode Protopad: A and Y move POTX / POTY below $FF under PA6 or PA7 (this answers §4.2's select). With a USB mouse plugged and the
     pad on port 1: no A/Y on POT.
   - Mode Joystick: NATIVE NO on both ports; the D-pad and B on the JOY line.
   - Steel Ranger 2 (EasyFlash): START on the USB pad in Protopad mode works as fire, and the game still plays in Joystick mode.
5. **P5 docs — done:** manual (`docs/manual/04-settings.md`, USB controller), this spec, TODO.

## 6. Open questions

- ~~Q1 Native data polarity~~: **0 = pressed**. Steel Ranger 2 treats a 0 bit of START as pressed (§2.1), the same pull-low as
  compatibility mode.
- ~~Q2 Which buttons are primary, secondary and tertiary~~ in compatibility mode: **D1** (Alex 2026-11-29): B primary (the fire line),
  A secondary (POTX), Y tertiary (POTY). The guide's recommended usage: B fire, A special, Y second fire.
- ~~Q3 The wizard asks for 12 buttons even in Joystick mode~~: **D2** (Alex 2026-11-29): accepted, no MultiCore change. The base's
  per-target button count (`pad_set_target`, T225) has no operation for a TOML core; an operation `pad.target` from MultiCore can add it
  later.
- ~~Q4 Mouse and Protopad on the same port~~: **D3** (Alex 2026-11-29): the mouse wins the POT lines of its port (port 1). While a
  mouse is plugged, a Protopad on port 1 has no A/Y on POT; its digital lines and native mode stay. Port 2, or no mouse: the full pad.
- ~~Q5 A real Protopad in the C64U's port~~: **D4** (Alex 2026-11-29): out of U26 (§7). The pins are inputs only, so native mode
  cannot work there; no real pad exists to need it.
- ~~Q6 Test games~~: Steel Ranger 2 (EasyFlash, Alex's copy; §2.1). The board test runs it: START on the pad must work as fire.

## 7. Out

- A real Protopad's native mode on the C64U's physical port (D4: the port lines reach the FPGA as inputs only, through the buffer
  `CIA_BUFFER_EN`; a real pad works there in compatibility mode only).
- The Protopad's other modes (Amiga, Atari XL, CPC; the guide documents only the C64 ones).
- trx64g (Gideon's FPGA: no RTL of ours).

## Status and history

- **2026-11-29:** spec written from the guide and the code (§3); nothing built. Alex: there is no Protopad, only the design, but games
  support it. Q6 closed: Steel Ranger 2 is the test game.
  - Q1 answered from Steel Ranger 2 (§2.1, read with C64RE): 0 = pressed.
  - D1 (Q2, Alex): compatibility mode's fire buttons are B, A (POTX), Y (POTY).
  - D2 (Q3, Alex): the wizard asks for 12 buttons in both modes; no MultiCore change. A per-mode count (`pad.target`) can come later.
  - D3 (Q4, Alex): the mouse wins the POT lines of its port; the Protopad keeps its digital lines and native mode there.
  - D4 (Q5, Alex): a real Protopad on the C64U's physical port is out (§7).
- **2026-11-30:** built (P1-P3, P5); P4 is Alex's board test.
  - The registers are in trx_io.v page 0 (0x050-0x054), not in trx_sys.v as §4.1 first said: the base writes the word as bytes.
  - POT has its own inputs in `c64_keyboard.v`, because joystick bit 5 also presses SPACE.
  - The code selects port 1's POT with PA6, the guide's table says PA7; the test PRG shows both.
- **2026-12-01:** GitHub run 46559735972 green (sims tier 2 with `protopad`, bitstream, emulator test): c64_basic WNS +0.040 ns,
  28,644 LUT (87.9 %; +140 against `u24-c64re`'s run 46559760817). On the way: the bench's mutant lines read as FAIL by `ci/sims.sh`
  (fixed), `pixlayer` red since U23 `e1976fc` (fixed there, U23 spec), sims timeouts on the hosted runner (`CI_SIMS_TMO_PCT` 150).
- **2026-12-07:** never merged (no PR); Alex: rebase and on to `integration`. `u26-protopad` rebased onto `integration` 591d0fb4 as
  `u26-protopad2` (no force push). Its U23 fix and two CI commits were already there and dropped. Conflicts:
  - `trx_io.v` page 0 0x050-0x053 is U29's `pot` block: `trx_pad` moved to 0x054-0x058 (RTL, header, TOML A, comments).
  - `top.v`, `c64_core.v`: U29's POT ports and U33's `bus_*` ports beside `pad_cfg`; `caps3` b2 kept (U29 took no caps bit).
  - `cores/icepi/c64_top.v`: U29's note "the unmerged U26 protopad's pots join btn when it lands" now says they do (through
    `c64_keyboard.v`'s `pot_x` / `pot_y`); `menu.toml`: U29's Mouse Sensitivity row stays after the two pad rows.
  - TOML A's line references (`trx_io.v:`, `top.v:`): stale since U33's register stage, recomputed from the commit each line was
    written in; `u64cfg.cc`'s D3 comment names U29's mouse registers.
  - Checks: benches `protopad`, `pot`, `trx_io`, `ui_buttons` PASS; yosys on `top.v`, `trx_io.v`, `c64_core.v`, `c64_top.v`,
    `c64_protopad.v`, `c64_keyboard.v`: no implicit nets; `rtl_check` (SDK 0.6.2): 42 blocks, 142 properties agree. The nine benches
    that instance `c64_core` (tier 2) change only by `.pad_cfg(28'd0)` and were not run here; `integration` runs them after the merge.
  - CI: run 47900817068 (#83, 20db528) green: c64_basic WNS 0.000 ns (all constraints met), emulator test version
    `u26-protopad2-20db528f`, 206 ops, 0 missing from the app, 0 not in the golden. Public tree run 47900865843 ended in GitHub's
    startup_failure ("An unexpected error has occurred") during the Actions outage, again on its re-run; the next push runs it anew.
  - Merged by Alex (PR #25, 21:03). The `integration` run after it (47918405229, tier 2 on one runner) was cancelled on Alex's word;
    the next one, after U34's merge, ran tier 2 spread over runners: run 47926598823 green, the nine `c64_core` benches among them.
- **2026-12-08:** on `main` (PR #28, 20e62b36) and released as v0.4.0 (pre-release `fw-v0.4.0-20e62b36`, tag run 47992000066 green);
  MultiCore pins it. P4 (board) still open.
