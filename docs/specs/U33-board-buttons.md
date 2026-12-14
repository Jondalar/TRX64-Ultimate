# U33 — The board's three buttons UI_BUTTON[2:0] work in c64_basic (MultiCore T195)

**Status:** 🔨 built 2026-12-06 on branch `u33-board-buttons` (from `integration` b63f500e): MultiCore's T195 host change 1:1, as Kawari's K6;
bench `ui_buttons` green here; the first CI run missed timing by 0.023 ns on the app CPU's path into `trx_io`, which now registers
the bus request (§4): bitstream WNS +0.056 ns (run 47710621333); the emulator test's version limit fixed in `ci/lane.sh` (§4); CI run
47719347262 green. On `integration` (PR #24, 2026-12-07), in v0.4.0 (`main` 20e62b36, PR #28, 2026-12-08); the board test needs a button cable on the header (§5).
**Repo:** TRX64-Ultimate: `designs/c64_basic/{ui_buttons.v,top.v,ultimate_sys.vhd,pins.xdc,build.tcl}`, `designs/c64_basic/sim/tb_ui_buttons.v`,
`designs/c64_basic/sim/ui_buttons/run.sh`; `ci/sims.txt`, `ci/sims.deps`; the timing fix (§4):
`designs/c64_basic/trx_io.v`, `top.v`, the `trx_io` instances of the benches `trx_io`, `pot`, `cart_unit`, `pixlayer` and `sampler/sm_io_top.v`;
`ci/lane.sh` (the `.cor` version, §4).

## 1. Origin

MultiCore issue 265 (a tester, 0.3.0 RC3): in trx64uk the menu and reset buttons on the board's header do nothing. Kawari asked
(2026-12-06) whether trx64u has the same gap: it has. `top.v` had no `UI_BUTTON` port, none of the XDC files `build.tcl` reads named
P17 / R18 / N18 (only Gideon's `constraints/c64u.xdc:452-454`, which the build does not read), and `ultimate_sys.vhd` took its ITU
buttons only from the rocker's ESP32 events. A button on the header reached nothing.

Alex, 2026-12-06: T195 comes into trx64u; Kawari ports it first (K6, Kawari main fae756c), TRX64-Ultimate takes it 1:1 after.

## 2. Design (MultiCore T195 D2/D3)

| Button | Pin | ITU button (bit) | Action |
|---|---|---|---|
| left | P17, `UI_BUTTON[0]` | 1 (bit 6), with the middle one and the rocker's Menu | the core menu (D2: never a cartridge freezer) |
| middle | R18, `UI_BUTTON[1]` | 1 (bit 6) | the core menu |
| right | N18, `UI_BUTTON[2]` | 2 (bit 7) | holds the C64 in reset for as long as it is down (`c64_reset_n`, a level, like a real C64 reset button); held at boot = the boot ROM's Lock |
| rocker Freeze (ESP32 0x81) | - | 0 (bit 5), was 2 (bit 7) | nothing reads it |

- `ui_buttons.v` (MultiCore's, byte for byte below two added header lines): per pin a 2-FF synchroniser into `cpu_clk`, active low
  turned into active high, and a 20 ms debounce on press and on release (the level must stay for 20 ticks of the 1 ms tick).
- The tick is `ultimate_sys`'s `tick_1kHz` (Gideon's `fractional_div` `one_16000`, one `clock` wide, `clock` = `cpu_clk`), given out as
  `tick_1kHz_o`. This port is the one change against MultiCore's text (theirs comes from its drive in layer 2), the same as Kawari's.
- `pins.xdc`: P17 / R18 / N18, LVCMOS33, PULLUP (Gideon's `c64u.xdc:206`, `:452-454`, `:515-517`).
- Cost: three 5-bit counters and six synchroniser FFs (MultiCore's estimate ~40 LUT, ~35 FF); §4 has the build's numbers.

**Readers of the ITU button register (ITU+0x0A), checked in the code:**
- Our boot ROM, `software/bootrom/bootrom.c:334`: bit 7 at boot = Lock (the app is not started). Before U33 that bit was the rocker's
  Freeze for 200 ms after its event; now it is the right board button, as on Gideon's board.
- The core app of SDK 0.6.2 (`menusim/coreapp/src/hw.cc:590-594`, `hw_menu_button_pressed`): the rising edge of bit 6 only. Its test hook
  `rocker_fire` (`:475`) waits for bit 6 only.
- Gideon's ITU (`vendor/gideon/fpga/io/itu/vhdl_source/itu.vhd:192-193`) only returns the bits; no interrupt on them.
- Nothing reads bit 5. No software change.

## 3. What is not taken

MultiCore's `host/layers.txt`, `contract/host_pin.txt`, the large-core copies and `check_large_copies.py`: they belong to its DFX host.
Kawari's seven mutants: Alex, 2026-12-06 (relayed by Kawari): mutation testing only for persistence (flash, EEPROM, settings, saves).

## 4. Checks

- **Bench `ui_buttons`** (tier 1, `designs/c64_basic/sim/ui_buttons/run.sh`, MultiCore's with this design's paths):
  - `tb_ui_buttons.v` (MultiCore's): a 15 ms bounce and 3 ms chatter are not seen, a press is not seen at 17 ms and seen at 25 ms, a
    10 ms release glitch keeps the button down, a release follows after 20 ms, the three buttons are independent. Result: PASS.
  - The wiring, read from the files' text: `top.v` (port, instance, `.ui_btn`, `.tick_1kHz_o`), `ultimate_sys.vhd` (the three
    `buttons` lines, the reset line, the tick), `pins.xdc` (pins, IOSTANDARD, PULLUP). It proves the lines, not the routing.
  - `ci/sims.sh --check-deps ui_buttons` passes (the `ci/sims.deps` line is complete).
- **Lint** (`ci/lint.sh`, this Mac): every check ok except the two code-hash checks, which need tree-sitter (not on this Mac; CI has it).
- **Bitstream, run 47688229193** (4db2511, key `c64u-6a7fae6c1c3dad1b`): red. Pass 1 `ExtraTimingOpt` failed placement (as since U23),
  `AltSpreadLogic_high` -0.023 ns (kept), `ExtraNetDelay_high` -0.273 ns; 28,566 Slice LUTs (87.63 %; U30: 28,548). Worst path: the app
  CPU's `ult/i_cpu/i_dmem/addr_i_reg[8]` -> `tio/cart_desc_reg[336..338]/R` (cpu_mmcm, 10 ns, 10 LUT levels, 79 % route): untouched by
  U33; its placement moved (U30's passes: -0.272 / -0.054 / +0.099).
- **First try, run 47700671995 (6b3d7d0), red, taken out again:** `build.tcl` ran four more post-route `phys_opt_design` directives
  (`AggressiveFanoutOpt`, `AlternateReplication`, `Explore`, `AggressiveExplore`) on the kept pass. Each left WNS at -0.023 ns, the
  same path and 10 levels: not a placement problem that post-route optimisation reaches. Removed (`build.tcl`, `ci/bitstream.sh` as on
  `integration`).
- **Design fix (Alex, 2026-12-06: the path, not the density; other cores route at 90 %):** `trx_io` takes the bus request
  (`bus_we`, `bus_re`, `bus_addr`, `bus_wdata`, the ports' new names) into registers and decodes the registered copy one clock later,
  so the app CPU's address -> ultimate_sys's region decode -> `trx_io`'s page/offset decode -> `cart_desc` is cut in two. The module's
  body reads the registered copy under the old names, so no access can miss the stage. `ack` comes two clocks after the address
  instead of one (ultimate_sys waits for `cw_ack`; Gideon's `bus_converter` sends one byte request at a time, holds its address
  until the ack and takes the read data with it; the pages in the C64's clock always took ~10). Cost: 28 FFs, 10 ns per access.
- **Page 6 stays on the bus as it comes** (`p6_we`/`p6_re` from `bus_*`, `pix_layer` and `c64_text` on `cw_addr`/`cw_wdata` as
  before): their `rdata` follows the address every clock, so it is still valid at the later ack. Run 47702536616 (#79, d4319f4) had
  given page 6 the registered request (`p6_addr`/`p6_wdata` outputs): its lint failed, because the SDK's `rtl_check` does not follow
  a request that a first-level module hands on from its registers (10 findings, every `trx_pixel` property "has no write in the RTL").
- **Benches after the fix:** `trx_io` (the ID now reads in 2 clocks, its check says so), `pot`, `cart_unit` (its `sys_rd` reads the data
  one clock later), `pixlayer` (its `rd8` likewise), `sampler` (`tb_sm_io`): PASS. yosys on `top.v` + `trx_io.v`: no implicit nets.
  `rtl_check` (SDK 0.6.2) on `designs/c64_basic`: 41 blocks, 139 properties agree.
- **Bitstream after the fix:** run 47702536616 (#79, d4319f4, key `c64u-a01d9cafae724f80`): pass 1 `ExtraTimingOpt` placed, WNS
  +0.034 ns, 28,559 Slice LUTs (87.60 %); red only in the lint (above). Run 47710621333 (#80, 68ae824, key `c64u-4ec93e108cba9bd4`, release
  `fw-bit-c64u-4ec93e108cba9bd4`): lint green; pass 1 failed placement again, `AltSpreadLogic_high` **WNS +0.056 ns** (kept), 28,529 Slice
  LUTs (87.51 %); ddr2_test +2.995 ns.
- **Emulator test, run 47710621333:** red at start, `--handover version: 26 bytes, the field holds 23`. The `.cor`'s version is
  `<branch>-<sha8>` (`ci/lane.sh` `cor_version`), here `u33-board-buttons-68ae824f`; the core app keeps it in `char core_version[24]`
  (SDK 0.6.2 `menusim/coreapp/src/ctx.h:48`). Not U33's code: any branch name over 14 characters hit it. `cor_version` now cuts the
  branch to 14 characters (`u33-board-butt-68ae824f`, 23); a tag's `x.y.z` and `integration`/`main` are unchanged. The pre-release tag
  keeps the whole branch name (`ci/prerelease.sh`, no limit there); `tools/release_trx64u.sh` compares the `.cor`'s version with
  `manifest.json`'s, which both come from `cor_version`.
- **CI after the version fix:** run 47719347262 (#81, 8ea4db0) green. The bitstream came from the release of key
  `c64u-4ec93e108cba9bd4` (run #80's, WNS +0.056 ns, 28,529 LUTs; no new Vivado run); emulator test: ue2emu started with version
  `u33-board-butt-8ea4db0a`, 203 ops, 0 missing from the app, 0 not in the golden.

## 5. Open

- The board: a button on each header pin (left and middle open the menu, right holds the C64 in reset, released it runs; the rocker
  still works; right held at power-up = Lock). Needs a cable with buttons on the header (Alex has none, MultiCore T195 S4); a tester
  with one.
- The fix reaches the MultiCore package only with a new trx64u pin.

## 6. History

- **2026-12-06:** Kawari's question (MultiCore issue 265), the gap confirmed here; Alex: Kawari first, then 1:1. Built on
  `u33-board-buttons` from Kawari's K6 and MultiCore's files, bench green.
- **2026-12-06:** run 47688229193 red, WNS -0.023 ns on an untouched path; post-route `phys_opt` retries in `build.tcl` (run
  47700671995: no gain, removed again). Alex: fix the path; `trx_io` registers the bus request (run 47702536616: lint red,
  `rtl_check` does not follow page 6's registered request; page 6 back on the bus).
- **2026-12-07:** run 47710621333: lint and bitstream green (WNS +0.056 ns), the emulator test red on the `.cor` version's length
  (branch name); `ci/lane.sh` cuts the branch to 14 characters. Run 47719347262 green. Merged into `integration` (PR #24, Alex).
- **2026-12-08:** on `main` (PR #28, 20e62b36) and released as v0.4.0 (pre-release `fw-v0.4.0-20e62b36`, tag run 47992000066 green);
  MultiCore pins it. Board test still open.
