# U29 — the joystick ports' POT lines: paddles, a 1351, and the USB mouse as a 1351

**Status:** 🔨 built 2026-12-02 on branch `u29-pot` (from `integration` 44de322): RTL, registers, pins, the descriptor, a bench with six
negative controls; with D8 CI run 46885759598 green (461db43, bitstream WNS +0.024 ns, §4). Merged into `integration` 2026-12-02 (Alex). D8 is
wrong and reversed by D9 (2026-12-05, CI run 47503219197 green, WNS +0.033 ns, §4; merged into `integration`, PR #19, Alex). D10: the USB
mouse's Mouse Sensitivity defaults to 1 (2026-12-05, CI run 47517815272 green, PR #20). On `main` c82cc631 (PR #22); MultiCore's pin
`fw-main-c82cc631` (2026-12-06). Board tests open (§5).
**Repo:** TRX64-Ultimate: `cores/trx_sid/rtl/pot_port.v`, `trx_sid.v`, `c64_trx_sid.v`; `cores/icepi/c64_top.v`, `c64_redip_sid.v`;
`designs/c64_basic/top.v`, `c64_core.v`, `trx_io.v`, `pins.xdc`, `build.tcl`, `sim/pot/`; `software/trx64u/gateware/c64_basic.toml`,
`software/trx64u/base/desc.toml`, `menu.toml` (D10).
**Number:** U29 (registry: the TODO table in `TODO.md`). **Takes over:** the paddle and mouse part of T47 (`T47-paddles-mouse.md`).
**Shares with:** TRX64U-MultiCore T269 (the POT path of its C= cores), T277 (the diag core's POT measurement, issue #146 there).

## 1. Origin

Until U29 c64_basic had no PADDLE pins. The SID wrapper counted POT itself (`trx_sid.v`, 512-cycle periods: 256 discharging, then a count
until the line is charged, latched at 511), and its two inputs came only from the USB pad's buttons (`c64_keyboard.v` `pot_x` / `pot_y`):
a paddle or a 1351 in a port read 0xFF, and trx64u's `[mouse]` record named no register (`reg_dx = reg_dy = reg_btn = 0`, "the board's own pot
lines"), which c64_basic did not have. TRX64U-MultiCore built the path for its C= cores (T269) and measured it with a real 1351 (T277).

## 2. Decisions

- **D1 (Alex, 2026-12-02): build it.**
- **D2 (Alex, 2026-12-02): both.** The real port pins (1351 and paddles, ports 1 and 2) and the USB mouse as a 1351 on port 1.
- **D3 (Alex with the MultiCore session, 2026-12-02): MultiCore's `pot_port.v` unchanged** (D8 changed it, D9 changed it back: the logic is MultiCore's 61364b83d again, the header names D9), both modules (`pot_port`, `pot_pins`). This repository
  owns the file from now on; MultiCore and the Kawari session take copies back (MultiCore `docs/specs/T277-diag-pot-measure.md`, 2026-12-02).
  No second POT module.
- **D4 (this build): which copy, and where.** The file is MultiCore's at 61364b83d (branch `t277-pot-c128`), byte for byte (git blob
  b9ac745c). It differs from `integration`'s (blob 5816d0e5) only in its header comment: `integration`'s still says the only setting that pulled
  the lines low was DIS low + ADJ high (T175), which T277's measurement and the 0x31 we write (D7) contradict. Path
  `cores/trx_sid/rtl/pot_port.v`: the core's synthesis (`build.tcl` `glob $trxsid/rtl/*.v`, its cache key `trx_tree $trxsid/rtl`) and every
  Verilator bench of the whole core (`ls $C/../trx_sid/rtl/*.v`) read that directory, so none of them needed a change; `build.tcl` reads the file
  once more at the top for `pot_pins`.
