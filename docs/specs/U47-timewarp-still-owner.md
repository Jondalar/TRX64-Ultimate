# U47 — trx64u Timewarp: the still and its bar come back, the scrub as trx64g does it (issue #58)

**Status:** 🔨 part 1 (the still, 956df84) and part 2 (the scrub, §6) built 2026-12-20 on `u58-timewarp-still` (from `integration`
1f7841f); part 3 (§6.7) built 2026-12-21 on MultiCore's SDK 0.7.0: the page draws on the screen group (T335), the white is gone, the
still lies where the live picture is, the SIDs are muted for the whole freeze. Emulator checks green, every negative control red as it
should be; the board test (§5) is open.
**Repo:** TRX64-Ultimate: `software/trx64u/ring/twstill.cc`, `ringops.cc`, `ringops.h`, `ring_still.h`, `ringsys.h` (a comment),
`base/lib_trx64u.cc` and `app/toml_b.toml` (comments), `base/ops_trx64u.txt` (the golden), `tools/emu_ops.py` (the emulator test), this spec,
`TODO.md`, U18's history. Part 2: `ring/ring.cc`, `ring/ringops.cc`, `ring/twstill.cc`, `base/u64cfg.cc`, `base/u64cfg.h`,
`base/lib_trx64u.cc`, `base/ops_trx64u.txt`, `tools/emu_ops.py`, `tools/u47_scrub.py` (new). Part 3: `software/trx64u/sdk.pin`,
`fetch_sdk.sh`, `tools/builds.py`, `ci/test_builds.py`, `ci/lane.sh`, `ci/lint.sh`, `gateware/c64_basic.toml` (`trx_mode`, read only),
`tools/hdmi_modes.py`, `ring/twgeom.h` (new, generated), `ring/twstill.cc`, `ring/twbar.cc`, `ring/twbar.h`, `ring/ringops.cc`,
`ring/ringops.h`, `ring/ring_still.h`, `ring/ring.cc` (a comment), `base/u64cfg.cc`, `base/u64cfg.h`, `base/c64core.cc`,
`base/lib_trx64u.cc`, `base/ops_trx64u.txt`, `app/toml_b.toml`, `tests/twgeom/check.py` (new), `tools/emu_ops.py`, `tools/u47_scrub.py`,
`README.md`.

## 1. Origin

Issue #58, Alex, 2026-12-20, two videos of Timewarp: the Gideon app works, trx64u does not. "UI ist anders, weißer Rand, Screen updated
nicht." On trx64u's page there is no bar, white bars beside a 4:3 picture, and the picture does not follow LEFT / RIGHT.

## 2. Cause (the code of `integration` 1f7841f, MultiCore SDK 0.6.7 = their 2fa7d7f0)

- The page's coming is the core hook `menu_video(1)`: `lib_trx64u.cc:131-141` `hook_menu_video` calls the ring library's export
  `page(1, rgb)` (`ring_still.h`). The base calls the hook inside its hook guard (`hookhost.cc:130-137`), which puts the task on the trx64u
  library's account (`hooklib.cc:14-22`, `libload.cc:169-182`).
- `page()` ran the whole page there: `twstill.cc:97-128` `open_page` took the 1,036,800-byte surface with `r_malloc` (`:103`), which is
  `api->mem->malloc` (`ringsys.h:39`) = `svc_malloc`, charged to `owner_at(return address)` (`libload.cc:192-195`). Since base 4.0 a library
  is linked, without an image range (`libload.cc:1518-1523`), so `owner_at` falls back to the task's account (`libload.cc:156-165`, `:145-149`):
  trx64u's, whose `heap_peak` is 66,044 (`app/toml_b.toml:136`). `alloc_for` refuses (`libload.cc:206-224`); measured in ue2emu (§4 N1):
  `"trx64u": 1036800 bytes asked with 0 held, over its declared heap peak of 66044; the request is refused.`, then twstill's
  `no memory for its 1036800 bytes; the page keeps the base's still` (`:105`). No element: no bar (`twbar.cc` paints only into that
  surface), the base's own 4:3 still with LVGL's white layer around it, and nothing follows a scrub.
- Behind it, a second fault: with memory, `show()` would have named trx64u as the element's owner (`libsvc.cc:452-456`), while a scrub step's
  `update()` runs in `tw.step`, which the registry runs on the ring library's account (`ops.cc:419-423`); `OverlaySvc::update` asks for the
  same owner (`overlay.cc:620-633`) and answers `OVL_E_HANDLE`, which `twstill.cc:117` and `:164` ignored. A bigger `heap_peak` for trx64u
  alone would not have fixed it.
- It broke with 7c7d40b (2026-11-26, base 4.0: ring and trx64u linked through the TOML B). Before, ring was a loaded image and `owner_at`
  found ring by the return address.

## 3. Fix

