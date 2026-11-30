# U26 — The USB pad as a Protopad (optional, beside the 1351 mouse)

**Status:** BUILDING 2026-11-30 (Alex: go). Spec 2026-11-29; Q1 answered from Steel Ranger 2's code, Q2-Q5 decided (D1-D4); no question open (§6). Ready to build. There is no Protopad (Alex
2026-11-29: only the design); games support it (Steel Ranger 2, §2.1), so the guide and their code are the reference.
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

## 3. Where we are (code)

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

- `[pad]` becomes `output = "registers"`, `per_pad = true`, 12 buttons:
  - names: `A, B, X, Y, L, R, Select, Start, Up, Down, Left, Right`
  - default: `face_right, face_bottom, face_top, face_left, l, r, select, start, up, down, left, right` (the SNES positions the Protopad copies)
  - `regs = ["trx_pad.port1", "trx_pad.port2"]`
- New TOML A block `trx_pad` (trx_sys.v page 0, a free 16-byte range found at build time):
  - `port1`, `port2`: 16 bits each, the word.
  - `mode`: b0 = port 1 is a Protopad, b1 = port 2 (0 = Joystick); b2 = port 1's POT pulls off, b3 = port 2's (D3: a mouse holds them).
- The base writes the word as it writes any register pad; rtl_check covers the block.

### 4.2 The responder (`designs/c64_basic/protopad.v`, C64 clock)

One instance per port. Inputs:
- the word (from the app's clock, two flip-flops as in `app_input.v`)
- the port's mode bit
- the CIA's drive of the port's bits 0-4 (§3, brought out of `c64_keyboard.v` / `c64_top.v`)

Output: seven active-high "pulls" in the `joy_a`/`joy_b` format (bits 0-4 the lines, 5/6 POTX/POTY).

| State | Lines 0-4 | POT 5/6 | Leaves when |
|---|---|---|---|
| JOY (mode 0) | Up, Down, Left, Right, B | none | mode 1 |
| COMPAT | Up, Down, Left, Right, B (primary, D1) | A on POTX, Y on POTY (D1); none while the port's POT-off bit is set (D3) | the CIA drives bits 0-4 all low → NATIVE, word latched |
| NATIVE | bits 0-2: handshake 0 (pulled), then the table of §2 by the number of Clock toggles; 3-4 not pulled | none | Keep (bit 4) reads 1 → COMPAT |

- The init is detected on the CIA's own drive, not on the merged line, so the pad's own pulls in COMPAT never start NATIVE.
- Data polarity in NATIVE: 0 = pressed (Q1, Steel Ranger 2 §2.1).
- After toggle 4, further toggles keep the last group: the guide does not define them, and no pad exists to look.
- **Keyboard scans:** KERNAL's scan writes $DC00 = $00 (all columns low), which looks like an init. The real pad sees the same and reacts
  the same way.
  - It pulls only bits 0-2, which the CIA already drives low.
  - The next column ($FE ...) raises Keep and ends the transaction.
- **Merge:** the pulls are ORed into `ext_joy1/2`, which become 7 bits wide (`c64_top.v:923-924`: `{3'b0, ext_joy}`). Wired-AND with the
  physical port as today.
- **Joystick mode** is today's behaviour: Fire = B, which is today's default map (`face_bottom`).

### 4.3 The menu

- Input tab, beside "USB Controller Port": core setting **USB controller mode** (`Joystick`, `Protopad`), kept in the core's .cfg.
- Our library's operation `pad.mode` (trx64u) writes `trx_pad.mode` for the port in force; it is written again when "USB Controller Port"
  changes.
- D3: while a USB mouse is registered (the base's state `usb.mouse`), our library sets the POT-off bit of the mouse's port (port 1, the
  driver's port-1 output, `mouse_board.cc`). The Protopad there keeps its digital lines and native mode; only A and Y on POT go. It clears
  the bit when the mouse leaves.
- The mapping wizard ("Map buttons, port 2") asks for the 12 buttons in both modes (D2). In Joystick mode only the D-pad and B count.
- A custom map stored under SDK ≤ 0.6.2 has 5 entries. It does not fit 12, so the base does not take it (`pad_map_from_text`) and the
  default applies once.
- `base/ops_trx64u.txt` gains the operation and state.

## 5. Plan

1. **P1 RTL:**
   - `protopad.v`
   - the CIA drive brought out of `c64_keyboard.v` / `c64_top.v`
   - `ext_joy` 7 bits wide
   - `trx_pad` in trx_sys.v
   - iverilog bench: the guide's naive and fast routines replayed as CIA writes and reads (all 12 buttons, each alone and all together),
     the init on a keyboard-scan sequence, COMPAT POT through PA6/PA7, JOY mode unchanged. A negative control must fail.
2. **P2 TOML A:** block `trx_pad`, rtl_check green.
3. **P3 menu:** `[pad]` registers / 12 buttons, the row, `pad.mode`, the golden op list; lint `core:trx64u`, emulator test.
   ue2emu has no Protopad, so the emulator test only checks the menu side.
4. **P4 board (Alex):**
   - A test PRG of ours (the guide's naive and fast routines, the 12 bits on screen, compat POT values).
   - Steel Ranger 2 (EasyFlash): START on the USB pad in Protopad mode works as fire, and the game still plays in Joystick mode.
   - Joystick mode unchanged with a joystick game.
5. **P5 docs:** manual (Input tab), this spec, TODO.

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