- **D8 (MultiCore's reading of #146, 2026-12-02), reversed by D9: port 1's two comparators are crossed on the board: `PADDLE_CMP[3:0]` = Y1 X1 X2 Y2.**
  Elrondo46's BASIC 7.0 POT(1..4) on MultiCore's c128 (adee3d63, POT_PINS 0x31), min..max while moving one axis: port 1 up/down POT(1)
  88..191 (wide), POT(2) 173..189 (narrow), so vertical lands on POT X; port 2 left/right POT(3) 76..177 (wide), POT(4) 161..183, so port 2 is
  right (and our 11-24 JTAG reading: `PADDLE_CMP[2]` = port 2 pin 9). The other two photos are ambiguous (both lines hit 255), so the
  confidence is medium; it fits GEOS 128's "horizontal motion moves the pointer vertically". `pot_port` takes port 1's POT X from `cmp[1]`
  and POT Y from `cmp[0]` (the VC-20 branch the same); the generator and port 2 are unchanged. The file is no longer byte-identical to
  MultiCore's: they take ours (D3). The bench's port model crosses the two lines the same way; mutant `cross` (port 1 read as X1 Y1, the
  code before D8) is caught. GEOS 128 also showed nothing for vertical motion, which the swap alone does not explain: the board decides (§5).
- **D9 (MultiCore T269 and its tester, 2026-12-05; Alex: coordinate with Kawari and MultiCore): D8 was a misreading, the comparators are
  `PADDLE_CMP[3:0]` = X1 Y1 X2 Y2, not crossed.** D8's readings were taken while MultiCore's c128 SID wrapper still answered a read of $D41A
  with the POT X register (MultiCore T269 §5, d450ba000). The uncrossed order is shown by:
  - the diag core's 1351 in port 1 (2026-12-01);
  - GEOS 128 (2026-12-02);
  - the tester's real 1351 in port 1 and port 2, in the c128 and the c64scpu with this order (2026-12-05, MultiCore 56dd4023b, #146: "All test
    passed correctly").

  Our `pins.xdc` puts `PADDLE_CMP[3:0]` on the same balls (E14 L6 N5 L4) as MultiCore's `host/pins.xdc`. `pot_port` takes port 1's POT X from
  `cmp[0]` and POT Y from `cmp[1]` again (the VC-20 branch the same), the comparator lines of MultiCore's `cores/c64u/pot_port.v` and `cores/c128/pot_port.v`.
  The bench's port model is uncrossed again. Mutant `cross` now reads port 1 crossed (D8's order) and must be caught. The Kawari session takes
  this commit 1:1.
- **D10 (Alex, 2026-12-05, through MultiCore; Alex asked here before the build): the USB mouse's "Mouse Sensitivity" defaults to 1, not 8.**
  MultiCore #146's tester drove the USB mouse as a 1351 in the c128 and the c64scpu: "The sensitivity of USB mouse is too high, 1 is the ideal
  (USB MODE ONLY)", and named 1 as the default. Alex: firmware and Kawari do it the same way as MultiCore (its T269 D13, branch
  `t269-mouse-sens`). This one default leaves Gideon's (8).
  - **How:** trx64u's `menu.toml` declares the row itself, as the Amiga cores and MultiCore's c128 and c64scpu do: key "Mouse Sensitivity",
    1 ... 16, default 1, operation `mouse.sens`.
  - **What the base does with it:** SDK 0.6.2's `desc_check` allows exactly this key with this operation (`desc_check.cc:341`), and the base
    then adds no row of that key. `mouse.sens` sets the mouse library's sensitivity (`engines.cc`, `MouseApi::set_sensitivity`); trx64u links
    that library (`app/toml_b.toml`, `mouse`).
  - **Stored values:** the key and the 16 values are the base row's (`base_rows.inc`: 16 values from 1, default position 7), so a value
    someone stored is kept; only a .cfg without the key starts at 1.
  - **Menu:** the row stands where the base's stood (F5 Input: USB controller, Mouse sensitivity, Mouse acceleration, Map buttons).
  - **Build:** app only, no Vivado run. The Kawari session takes the commit 1:1.
- **D5 (this build, from the code): the SID's POT counter steps one clock after `phi2_n`.** `pot_port`'s generator steps on `cyc` (the SID's
  `phi2_n` strobe) and charges when `g > value`. `trx_sid.v` sampled `pot_x` on that same edge, so at count P it saw `g = P` and loaded
  `value + 1`. MultiCore's SID (`sid_pot.sv`) samples two clocks after the strobe, sees `P + 1` and loads `value` (the comment of `pot_port`).
  `trx_sid.v`'s POT block now runs on `pot_stb` (`phi2_n` one clock later): the generator gives `POT_X1` / `POT_Y1` exactly; a comparator or a
  button is sampled one dot4x clock later than before, within the same C64 cycle. The bench's mutant `strobe` (the block on `phi2_n`) reads
  every generator value one too high. The change stays inside the POT block and the new port, so the commit applies to the Kawari tree,
  whose `trx_sid.v` lacks the U13 look ports.
