# U30 — HDMI audio: the IEC 60958 channel-status block is 192 frames

**Status:** 🔨 built 2026-12-04 on branch `hdmi-iec-block` (from `integration` f9ea10a4): the fix in both copies of `packet_picker.sv`, a
bench with a negative control; CI run 47290488311 green (bitstream WNS +0.099 ns, §4). Merged into `integration` 2026-12-04 (PR #18, Alex), on `main` c82cc631
(PR #22); MultiCore's pin `fw-main-c82cc631` (2026-12-06). The sound on Alex's screens is open (§4).
**Repo:** TRX64-Ultimate: `designs/c64_basic/hdmi_enc/packet_picker.sv` (the encoder c64_basic builds), `packet_picker.diff`,
`cores/icepi/hdmi/packet_picker.sv`; `designs/c64_basic/sim/hdmi_iec/`; `ci/sims.txt`, `ci/sims.deps`.

## 1. Origin

MultiCore #189 (reporter Mikey351AU): a Sony KDL-22S5700 plays no HDMI sound. MultiCore T275 found the cause, and T283 rolls the fix
out to its host and its 14 core copies. MultiCore told us on 2026-12-04, because our copy has the same defect (Alex asked them to).

## 2. The defect

`packet_picker.sv` counts IEC 60958 frames, 4 per audio sample packet. `audio_sample_packet.sv` sets a sample's B flag (block start)
where `frame_counter + i`, taken modulo 192, is 0. The counter wrapped on the old value, with non-blocking assignments:

    frame_counter <= frame_counter + 8'd4;
    if (frame_counter >= 8'd192) frame_counter <= frame_counter - 8'd192;

So the counter ran 0, 4, ..., 188, 192, 0. Each block was 196 frames, with two B flags 4 frames apart (at 192 and again at 0).
Lenient sinks ignore that; a strict one mutes. Both copies here had it: the vendor copy (`cores/icepi/hdmi`, came with icepi) and the
fork. MultiCore reports that upstream hdl-util uses a blocking `=` there; that has not been read here.

## 3. The fix

The counter now wraps on the new value: 0, 4, ..., 188, 0. A block is 192 frames with one B flag.

    if (frame_counter >= 8'd188) frame_counter <= frame_counter - 8'd188;
    else frame_counter <= frame_counter + 8'd4;

This is the reporter's patch (#189). MultiCore's proofs:
- The reporter built MultiCore's NES with the patch, and the Sony plays sound (2026-12-03).
- MultiCore's diag core played its test noise in all 8 stream variants on two of Alex's screens (2026-12-04).

`cores/icepi/hdmi/packet_picker.sv` gets the same change, so `packet_picker.diff` (fork against vendor) still shows only the fork's
own changes. Its hunk offsets moved by two lines.

## 4. Checks

- **Bench `hdmi_iec`** (tier 1, `designs/c64_basic/sim/hdmi_iec/run.sh`):
  - It drives `hdmi_enc/packet_picker.sv` with the vendor packet files: a sample every 11 clocks, back-to-back packet slots,
    `packet_enable` at a slot's last pixel, as in `hdmi.v`.
  - It reads every audio sample packet's four B flags. The first must be frame 0, each next one exactly 192 frames later, and no
    packet may carry two.
  - Result: 241 packets, 964 frames, 6 B flags: PASS. The negative control `old` (the previous wrap) is caught (3 checks).
  - `ci/sims.sh --check-deps hdmi_iec` passes.
  - The bench covers only `hdmi_enc`'s copy. The vendor copy (no `ce`, no `aspect`) carries the same three lines, but no bench runs it.
- **Bitstream:** GitHub run 47290488311 (706ffb9, key `c64u-fc2f34effc440f0d`, release `fw-bit-c64u-fc2f34effc440f0d`): every job green.
  c64_basic **WNS +0.099 ns**, 28,548 Slice LUTs (87.57 %). That came from the third pass (`ExtraNetDelay_high`); pass 1 gave -0.272 ns and
  `AltSpreadLogic_high` -0.054 ns. U29's build: +0.024 ns, 28,517 LUTs.
- **Open:**
  - The sound on Alex's screens with the new `trx64u.cor` (no regression on the lenient sinks).
  - The strict sink is proven only on MultiCore's cores.
  - The fix reaches the MultiCore package with the pin `fw-main-c82cc631` (their PR #263, Alex merges).

## 5. History

- **2026-12-04:** built on `hdmi-iec-block` after MultiCore's notice (T275/T283), bench and negative control green.
- **2026-12-04:** run 47290488311 green, WNS +0.099 ns. Waits for Alex's merge and the sound on Alex's screens.
- **2026-12-04:** merged into `integration` (PR #18, Alex).
- **2026-12-06:** on `main` c82cc631 (PR #22, Alex); MultiCore's pin `fw-main-c82cc631` (their PR #263).
