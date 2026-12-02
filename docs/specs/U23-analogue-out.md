# U23 — Analogue picture on the A/V port of c64_basic (RGB, Y/C, composite)

**Status:** built 2026-11-26 on branch `u18-avout` (from `u18-base4`); Gitea run 488 green; board: SCART RGB picture good (Alex, Sony,
2026-11-26). The app's menu on the TV (the pixel layer) added the same day, built without a bench run (Alex: "das board ist der test");
interlaced while halted 2026-11-27 (board: good); SDK `sdk-0.6.0-bc16620f` pinned 2026-11-27 (576p canvas 720 x 540, the menu opaque),
then `sdk-0.6.0-bbf383ec` the same day (MultiCore T154 D6: the cartridge's write-back holds the flash only for the copy).

**Goal (Alex, 2026-11-23 and 2026-11-26):** the C64U's 9-pin DIN gives a picture for CRTs and SCART TVs, as Gideon's firmware does:
RGB for SCART, or luma, chroma and composite. It follows the core (the VIC's own raster), and it is built to the known pinouts and
the video standards, not measured and iterated (Alex: "Einfach mal machen. Und dann schauen wie es klappt.").

## What it does

- **Pins:** `AVID_R/G/B[9:2]` (MSB first) into the board's video DAC, `AVID_CLK` (the inverted `sys_clk`), `AVID_SYNCn`, `AVID_FB`;
  pin numbers and IO standard as MultiCore's host and C128 (`designs/c64_basic/pins.xdc`). The names are the channels (MultiCore T259 §5,
  board 2026-11-26): DIN 1 = G / luma, DIN 4 = R / composite, DIN 6 = B / chroma, DIN 7 = csync, DIN 8 = the SCART RGB switch.
- **Mode:** C64_VIDEOFORMAT bit 2 (`rgb_output`), written by `fx_video` from the setting `Analog Video Mode` (Gideon's key and values,
  `CVBS + SVideo` / `RGB`; F5 Video, section Output). Default RGB, as the host's analogue out (MultiCore T265 D9).
  - RGB: the C64 palette (the HDMI one, written with it), x 11/16 (white 175: the level of MultiCore's Sony-RGB preset, Alex 2026-11-26),
    black outside the picture; SYNCn = composite sync; FB = 1.
  - CVBS + SVideo: luma with sync on G, chroma on B (centred on 128), composite (luma + chroma) on R; FB = 0. Y, U, V by BT.601 from the
    palette's RGB; luma sync tip 0, blank 75 (0.3 V), black 75 (PAL) or 88 (NTSC, 7.5 IRE), white 250 (1.0 V). Chroma U sin + V cos of an
    NCO at 4.43361875 MHz (PAL encoding) or 3.579545 MHz (NTSC encoding) for each System Mode's clock; PAL's V switch per line; burst
    0.3 V p-p at 135/225 degrees (PAL) or 180 degrees (NTSC), 10 / 9 cycles from dot hsync end + 4, not on the vertical sync lines.
- **Sync:** vicii-kawari's composite sync on the VIC raster (`comp_sync.v`, `equalization.v`, `serration.v`): hsync dots 10-48 (6569) /
  10-49 (6567R8); from the line after the last visible one three lines of equalising pulses, three of broad pulses, three of
  equalising pulses (6569: lines 301-309). On the 6567R8 raster six lines of broad pulses (MultiCore T259 D27, their #204: a Commodore
  1702 rolls the 60 Hz picture with three, Rick's board 2026-12-01): lines 14-25, the broad pulses from line 17 as before, the picture
  from line 27 (lines 24-26, top border, dark). All four System Modes: PAL and NTSC-50 on the 6569 raster (63 x 312), NTSC and PAL-60 on the 6567R8 raster
  (65 x 263); the colour encoding follows the System Mode (NTSC, NTSC-50: NTSC).
- **Halt:** the raster runs on by itself while the VIC stands (machine halted, the freeze menu, a DMA cycle), so the TV keeps its sync;
  the VIC's picture is black while the machine is halted, as on HDMI.
- **Interlace while halted (Alex 2026-11-27, T259 D11 option b: all 576 / 480 menu lines):** from the first frame start the raster
  reaches on its own while the machine is halted, frames alternate between field X (sync block as above; the 6569 frame has the blank
  line 300 twice, 313 lines) and field Y (sync block half a line later, from the middle of line 301, 312 lines; on the 6567R8 half a
  line earlier, from the middle of line 13, and line 26 skipped, 262 lines; X 263). Every field is 312.5 / 262.5 lines from vertical
  sync to vertical sync; Y's lines lie half a field line above X's. The PAL V switch keeps alternating. The first VIC dot that moves,
  or the end of the halt, makes it progressive again (the TV locks anew when the menu opens and closes).
- **Menu (Alex 2026-11-26: everything the monitor shows, on the TV too, with the analogue settings; no still):** the app's menu is the
  pixel layer (`pix_layer.v`, RGB565 in DDR2, the base's LVGL canvas 960 x 540). `pix_layer` reads its lines a second time for the TV
  (own buffers for a pair of lines, the same DDR2 client, the pair as two jobs of one line each, HDMI's line first when both wait) on av_out's raster, halved (Alex 2026-11-26:
  the 576p / 480p canvas at half; T265 D10 "A": two lines averaged): H / 2 lines (at most 288 / 240), each the average of two source
  lines, centred on line 157 (6569 raster) / 132 (6567R8) after the vertical sync; in an interlaced field (halted) layer line k is
  source line m + 1 alone in field X, m in field Y (m = floor(k H / L); 576 lines: 2k + 1 / 2k), no average; 2 clocks a source pixel (at most 1440; 960 wide: 1.5),
  centred on clock 1168 / 1200. HDMI at 576p (720 x 540 canvas, MultiCore T259 D17) and 1080p (960 x 540) give 270 lines (lines 22 to 291; 540 interlaced while
  halted) of 1440 clocks on PAL, 480p (640 x 480) 240 lines of 1280 on NTSC;
  PX_CTRL, PX_SIZE, PX_STRIDE, PX_GALPHA, PX_KEY, PX_FRONT / PX_BACK as on HDMI (a flip at the TV frame start), scale and position HDMI's.
  `av_out` lays it over the picture as HDMI does (key transparent, bg + a (fg - bg) / 256), then encodes RGB or Y/C.
  overlay.v and c64_text.v stay HDMI only: trx64u's app does not use them.
- Not used: Gideon's `C64_PHASE_INCR` (0x10180005) and the burst bit of C64_VIDEOFORMAT stay latched and ignored; the subcarrier comes
  from the NCO.

## Files

`designs/c64_basic/av_out.v` (new), `pix_layer.v` (the TV copy), `top.v` (ports, instance, `fwd_avid`), `pins.xdc`, `build.tcl`; `software/trx64u/base/menu.toml`
(the row); bench `designs/c64_basic/sim/tb_av_out.v`, `sim/avout/run.sh` (`ci/sims.txt` tier 1 `avout`, `ci/sims.deps`).

## Checks

- Bench `avout` (iverilog, 2026-11-26): in each System Mode one frame RGB, one Y/C, a halt of three lines: line period, hsync width,
  12 equalising and 6 broad pulses per frame; RGB white 175, black 0, FB 1; luma white 250, black 75 / 88, sync tip 0, FB 0; chroma 128 on
  white, red's swing, burst swing about 72 codes (0.3 V p-p); composite = luma + chroma - 128; three hsyncs through the halt. PASS.
- Gitea run 488 (2026-11-26, `4a833868`): every stage green; c64_basic WNS +0.031 ns in impl pass 1; 27,919 LUT (85.6 %, +311 against
  `u18-base4`), 62 block RAM tiles (+1), 31 DSP (+7). `trx64u_4a833868.cor` of version `u18-avout-4a833868` passes MultiCore's
  `cor_pack.py check`.
- Board 2026-11-26: SCART RGB on Alex's Sony: C64 picture and colours good; the menu missing (HDMI only then): added since.
- Benches `avout` and `pixlayer` extended for the layer (TV pixels against the buffer, the halt), not run before the build (Alex).
- Bench `avout` 2026-12-01 (six broad lines at 60 Hz): every System Mode: 12 equalising pulses, 6 broad (50 Hz) / 12 (60 Hz), the
  hsync on every other line (303 / 251), the first broad pulse on line 304 / 17, at 60 Hz lines 20-26 dark and line 27 picture;
  interlace over a halt of five frames: every field 312.5 / 262.5 lines from broad block to broad block, 12 equalising and 6 / 12 broad
  pulses each. PASS. `av_out.v` before it fails (60 Hz: 6 broad, lines 24-26 picture); field Y skipping line 23 inside the longer
  block fails (32 equalising pulses in three fields, want 36).
- Vivado 2026-12-01 (U27's Hetzner runs 46679526421, 46684299220): with the six broad lines c64_basic no longer places:
  `place_design -directive ExtraTimingOpt` ends in `[Place 30-99] failed to commit all instances` (post-placement WNS -0.358;
  synthesis +98 LUT, `av_out` +2). Deterministic: the same checksums with 4 and 8 threads, and the tree before it (`e50aee6`) built
  there exactly as on the builder (WNS +0.005, 28,504 LUT, the same bitstream). The failure ended the build because the
  alternative passes of `designs/c64_basic/build.tcl` ran only after a negative slack; a failed placement now counts as a failed
  pass (`impl_pass` returns -1000), so `AltSpreadLogic_high` and `ExtraNetDelay_high` run; no pass placed = the build fails.
  The pass logic checked in tclsh with stubbed Vivado commands (six outcomes: met, missed, failed placement first, all failed).
- Bench `pixlayer`, first run of the halved layer 2026-11-30 (in U26's GitHub run 46473489942, then locally): red since `e1976fc`.
  - HDMI lost 3 lines in frame C (scale 1, no hog): the A/V pair was one job of 2 x 120 reads, and HDMI's line waited for all of it.
    Now the pair is two jobs of one line; HDMI goes between them. Frame C clean; the hog frame E: 468 HDMI lines late (was 556).
  - The A/V check `> 1500 lines` was the unhalved count. Now per frame: L = H / 2 layer lines, all shown unless the hog ran
    (5 x 270 + 90 for D's 180 lines; 1310 shown, 130 late under the hog). PASS; `still60` PASS.
  - Negative controls: `pix_layer.v` before the fix fails (frame C); the A/V side without its last line fails (269 of 270).
- Board 2026-11-26, first menu build (`7d896cc9`: 960 x 540 to 270 lines, every second line, from line 15): the menu on the Sony,
  about 10 lines too high (top row cut, black below), text not readable. Changed to the halving above.
- Board 2026-11-27, halving (`fb7e6eae`, HDMI 576p): the menu on the Sony, top row cut, black band below (288 lines are more than
  the Sony shows, about 275; the window cannot go lower: the active lines end at 300); text soft (thin horizontal strokes smeared by
  the average). MultiCore's host does the same (540 canvas to 270 lines, white 175). Alex: try interlace (above), built 2026-11-27;
  the benches do not exercise it (`avout` halts for three lines, `pixlayer` ties `tv_il` to 0).
- Board 2026-11-27, interlace (`8482650d`, run 492: 28,495 LUT (87.4 %), 64 block RAM tiles, 34 DSP): the menu sharp (Alex: "Das
  interlacing ist fein"). HDMI at 576p (canvas 720 x 576 then, 288 lines a field): the Sony cuts the top and the bottom (it shows about
  275 lines a field); Alex's HDMI monitor cuts left, right and bottom (it overscans 576p; our AVI InfoFrame sends SCAN_INFO 00). HDMI
  at 1080p (960 x 540, 270 lines a field): the menu fits on the Sony, the top row slightly cut. Alex: 576p for its larger letters,
  nothing cut. MultiCore T259 D17 (2026-11-27, our change on their branch `fw/canvas-576`, their PR #160): the 576p canvas is 720 x 540,
  18 lines down, for the host and every core. Pinned with SDK `sdk-0.6.0-bc16620f` (their `integration` bc16620f, the API headers of
  b3f13bfc), which also makes the menu opaque (T239.3 D56: fixed transparency position 0, was 25 %). The bitstream is unchanged.
- Board 2026-11-27 (Alex): the analogue picture good. Saving in a cartridge (Wasteland) about ten times slower than trx64g and than trx64u
  before the SDK. Cause in MultiCore's base (T154): the write-back held the cartridge's flash (`C64_IRQ_FLASH` off, the C64 waits on a
  flash write) for the whole rebuild of the `.crt` file; the firmware before held it only for the copy into RAM. MultiCore T154 D6 (Alex
  2026-11-27, our change on their branch `fw/wb-async`, their PR #162): the changed 8 KiB blocks are copied under the hold, the hold ends,
  the file is written from the copy and the old file. Pinned with SDK `sdk-0.6.0-bbf383ec` (their `integration` bbf383ec, base ca07a9ef,
  the same API headers). The bitstream is unchanged.
- Open: the save speed on the board (Wasteland on trx64u against trx64g, T154 S9); the 576p canvas and the opaque menu on the board (the TV gets the 1080p lines 22 to 291: top row slightly cut there; MultiCore's
  host puts its 270 lines at 24 to 293), the HDMI monitor's left and right edge at 576p, NTSC, Y/C / composite on a CRT or monitor;
  a setting "Primary out: HDMI / Analog" that picks the 576p / 480p canvas for the TV whatever the HDMI mode is (the canvas is the base's, `video.cc`
  `menu_canvas_of`: MultiCore, after Alex has seen the core's part).