- **D6 (this build): the registers sit in `trx_io` page 0 at 0x050-0x053** (the app's clock, beside RS8). The descriptor's register numbers count
  from the identity block (0x101A0000, `descrec.py` `toml_a_names`) and the base writes only below `REG_LIMIT` 0x1000 (`desc_check.cc`), so page 0
  of `trx_io` is where the base can reach them; `ultimate_sys.vhd`'s page 3 (0x10180000) lies below the window. Names and fields are those of
  MultiCore's C128 (block `pot`). Reset values as MultiCore's `c64u_io.v`: POT_PINS 0, POT_MODE 0, POT_X1 / POT_Y1 0xFF.
- **D7 (this build): POT_PINS = 0x31 at every start by the descriptor, not by a reset value.** The pinned base (SDK 0.6.2, MultiCore
  64bc8486) writes a `[[reset_write]]` for trx64u: `regset_apply` writes them after the settings (`regset.cc`), at a start, a reset, a restart and
  a loaded config (`boot.cc` `boot_apply_settings`). So the register resets to 0 (both pins released, as MultiCore's), and another value is a
  re-pack of `trx64u.cor`, no Vivado run. 0x31: DIS driven low in the discharge, driven high in the count, ADJ released, the setting with which
  the diag core read a real 1351 in both ports (T277, board 2026-12-01) and which MultiCore's C128 uses (61364b83d).

## 3. Design

| Piece | Where | What |
|---|---|---|
| Pins | `top.v`, `pins.xdc` | `PADDLE_CMP[3:0]` E14 L6 N5 L4 (LVCMOS18; X1 Y1 X2 Y2 (D9), 1 = the line is above the threshold), `PADDLE_DIS` N22, `PADDLE_ADJ` AA20 (LVCMOS33, OBUFT); the balls of Gideon's XDC (`constraints/c64u.xdc`) and MultiCore's `host/pins.xdc`, unused in c64_basic before. False paths: the comparators are asynchronous, the two outputs follow a phase of 256 C64 cycles |
| Comparators | `top.v` | two flip-flops in `sys_clk` (`pcmp_s1`, `pcmp_s2`), into `c64_core` `pot_cmp` |
| Discharge phase | `trx_sid.v` | `pot_dis = !pc[8]` (the 256 discharging cycles), out through `c64_trx_sid` (and `c64_redip_sid`'s `sid_pot` `discharge` in the `SID_REDIP` build) |
| SID inputs | `c64_top.v` | `pot_port #(.VC20(0))`: `cyc = vic_phi2_n && !vic_stall` (the SID's strobe), `dis_i` the discharge phase, `sel1 / sel2` CIA 1 PA6 / PA7 or the line is an input, `cmp` the synchronised comparators, `btn` the USB pad's `{joy_pot_y, joy_pot_x}` (already selected by port), `mode / x1 / y1` the registers; `charged` -> `sid_pot_x / sid_pot_y` |
| Pins' drive | `top.v` | `pot_pins` in `cpu_clk`: the phase through two flip-flops, then POT_PINS' bits 3:0 (discharge) or 7:4 (count) as {ADJ level, ADJ driven, DIS level, DIS driven} |
| Registers | `trx_io.v` page 0 | 050 POT_PINS, 051 POT_MODE (b0), 052 POT_X1, 053 POT_Y1, read back; TOML A block `pot` |
| Menu | `menu.toml` | `[[core_setting]]` "Mouse Sensitivity", group `input`, `range = [1, 16]`, `default = 1`, `apply = "mouse.sens"` (D10) |
| App | `desc.toml` | `toml_a` names the TOML A; `[[reset_write]] reg = "pot.pot_pins" value = 0x31`; `[mouse] kind = "pot1351"` with `reg_dx = "pot.pot_x1"`, `reg_dy = "pot.pot_y1"`, `reg_btn = "pot.pot_mode"`, `interval_ms = 1` (the base's `mousesink.cc` `pot_pace`: the values, then POT_MODE b0 while a USB mouse is plugged) |

The generator takes POT_X1 / POT_Y1 only during the discharge phase (`pot_port`), so a value never changes while the SID counts. The machine's
pause stops the C64 clock and with it `pot_port`; `pot_pins` keeps the phase it last saw. The SID's POT state is not part of the state bus
(neither before nor now).

## 4. Checks

- **Bench** `designs/c64_basic/sim/pot/run.sh` (iverilog; `ci/sims.txt` tier 1 `pot`, `ci/sims.deps`): `trx_io` (the app's writes), `pot_pins` and
  the two pins, a modelled 1351 per port (its lines held low while DIS is driven low, each line up N + 1/2 C64 cycles after DIS lets go), top.v's
  synchroniser, c64_top's glue, `pot_port`, `trx_sid` (engine stubbed, `engine_stub.v`); `$D419` / `$D41A` read on `trx_sid`'s bus port.
  2026-12-02 on the Mac: **56 checks PASS** (registers and reset values; the pins per phase for 0x31, 0x0D, 0, DIS within 4 app clocks of the
  phase; the 1351 values of the port PA6 / PA7 selects, neither, both, 0 / 254 / 255, an empty port, the pad's button; the generator exactly for
  0x00 0x01 0x80 0xFE 0xFF 0x7F 0x37 0xC8, port 2 unaffected, POT_MODE 0 gives the comparators back). **Negative controls, all caught:**
  `strobe` (the counter on `phi2_n`, D5) 4 checks, `phase` (the count exported as discharge) 11, `ports` (port 2's comparator for port 1's X) 7,
  `cross` (port 1 read crossed, D8's order) 5, `pins` (the phases' bits swapped) 11, `regs` (POT_X1 and POT_Y1 swapped in `trx_io`) 6. About
  60 s for the seven runs. The counts are the same before D8, with D8 (where `cross` was the uncrossed order) and with D9 (2026-12-05).
- **Not covered by the bench:** the glue lines of `c64_top.v` and `top.v` are copies in the bench (c64_top needs the whole C64); the `SID_REDIP`
  build (not the default, not built by CI) has the discharge export but no bench; the comparators' real levels are the board's (§5).
- **TOML A:** `rtl_check.py check` of SDK 0.6.2: 41 blocks, 191 properties agree with the RTL; the block `pot` is checked as decoded (its four
  properties are among the 191). A copy with a fifth property at 0x054, which nothing decodes, is not refused: the block drops to the core-window
  rule (`check_block`, the bytes go to `trx_io`) and the count falls to 187. So rtl_check proves the four decodes, not the absence of others.
- **Descriptor:** record 6 compiled with the TOML B's sizes and the ops check: `reset_write` reg 0x50 value 0x31, `mouse` reg_dx 0x52, reg_dy 0x53,
  reg_btn 0x51.
- **Lint:** `ci/lint.sh tree` and `bits:c64_basic` green on the Mac; yosys reports no implicit net in `c64_top.v`, `top.v`, `c64_core.v`, `trx_io.v`.
  `verilator --lint-only` of the whole `c64_core` (the file list of the Verilator benches, the two GHDL-made modules as port stubs) elaborates
  120 modules without an error in all three SID builds (`SID_MULTI`, `SID_REDIP`, the T25.1 engine), no warning on the POT path: the
  Verilator benches, which run on `integration`, get `pot_port.v` from their `trx_sid/rtl` glob and leave the new inputs at 0 (POT reads 0xFF as
  before).
- **Bitstream:** GitHub run 46868693125 (cda5365, Vivado on Hetzner, key `c64u-8f449b9aa6ac484d`, release `fw-bit-c64u-8f449b9aa6ac484d`): every
  job green (lint tree, bits:c64_basic, core:trx64u; build, publish, report; trx64u steps 3, 6, 11, 13; emulator tests). c64_basic **WNS
  +0.046 ns**, 28,599 Slice LUTs (87.73 %). The last green build before (U27 run 46702376841): +0.050 ns, 28,605 LUTs. Both took the
  alternative pass (`AltSpreadLogic_high`); the first pass gave -0.120 ns here, there its placement failed: the same pattern, the POT logic
  costs no measurable LUTs.
  With D8, run 46885759598 (461db43, key `c64u-a74648c25c25afc0`, release `fw-bit-c64u-a74648c25c25afc0`): every job green, c64_basic **WNS
  +0.024 ns**, 28,517 Slice LUTs (87.48 %), in the third pass (`ExtraNetDelay_high`; pass 1 -1.202 ns, `AltSpreadLogic_high` -0.297 ns). D8
  swaps two mux inputs: the spread is placement, and the margin is thin.
  With D9, run 47503219197 (5a95974, key `c64u-99e88288ab52aed9`, release `fw-bit-c64u-99e88288ab52aed9`): every job green, c64_basic
  **WNS +0.033 ns**, 28,564 Slice LUTs (87.62 %), in the third pass (`ExtraNetDelay_high`; pass 1 -1.055 ns, `AltSpreadLogic_high`
  -0.056 ns). The same pattern as D8 and U30.
- **D10, the menu:** the SDK's menu simulator (SDK 0.6.2, `bin/menusim`, headless, F5 tab 6) with `menu.toml` and `desc.toml`: Input shows
  USB controller as joystick (Port 2), Mouse sensitivity **1**, Mouse acceleration (Off), Map buttons, port 2: one sensitivity row, in the
  base row's place. Without the change: the same rows, Mouse sensitivity 8 (negative control). `descrec` compiles the record (62,227 bytes,
  147 more) and `setlists.py` passes. CI run 47517815272 (2bbb954): every job green, among them the trx64u app build and the emulator tests
  (ue2emu, the app's operations and states against `ops_trx64u.txt`); the bitstream is D9's (key `c64u-99e88288ab52aed9`, no Vivado run).

## 5. Open

- **Board, real 1351 and paddles in both ports:** MultiCore's tester (Elrondo46, the reporter of MultiCore #146) through a MultiCore release that
  carries `trx64u.cor` with U29. Alex has neither a 1351 nor paddles.
- **Board, the USB mouse as a 1351 on port 1:** Alex (with D10's default 1).
- **Port 1 on trx64u (D9):** the order is MultiCore's tester-proven one on the same balls. A real 1351 in port 1 on trx64u confirms it.
  MultiCore has it in c128 and c64scpu already; Kawari takes D9's commit.
- **Pin:** `fw-main-cda34b53` carries D8. MultiCore never moved its pin to it (it stayed on `fw-main-fde82e26`). `fw-main-c82cc631` carries D9,
  D10 and U30; MultiCore took it on 2026-12-06 (their PR #263, T261 §5).
- **U26 (branch `u26-protopad`, not merged):** `c64_protopad.v`'s `pots` join `pot_port`'s `btn` when U26 lands.
- Not in U29 (T47 keeps them, won't do for now): WASD-to-joystick, the port swap, `C64_PADDLE_SWAP`, the NMI sense.

## 6. History

- **2026-12-02:** built on `u29-pot` (D1-D7), bench and negative controls green, TOML A and descriptor checked; run 46868693125 green, WNS
  +0.046 ns. Waits for Alex's merge and the board tests (§5).
- **2026-12-02:** D8, port 1's comparators crossed (MultiCore's #146 photos); bench 56 checks PASS, six negative controls caught (new: `cross`).
- **2026-12-02:** run 46885759598 (461db43, D8) green, WNS +0.024 ns in the third pass; merged into `integration` (Alex).
- **2026-12-05:** D9 reverses D8 (MultiCore T269's wrapper-bug finding and its tester's 1351 pass in both ports). Reported by the Kawari session
  and MultiCore. Built on `u29-d9`; bench 56 checks PASS, six negative controls caught.
- **2026-12-05:** run 47503219197 (5a95974, D9) green, WNS +0.033 ns in the third pass; merged into `integration` (PR #19, Alex).
- **2026-12-05:** D10, Mouse Sensitivity default 1 (MultiCore #146's tester, Alex), built on `mouse-sens`; menu simulator checked; run 47517815272 green.
- **2026-12-06:** D9 and D10 on `main` c82cc631 (PR #22, Alex); MultiCore's pin `fw-main-c82cc631` (their PR #263).
