# U47 — trx64u Timewarp: the still and its bar come back (issue #58)

**Status:** 🔨 built 2026-12-20 on `u58-timewarp-still` (from `integration` 1f7841f); emulator checks green, negative control red as it
should be; the board test (§5) is open.
**Repo:** TRX64-Ultimate: `software/trx64u/ring/twstill.cc`, `ringops.cc`, `ringops.h`, `ring_still.h`, `ringsys.h` (a comment),
`base/lib_trx64u.cc` and `app/toml_b.toml` (comments), `base/ops_trx64u.txt` (the golden), `tools/emu_ops.py` (the emulator test), this spec,
`TODO.md`, U18's history.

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

1. Put `trx64u.cor` of this branch on the board (`/SD/cores/`), start it, start Wasteland, let it run a few seconds.
2. Open Timewarp (the row "Timewarp..." or its hotkey). The bar is at the bottom; around the picture it is black, no white bars.
3. LEFT / RIGHT (and UP / DOWN): every step shows its own frame, the bar's time and frame number follow.
4. RETURN: the machine runs on from the frame shown. Again Timewarp, then RUN/STOP: the menu closes and the machine runs on from live.

## 6. History

- **2026-12-20:** built (D1-D6). `pack_cor.sh --emu`: `trx64u.cor` 3,935,886 B (sha256 79c90b5f...00b7d1, the same from a second build;
  bitstream of `fw-bit-c64u-2cb4558165227250`, commit 4070f777), heap 0x934FB0; `u47` 7/7 ok (the still shown, frame() 220 ms, the bar
  34 ms; painted again; removed; REST 1 and 0), `u45` and `k11` ok, the ops list 0 missing / 0 not in the golden. N1 red: on 1f7841f's code
  the check stops at the base's refusal for trx64u. S3: the probe's PNGs show the bar and each step's frame. `ci/lint.sh core:trx64u` green
  (reverse lint, rtl_check 42 blocks / 142 properties, the monitor socket's host test).
- **Found, not changed here:** the monitor's RPC saves and loads (`trxmon/hw_trx.c` → the export "ring": `ring_api.cc`
  `api_ring_save_native` → `trx_trxring_save`, dump, load) take their memory on the account of the monitor's task (`heap_peak` 50,244),
  by the same rule (`libload.cc:156-165`); `trx_trxring_save` asks for 64 KiB and more (`trxring.cc:249-252`). Not measured.