- **D1 The page on the ring library's account.** A new operation of the ring library, `ring.still` (one int `behind`, 0..1;
  `ringops.cc:624`, handler `twstill.cc:156` `tw_still_op`), opens (`open_page`) and closes (`close_page`) the still under the mutex, as
  `page()` did. The export's `page()` (`twstill.cc:191-219`) takes nothing itself: it stages the palette and calls `ring.still` through
  `api->ops->call` (`:215`). That is `LibLoader::svc_call` → `OpRegistry::call` → `run` (`libload.cc:296-308`, `ops.cc:440-456`), which
  brackets the handler with the ring library's slot (`ops.cc:419-423`, `libload.cc:137-142`; the slot is set at the link,
  `libload.cc:1095`). So the surface, `show()`, every `update()` (the scrub steps run in ring's operations too) and `remove()` have one owner:
  ring.
- **D2 Tasks and locks.** `svc_call` runs the handler on the calling task, without the executor and without a lock (`libload.cc:296-308`,
  `ops.cc:407-456`); the operation gate refuses only slot operations (`mediamounts.cc:1032-1039`) and the after-operation sync returns at
  once for a core without `needs_program` (`boot.cc:349-358`; `base/desc.toml` has none). It is the path the hook `menu_closed` already takes
  for `ring.unfreeze` (`lib_trx64u.cc:113-123`). The handler runs on the menu task, as `page()` did, so `remove()` does not wait for that
  task (`overlay.cc:482-499`). The mutex is not recursive (`svc_sync.h`): `page()` stages the palette under it and lets go before the call.
  `ring.init` makes the mutex (`ringops.cc:563`, `tw_still_init`), on ring's account, before the main loop that opens the menu runs
  (`run.cc:900-909`, `:1239-1268`).
- **D3 Failures visible.** `update()`'s answer is logged in `open_page` and in `tw_still_scrubbed` (`twstill.cc:126`, `:233`); every failure
  of the still logs `[RING] Timewarp still: <why>`, and `ring.still` answers `OPE_FAILED` with the reason, which `page()` logs.
- **D4 Budget, by the TOML B (`app/toml_b.toml`, ring: `heap_keep` 1,486,893, `heap_peak` 3,968,668).** While the page shows, ring holds
  its keep and the still: 1,486,893 + 1,036,800 = 2,523,693 B, under the peak. The peak was set for the keep, the still and a `.trxring`
  save at once: 1,486,893 + 1,036,800 + 1,444,975 = 3,968,668 (U18 history 2026-11-24; Alex: as the Gideon app does). No change; the
  arithmetic now stands beside the figure. trx64u takes nothing for the still any more.
- **D5 Comments the code contradicted, fixed:** `twstill.cc`'s head and `STILL_BYTES` (the surface "counts against ring's heap_peak": now it
  does, and why), `ring_still.h` (`page` hands the page to `ring.still`), `ringsys.h` (api->mem is "the library's own account": it is the
  task's), `lib_trx64u.cc` `hook_menu_video` (the screens.cc lines of 0.4.6 → `screens.cc:1803-1813`, `ui.cc:2290-2303` of 2fa7d7f0).
- **D6 The golden:** `op ring.still behind:int:0:1:0:` after `ring.unfreeze` (`base/ops_trx64u.txt`, the registration order).

## 4. Checks

| # | What | How | Result |
|---|---|---|---|
| S1 | lint, build, link, pack | `ci/lint.sh core:trx64u`; `pack_cor.sh` (symcheck, `--ops` against the golden, heap check, `cor_pack.py check`) | green |
| S2 | the page shows ring's still, a scrub step paints it again, the close removes it; `ring.still` through REST | `pack_cor.sh --emu` (`emu_ops.py` `u47_checks`: `menu.screen` F1/timewarp + the menu button, `tw.step -1`, the button again, REST `ring.still` 1 and 0; any `[RING] Timewarp still: ` or `over its declared heap peak` line fails) | green |
| N1 | negative control: the same check on the code of 1f7841f | `emu_ops.py` on its `.cor` (not committed) | red at once: the refusal line of §2 |
| S3 | every step shows its frame, the bar is there | ue2emu probe (not committed): `10 printti:goto10`, Timewarp, `tw.step` -50, -50, +25, a PNG each | TI 302-368 at -1.0 s, 245-308 at -2.0 s, 272-338 at -1.5 s; bar, glyph, track |
| S4 | the board | §5 (Alex) | open |

## 5. Board steps (Alex)

1. Put `trx64u.cor` of this branch on the board (`/SD/cores/`), start it, start Steel Ranger 2 (the EasyFlash CRT), wait for the
   Protovision logo screen, let it run a few seconds.
2. Open Timewarp (the row "Timewarp..." or its hotkey). The bar is at the bottom; around the picture it is black, no white bars. The
   still lies exactly where the live picture was: no jump at the open and at the close, in Fit, Integer and Fill (Video settings) and in
   PAL and NTSC (System Mode; 60 Hz is where the base's rectangle was 1800 wide, part 3).
3. LEFT / RIGHT (and UP / DOWN): every step shows its own frame, the logo whole and the text below it as text; no SID sound while stepping;
   the bar's time and frame number follow. The first LEFT shows the picture the page opened with (§6.6). No white at any time: not at the
   open, not while stepping, not at the close (part 3). No sound with the page open, also while a menu action runs (e.g. Save .C64RE
   Dump).
4. The menu button after steps: the machine runs on from live, with its sound. Again Timewarp, steps, RETURN: the machine runs on from the
   frame shown. Again Timewarp, steps, RUN/STOP: the menu closes and the machine runs on from live.
5. The same with Wasteland (a disk game) for 2-4.

## 6. Part 2 — the scrub (board test of 956df84, 2026-12-20)

### 6.1 The board result

Alex tested `trx64u` u47 (956df84) with Steel Ranger 2 (EasyFlash CRT, the Protovision logo screen, a multicolour bitmap logo with text):
the page shows its still and "now" is right, but (a) the SID makes noise on every scrub step, (b) the scrub's stills are wrong, the logo
broken into blocks and noise where the text was, (c) the picture flickers white. The reference that works is the trx64g app
(`TRX64-Ultimate/software/ultimate-app`, u18 0103c585): `trx_timewarp_ui.cc`, `trx_ring.cc`, `trx_video.cc`, `c64.cc`.

### 6.2 trx64g and trx64u side by side

The ring engine is one code: `ring.cc` is the line-by-line port of `trx_ring.cc` (`put_back`, `replay_vic`, `replay_cia`, the scrub);
`stop_machine` (`ring.cc:552`, `trx_ring.cc:562`) was the same at 956df84, `replay_vic` (`ring.cc:743`, skips `$D012` at `:749`) is.
What differs is around it:

| # | Step | trx64g | trx64u at 956df84 | Here |
|---|---|---|---|---|
| 1 | Where the freeze stops the machine | at a frame start: `trx_video.cc:1076` `trx_video_freeze_enter` waits for the VSYNC (`:1113` `wait_frame_start`), then `GATE_FRZ` (`:1120`); ue2emu: 11 of 11 freezes on lines 11-32 | at once, anywhere: the base's `Freeze::enter` (`.sdk` 0.6.7 `freeze.cc:17` `ops_->stop(true)`); the ring's `stop_machine` leaves a stopped machine where it stands | the scrub's first step lets the frozen machine run on to line 0 (row 2) |
| 2 | The raster compare (`$D012`, `$D011` bit 7) | write-only, in no block, `replay_vic` does not write it: at a frame start it is the one the frame start has | the one the freeze line had: a frame run by a step raises its raster IRQ where the frozen frame's IRQ chain had set it | `ring.cc:1465` `scrub_begin_locked(true)` → `stop_machine(..., run_on)`: the machine goes on to the stop at line 0 cycle 12 (`POS_ARM \| 12`, as trx64g stops a running machine, `trx_ring.cc:562-578`); its writes are logged and walked back like any frame's |
| 3 | Sound | `c64.cc:1218` `backup_io` → `freezer_mute_sids` (`:1164`), given back at the unfreeze (`:1678`, `:1775`) | nothing mutes (`u64cfg_mute_sids` had no caller): every step runs a frame with the SIDs live | `ring.cc:120` `scrub_hold`: the operation `u64.mute_sids` (`u64cfg.cc:482`, registered `lib_trx64u.cc:217`) mutes from the start of the scrub (before row 2's run) to its end (`scrub_final_locked`, `commit_locked`, the loads) |
| 4 | Behind the still | still and bar drawn into the back buffer, the flip at the frame start (`trx_video.cc:806-822`) | `twstill.cc` paints into the surface shown, then `update()`; the base redraws with LVGL in one buffer, DIRECT mode (MultiCore `ui.cc:56-62` `single_buffer`), its bottom layer white | base point (§6.5); part 3: the screen group, two buffers and the flip as trx64g (§6.7) |
| 5 | Ways out | a rewind made pending only by RETURN (`trx_timewarp_ui.cc:345-347`); RUN/STOP `leave(false)` (`:241`) runs no frame | every step made its frame pending (`ringops.cc` `go_to`): the menu button after steps ran on from the frame shown; `tw.cancel` ran a step to the newest | `go_to` makes nothing pending (`ringops.cc:97`), `op_cancel` (`:140`) runs no step, `op_unfreeze` (`:584`) starts the next page at the newest |
| 6 | The timeline when the page opens | `trx_ring_poll()` before the page (`trx_timewarp_ui.cc:333`) | `ring.poll` does not run while the menu is open (`lib_ring.cc:33` `when_frozen = false`) and ran up to 100 ms before the freeze: the page's newest frame was up to 5 frames old, the first step went that much too far (measured: 3) | `tw_still_op` polled when the page came; part 3: the core hook `freeze_start` polls at every freeze (§6.7) |
| 7 | Where the still lies | the scaler's own table (`trx_video.cc:481-519`) | the base's `picture_rect` (MultiCore `video.cc:443`); ue2emu: the still 1920 wide, the live picture 1600; on the board it matches at 50 Hz | base point (§6.5); part 3: our own table from the scaler's, `ring/twgeom.h` (§6.7) |
| 8 | The debugger's land | the machine stays where it stands | the same | the same: `land_locked` → `scrub_begin_locked(false)` (`ring.cc:1673`), no run on past a breakpoint |

### 6.3 The causes

- **(a) SID noise:** row 3. Each step runs a whole frame (`put_back` and the frame to the still) with the SIDs live; trx64g mutes from its
  freeze to its unfreeze. Measured (ue2emu `--audio-wav`, the test program's steady sawtooth): on 956df84's code 12 of 9,270 20-ms windows
  with the tone while 6 steps ran; with the fix 0 of 9,364.
- **(b) Wrong stills:** rows 1 and 2. trx64u's freeze stops the program wherever it is; a raster IRQ before the stop has set the compare
  for the next IRQ of the chain, and no block and no replay puts it back. Every frame a step runs then raises the IRQ on the wrong line: the
  split comes in the wrong place or not at all, so bitmap data is shown as text and text as bitmap. Measured with the test program (§6.6):
  in a page session frozen where the compare is not the frame start's, every still lacks the split (14,880 pixels in lines 187-248); with
  the run on, every still equals the program's frame and the live picture of its counter. That Steel Ranger 2's logo screen is this case
  is the board test's to confirm: ue2emu cannot run that game here (no game data in the checks, its cartridge emulation is not the board's).
- **Not a cause:** the line ue2emu logs at every put-back, `SB_LOAD: ... RAM and colour RAM DIFFER from the snap's`. ue2emu files a snap
  under the hash of its CPU image (`u64-emulator` `crates/c64-bridge/src/engine_tap.rs:509` `side_keep`) and looks the loaded one up by it
  (`:544` `tap_load`); the test program's idle loop gives the same CPU image in every frame, so a later frame's snap answers. With the
  counter in A and X in the idle loop (a CPU image per frame) both apps say "equal": trx64g 36 of 36, trx64u 21 of 21 (frames up to
  3.3 M cycles back).
- **(c) White flicker:** row 4, the base's redraw. Not changeable through `svc_overlay.h` (no second buffer, no partial update, no
  background colour): §6.5.

### 6.4 The fix

Part 3 (§6.7) changed two of these: D7's operation now holds one of the mute's two holders (`u64cfg_mute`), and D11's poll moved into
the core hook `freeze_start`.

- **D7 Silent scrub** (row 3): `scrub_hold(bool)` (`ring.cc:120`) is the only place that sets `scrubbing` and calls `u64.mute_sids`; the
  mute comes before the run on (D8), so the rest of the frozen frame is silent too, and every way out of a scrub gives the gains back
  (`ring.cc:1610` `scrub_final_locked`, also on its error path, `:1738` `commit_locked`, `:2436` and `:2516` the loads). `u64.mute_sids`
  (`base/u64cfg.cc:482`): 1 = `u64cfg_mute_sids`, 0 = `u64cfg_restore_mixer` from the settings; golden line in `base/ops_trx64u.txt`.
- **D8 The steps from a frame start** (rows 1, 2): `stop_machine(sv, at_line0, run_on)`; `scrub_begin_locked(frame_start)`: the Timewarp's
  steps pass true (`ring.cc:1537`), the machine runs on from the freeze to line 0 cycle 12 and stops there (60 ms, else
  `[RING] no stop on line 0, pausing anywhere`, as trx64g).
- **D9 The land keeps the machine where it stands** (row 8): `land_locked` passes false.
- **D10 The ways out as trx64g** (row 5), `ringops.cc`.
- **D11 The page's timeline is current** (row 6): `trx_ring_poll()` in `tw_still_op` when the page comes.

### 6.5 Base points (MultiCore, not changed here)

- **White fill on redraw** (row 4): the bottom layer is white and drawn before the still; one buffer, rendered into directly. Needs the
  base: a black (or no) bottom layer under a still, or two buffers and a flip. The check reports it (`known base defect`), it does not fail.
  Part 3: MultiCore gave both (SDK 0.7.0, T335: the screen group, D2 the black bottom layer); the check fails on white now (§6.7).
- **A freeze at the frame start** (row 1), as `trx_video_freeze_enter` waits for the VSYNC: a possible improvement of the base, not a need;
  D8 covers the scrub.
- **The 60 Hz Fit layout** (row 7): `picture_rect` against the scaler at 60 Hz is not measured on the board. Part 3: the still no longer
  uses `picture_rect`; it lies where our scaler shows the picture (§6.7).

### 6.6 Checks (part 2)

`tools/emu_ops.py` `u47_scrub_checks`, in `pack_cor.sh --emu` after `u47`. The test program (`tools/u47_scrub.py`, generated, no game
data): a multicolour bitmap over cell rows 0-16, text over rows 17-24 by a raster IRQ split (lines 183/186 and 251), a 16-bit frame counter
in cell row 0 and text row 20, a block that moves, a border colour per frame, a steady SID sawtooth; two more IRQs (lines 300 and 8) only
move the compare on, so that a freeze from line 8 to 300 leaves a compare that is not the frame start's. As a PRG and as an EasyFlash CRT
(the counter in `$DF00`, a ROML bank per frame whose routine and byte reach the picture). `U47S_SKIP` (comma list) leaves checks out one by
one.

| Check | What it measures |
|---|---|
| picture | every still against the frame the program draws for its counter (the model, palette index per pixel, split included) and against the live picture of that counter, across the page sessions (each reports where the freeze stopped: the IRQ vector names the compare); the PRG's and the CRT's page is opened again until the freeze left a compare that is not the frame start's |
| sound | the WAV in 20-ms windows: the tone while the program runs, silence with the page open, silence while 6 steps run, the tone after the close |
| open | the first step from the page shows the page's still (the page opens on the frame the machine was frozen in and shows the frame drawn last, the one before it), and the steps -100 and -20 from the page land exactly |
| menu | the menu button after steps: the program counts on from the newest frame |
| return | on a full timeline (81.9 s, the board's state after that long): RETURN runs on from the frame shown |
| cancel | RUN/STOP runs no frame (no scrub line after `tw.cancel`) and runs on from the newest |
| land | the monitor library stops the program at a breakpoint (line 251) and lands on its frame (`checkpoint/capture`, `checkpoint/restore` over TCP 4312 with the UI token): the land walks back no more RAM writes than the frame has up to the breakpoint (22: three IRQ entries of 6 stack bytes, two vectors), no `no stop on line 0`, the PC is then the frame start's idle loop, the program runs on after `debug/continue` |
| crt | the EasyFlash CRT: its live picture, a page session, the stills against the model and the live pictures |

Results on the fixed build (`fw-bit-c64u-2cb4558165227250`, commit 4070f777; three runs, the last `pack_cor.sh --emu`): all green; 12
page sessions, frozen with the compare at 8 (1), 183 (2), 251 (8), 300 (1); 0 of 9,364, 8,882 and 9,362 windows with the tone while
stepping; the land walked back 22 RAM writes; `known base defect: white fill on redraw` 0 to 3 of 28 grabs. `u47`, `u45`, `k11` and the
ops list green.

Negative controls, each a build with one change reverted and the other checks left out by `U47S_SKIP`:

| Reverted | Check left in | How it failed |
|---|---|---|
| the run on (the steps call `scrub_begin_locked(false)`) | picture | 9 stills without the split: 14,880 pixels in lines 187-248 each, the live comparisons too (twice; a third run passed, its one session frozen at compare 8: since then the page is opened again until it is not) |
| the mute (`scrub_hold` calls no operation) | sound | 12 of 9,270 and 14 of 9,433 windows with the tone while the steps ran |
| `ringops.cc` as at 956df84 (go_to/cancel/unfreeze) | menu, return, cancel | the menu button after steps ran on from the frame shown (counter 19; twice) |
| only `op_cancel` as at 956df84 | cancel | `tw.cancel ran a frame (a scrub line after it)` (twice) |
| the poll at the page's opening | open | the first step showed counter 374 where the page showed 377: 3 frames too far (twice) |
| the land with the run on (`scrub_begin_locked(true)`) | land | 178 RAM writes walked back where the frame has 22 up to the breakpoint (the first form of this check, the C64 clock, failed once with 23,473 cycles and passed once with 3,817: the snap's position lies after line 0 cycle 12 in some frames, so the clock is no measure) |

Found by the checks, fixed in the test: ue2emu writes its `SB_LOAD` line into the middle of a console line (`[lib] [trx64u] menu_vi` + its
line + `deo(0)`); the check puts the console line together again. The EasyFlash variant wrote the border after the bank's routine, 9
lines later than the model; it writes it first now. The scrub checks end with the menu's Reset, as `u45` and `k11` type BASIC lines.

Where they run: the checks read the VIC window at fixed coordinates of ue2emu's 1920 x 1080 output png, which ue2emu writes from S45 on
(0.8.0 and later). CI's emulator job runs MultiCore's emu image (`matrix.yml`, ue2emu 0.7.0), whose png is the frame at its own size:
there `emu_ops.py` prints "u47s: NOT RUN" with the version and goes on (run 50684779993 failed reading the 0.7.0 png before this guard).
So the scrub checks run in `pack_cor.sh --emu` with ue2emu 0.8.x (the results above: 0.8.2), not in CI, until that image moves.

### 6.7 Part 3 — SDK 0.7.0's screen (2026-12-21)

MultiCore released SDK 0.7.0 (base 4.5, T335) in their new repository `trx64-mc/sdk-foundation`: a library may hold the picture itself
(`api->screen`, `svc_screen.h`; `api.md` 4.19). Part 3 moves the page onto it and closes the two points part 2 left (§6.5).

- **D12 The pin** (`sdk.pin`): 0.7.0, the release `sdk-0.7.0`, tarball sha256 `dd0d2c1c...b3fe3d` (checked by `fetch_sdk.sh`),
  `source_commit` e626fd47, base 4.5, ABI 4. The new key `sdk_repository`: `fetch_sdk.sh --release` passes it to
  `tools/builds.sh fetch --repo` (new option, `tools/builds.py`; three new cases in `ci/test_builds.py`), `ci/lane.sh` writes it into
  `deliver.json`. The hook table reaches `freeze_start` (`base/lib_trx64u.cc:171`, `sizeof(CoreHooks)` as its first word).
- **D13 The page on the screen group** (`ring/twstill.cc`), as trx64g draws (`trx_video.cc:791-822`): two buffers of the library's own
  (`make_buffers`, `:76`), the frame grabbed into the back one and the bar painted over it (`paint`, `:104`), `show()` and `wait_flip(100)`
  (`flip`, `:130`): the layer flips at a frame start, the buffer shown is never drawn into. The first buffer is painted before `take()`
  (`open_page`, `:182`): `grab()` needs no hold (`libsvc.cc` `scr_grab` → `overlay.cc` `paint_picture`), and from `take()` to the first
  `show()` the pixel layer is off (`overlay.cc` `layer_to_ui` → `video.cc` `Video::hide`), so only the standing machine's own picture
  shows, for one `show()` and not for the grab and the bar as well. While the library holds the picture the base draws nothing of its own (`overlay.cc:146-149`, the plan's
  holder `OVH_APP`); measured: no pixel of the base in or around the still (the picture and geometry checks below). `give_back()` at
  `menu_video(0)` (`close_page`, `:155`), then up to 100 ms for two frames before the buffers are freed.
- **D14 `lost`** (`:143`): the base calls it at the menu key while the library holds the picture (`run.cc:1354` → `screensvc.cc:122`) and
  at every close of the menu (`run.cc:1064`, `menu_closing`); `give_back()` and the end of the caller do not (`take_back(false)`,
  `screensvc.cc` `give_back`, `drop_owner`). `lost` asks for `menu_hide()`, not `exit_to_machine(0)`: the request is taken at the main
  loop's next pass (`overlay.cc:553-582`) and closes the menu only while it is still open (`overlay.cc:913-925`), so the menu key closes
  the page as the person's close does, and the call at a close the person made does nothing; `exit_to_machine` with the menu closed ends
  a resident application (`overlay.cc:933-939`).
- **D15 Where the still lies:** the live picture's rectangle as our scaler shows it, for every row of `hdmi_modes.vh` and the three
  scales: `tools/hdmi_modes.py` makes `ring/twgeom.h` from the scaler's table (`tw_plan`: the factor S, the buffer w x h, w <= 960 and a
  multiple of 8, the grab's size so that buffer pixel k shows the VIC column the scaler shows at output pixel S·k). The row and scale in
  use come from `mode_req` (`designs/c64_basic/mode_req.v`, the TOML A block `trx_mode`, read only; nothing writes `mode_req`); without it
  (ue2emu) 1080p Fit. The rectangle is exact; inside it a VIC column or line edge can lie one output pixel off where the scaler's step is
  no multiple of S, as in trx64g (its buffer pixel samples its first output pixel). `tests/twgeom/check.py` models scaler, layer and grab
  for all 21 rows x scales (in `ci/lint.sh core:trx64u`). The bar follows trx64g's `tw_layout` (`trx_video.cc:653-672`; `twbar.cc`).
- **D16 The SIDs for the whole freeze:** D3 of T335 mutes the setting "Volume" (`volume.cc:114-132` finds `VOLUME_KEY`, `desc.h:82`);
  trx64u has none (`own_volume`, its master is "Vol Master", `base/desc.toml:33`, `:64`), so D3 does not reach trx64u's SIDs. trx64g mutes
  from freeze to unfreeze (`c64.cc:1218`, `:1568`, `:1617`), and the TREX CRT app's DMA runs in the frozen menu. So `u64cfg_mute`
  (`base/u64cfg.cc:486`) keeps one mute with two holders: the freeze (`hook_freeze_start`, `lib_trx64u.cc:118`, to `hook_menu_closed`,
  `:143`, after the ring's rewind and before the base lets the machine run) and a scrub outside a freeze (`ring.cc:121` `scrub_hold` →
  `u64.mute_sids`: the monitor's land, `ring.cc:1674`, and REST `tw.step` with the menu closed, `ringops.cc:46` `go_to` has no frozen
  check). The gains come back when both let go; the mute zeroes the four SID channels and the speaker, the samplers stay (trx64g, Gideon
  `u64_mute_sids`); `fx_audio` writes through it.
- **D17 The poll at the freeze:** `freeze_start` (`core_hooks.h:104-109`: after the stop, before the menu) calls the new operation
  `ring.freeze` (`ringops.cc:584`, `trx_ring_poll()` only; not `ring.poll`, whose engine start 6 s after the boot must not come in a freeze).
  Every user of the timeline in the freeze (the page, REST `tw.*`, the dumps, the monitor's land) then starts from the frozen frame, as
  trx64g polls before its page (`trx_timewarp_ui.cc:333`); `tw_still_op` polls no more.
- **Memory** (`app/toml_b.toml`, ring's `heap_peak`): the two buffers at the largest plan, 1080p Fill 960 x 540: 2 x (1,036,800 + 15
  for the alignment) = 2,073,630; `heap_peak` 1,486,893 + 2,073,630 + a `.trxring` save 1,444,975 = 5,005,498 (was 3,968,668). The mode
  in use takes its own plan: 1080p Integer and Fit 2 x 864,015 = 1,728,030.
- **#459** (ue2emu: a standing layer core's still is black): blocks none of these checks. Measured: every still the checks take is the
  program's frame (the picture check), `grab()` gives the machine's frame in ue2emu.

Checks (part 3), in `tools/emu_ops.py` (`U47S_CHECKS` gained `white` and `geometry`):

| Check | What it measures |
|---|---|
| u47 | as before; REST `ring.still` 1 with the menu closed is refused now (`take()` needs the frozen machine: the line `[RING] Timewarp still: take: ...`), 0 is done |
| white | no white pixel in any grab while the page opens (right after the menu key, and with the still shown), after each step while it redraws, and as it closes; no grab after a step shows a picture drawn in part (lines that are neither the still before nor after the step) |
| geometry | the bounding box of the output pixels that are not black (`u47_scrub.rect`) is the live picture's (160, 0 to 1759, 1079 at 1080p Fit) for the still too, and the two agree pixel for pixel in 16-pixel bands along the four edges (`u47_scrub.edge_diff`): at 50 Hz on each still of a live frame whose border colours are not black, at 60 Hz (System Mode NTSC) on the READY screen. ue2emu shows 1080p Fit only; the other rows and scales are `tests/twgeom/check.py`'s |
| picture | as before, over 238 lines (the still above its bar, which lies lower now); an EasyFlash still above line 251: there the IRQ counts in `$DF00` and sets the border from it, and ue2emu keeps EasyFlash's RAM in the slot's own array (`u64-emulator` `c64-bridge` `slot.rs` `io_ram`), not in guest DDR where the ring puts the cartridge RAM back (`ring.cc` `cart_ram_put`). Measured: the border of lines 252-253 in a stepped EasyFlash still followed `$DF00` as the frozen machine left it, one count on per step (6 stills, colours 4, 5, 6, 7, 0, 1 of the table) |
| sound | as before, and: the line `[u64cfg] SIDs muted (the freeze holds)` before the page's still; silence while the frozen menu saves the machine (`machine.save_c64re`, DMA reads of the whole machine); `... the freeze let go` after the ring's rewind and before `[core] menu closed, machine running` |
| return | 300 frames back now (was 100): from the close to the grab after it the program runs about 100 frames in ue2emu (measured 97 and 102), so 100 was no margin (one run failed with 102) |

The sound checks cannot hear the freeze's mute in ue2emu: a stopped machine is silent there (the open page and the save were silent with
the mute disabled too); the log lines carry it. TREX CRT on a real cartridge (its DMA while it flashes) does not run in ue2emu.

Results on the bitstream of `fw-bit-c64u-2cb4558165227250` (commit 4070f777), ue2emu 0.8.2, the build container and then `emu_ops.py`
as `pack_cor.sh --emu` runs it (green twice on the code before the first buffer was painted before `take()`, once on the last code,
whose figures follow): `u47` 7 of 7; `u47s` all
green, 44 grabs without white or a picture drawn in part, the still's rectangle (160, 0)-(1759, 1079) = the live picture's at 50 Hz
(counters 19, 123, 226) and at 60 Hz, 0 of 10,158 windows with the tone while stepping, 0 of 46 while the frozen menu saved the machine,
the mute's holders in the log's order, 4 page sessions (compares 300, 251, 183, 251); `u45`, `k11` and the ops list (0 missing, 0 not in
the golden) green. The page's grab before the line `[RING] Timewarp still shown` (taken at once after the menu key, while the base
freezes; the menu opens 496 ms after the key in ue2emu) is black in every session: it comes before the still, the machine stands, and
ue2emu's standing machine shows no picture there; what the board shows in that moment is the board test's (§5 step 2).

Negative controls, one at a time, the other checks left out by `U47S_SKIP`:

| Changed | Check left in | How it failed |
|---|---|---|
| the old overlay path: fbae91d's `trx64u.cor` (SDK 0.6.7), its still where it lay then | white | `tw.step to counter 19: a grab while the page redraws: the grab has white pixels in 692 rows (the first 0, the last 691)` |
| `twgeom.h` 1080p50 Fit one factor to the right (x 162) | geometry (and `tests/twgeom/check.py --selftest`, 7 of 7 mutations) | `geometry 50 Hz, counter 122: the still's rectangle is (162, 1761, 0, 1079), the live picture's (160, 1759, 0, 1079)` |
| `hook_freeze_start` without its mute | sound | `the freeze does not hold the SIDs' mute before the page's still: no line '[u64cfg] SIDs muted (the freeze holds)' ...`; the acoustic "page open, no step: silent" passed (0 of 50 windows): ue2emu's stopped machine is silent |

## 7. History

- **2026-12-20:** built (D1-D6). `pack_cor.sh --emu`: `trx64u.cor` 3,935,886 B (sha256 79c90b5f...00b7d1, the same from a second build;
  bitstream of `fw-bit-c64u-2cb4558165227250`, commit 4070f777), heap 0x934FB0; `u47` 7/7 ok (the still shown, frame() 220 ms, the bar
  34 ms; painted again; removed; REST 1 and 0), `u45` and `k11` ok, the ops list 0 missing / 0 not in the golden. N1 red: on 1f7841f's code
  the check stops at the base's refusal for trx64u. S3: the probe's PNGs show the bar and each step's frame. `ci/lint.sh core:trx64u` green
  (reverse lint, rtl_check 42 blocks / 142 properties, the monitor socket's host test).
- **2026-12-20, part 2 (§6):** Alex's board test of 956df84 with Steel Ranger 2: SID noise on every step, wrong stills, white flicker.
  The comparison with trx64g (§6.2) gave the causes (§6.3); built D7-D11. The SB_LOAD "DIFFER" line was suspected first and is ue2emu's
  pairing (§6.3). A seq lookup for an index moved by the run on was tried and dropped: its negative control on a full timeline stayed
  green, nothing measured needs it. `ci/lint.sh core:trx64u` green; `pack_cor.sh --emu` green (`trx64u.cor`
  3,936,208 B, sha256 e1d0e58f...cf4068e; checks §6.6).
- **2026-12-21, part 3 (§6.7):** SDK 0.7.0 (T335) pinned from `trx64-mc/sdk-foundation`; the page on the screen group (two buffers, the
  flip at a frame start, `lost` → `menu_hide()`), the still at our scaler's rectangle (`twgeom.h`, 21 rows x scales), the SIDs muted from
  `freeze_start` to `menu_closed` with the scrub as a second holder, the ring's poll in `freeze_start`. `ci/lint.sh core:trx64u` green
  (reverse lint, rtl_check 43 blocks / 146 properties, the monitor socket's host test, the still's place); `tools/hdmi_modes.py check`
  green; `trx64u.cor` 3,946,134 B (sha256 e74002e8...309814), heap 0x936640 (9,659,968 B), the libraries keep 1,486,893, ring's peak
  5,005,498. Found by the wider picture compare: the EasyFlash RAM is not in ue2emu's guest DDR, so the scrub cannot put `$DF00` back
  there (§6.7, the check compares an EasyFlash still above line 251). The RETURN check's margin was none (§6.7). `ci/lint.sh tree`: its
  two code_hash checks (keys, code hash self-test) fail on this Mac because `tree-sitter-language-pack` is not installed here; the rest green.
- **2026-12-21, merge and SDK 0.7.1:** integration (U46) merged in; the app then did not link on 0.7.0 (CI run 50700787203: port_asm.S's
  jal to `freertos_risc_v_application_interrupt_handler` past 1 MiB, the app's code between port_asm.o and libtrxbase.a). Fixed in the base's
  linker.x (sdk-foundation#3, merged), released as SDK 0.7.1 (78648da9); pinned. With that linker.x the merged tree linked and passed every
  emulator check under ue2emu 0.8.2 (U46, u47, u47s, u45, k11, 436 of 436 operations).
- **Checked, same as trx64g (part 2):** the page opens on the frame the machine was frozen in, its still is the frame drawn last (the one
  before), so the first LEFT shows the same picture. trx64g's bar does the same (`trx_timewarp_ui.cc:79-80`, `back = 0`: the freeze point);
  its one second back (`:85`) is only the text window it opens when the bar is not available. Same behaviour, nothing to change.
- **Found, not changed here:** the monitor's RPC saves and loads (`trxmon/hw_trx.c` → the export "ring": `ring_api.cc`
  `api_ring_save_native` → `trx_trxring_save`, dump, load) take their memory on the account of the monitor's task (`heap_peak` 50,244),
  by the same rule (`libload.cc:156-165`); `trx_trxring_save` asks for 64 KiB and more (`trxring.cc:249-252`). Not measured.
