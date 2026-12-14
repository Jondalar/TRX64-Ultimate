# U36 — A CPU write to $0000/$0001 leaves the phi1 byte in RAM

**Status:** ✅ done 2026-12-14: board test passed (`general/ram0001/test1.prg`, `general/fuxxortest/ef2-inst4a.prg`), on
`integration` (PR #31), released in v0.4.1 (`main` 90ca62e6, PR #33).
**Repo:** TRX64-Ultimate: `cores/icepi/c64_top.v`, `cores/icepi/c64_bus_arbiter.v`; benches
`designs/c64_basic/sim/turbo` (`port01`), `designs/c64_basic/sim/lorenz` (`VICE_BORDER=1`).

## 1. Origin

enver-haase's draft PR #30 (2026-12-12), and the same report in TRX64-Ultimate-Kawari (issue 1, fixed in 8012854b) and
TRX64U-MultiCore (#335). A 6510 write to `$00`/`$01` goes into the CPU's port. The 6510 does not drive the data bus in that
cycle, but it puts out the address and pulls R/W low, so the RAM cell underneath is written with what the bus still holds
from phi1: the VIC-II's fetch (VICE: `zero_store()`, `vicii_read_phi1_lowlevel()`). `c64_bus_arbiter.v` wrote the CPU's
byte (`ram_din = cpu_dout`). VICE's testprogs `general/ram0001/test1.prg` and `general/fuxxortest/ef2-inst4a.prg`
(Emu-Fuxx0r v2, Plush 2001) check it. Alex, 2026-12-13: "Wir fixen das. Ich will nicht auf ihn warten."

## 2. Design

- PR #30's two commits as they are (enver-haase's): `c64_top.v` gives the arbiter `cpu_port_wr`, a CPU write to
  `$0000`/`$0001` that is not an app DMA cycle (`we_a && addr_a[15:1] == 0 && !ext_dma_cyc`). In that cycle the bus mux
  leaves `bus` at its hold (`last_bus`) and `ram_din` is `last_bus`. Kawari's 8012854b is the same change.
- REU DMA and app DMA writes to `$0000`/`$0001` keep their own byte.
- Turbo: unchanged. In turbo `c64_turbo.v` writes RAM through `c64_mem`'s port B with the CPU's byte. Alex, 2026-12-13
  (Kawari, the same code): turbo stays so.

## 3. Checks

- Turbo bench `port01` (Kawari's test, `t/port01.asm`, DEN off so the phi1 bytes are known as in T74's `openbus`): RAM
  `$0000`/`$0001` must hold a VIC byte (`$5C`, `$11`, `$22`) after `STA $00`/`STA $01` at 1 MHz, not `$2F`/`$37` or the
  `$A5` put there first; the turbo bytes are printed. Whole turbo bench on the builder 2026-12-13 (`trx64-sim-env:4`): PASS;
  `port01` 1 MHz `$0000` = `$11`, `$0001` = `$5C`; turbo `$2F`, `$37`.
- Lorenz bench with `VICE_BORDER=1` (the verdict from `$D7FF`, else the border colour), on the builder 2026-12-13, the same
  bench with `integration`'s RTL and with this change: `ef2-inst4a` and `ram0001/test1` FAIL before, ok after; `ef1-nmi`,
  `ef2-inst2`, `ef2-inst3`, `ef2-inst4b`, `ef2-inst4c` ok in both. Not run: `test-fuxxored.prg` and `ef2-inst1` (they need
  a 1541). The testprogs come from VICE's SVN (`testprogs/general`) and are not in the tree.
- Board (2026-12-14, Alex): `ram0001/test1.prg` and `ef2-inst4a.prg` green on the C64U (6510: the port reads `$35`, so
  `ef2-inst4a` passes here; on MultiCore's c128 it reads `$75`, T306 D6).
- Our pipeline 49166602705 (13bfd32, Hetzner): timing met, WNS 0.002 ns, 28,508 LUT (87.45 %); trx64u emulator tests green.
- Vivado (enver-haase's runs, PR #30): default build timing met, WNS 0.002 ns, 87.45 % LUT. Kawari's build of the same
  change: WNS +0.009 ns.

## 4. History

- **2026-12-14:** released in v0.4.1: `main` 90ca62e6 (PR #33, docs PR #32 before it), main run 49375027736 green, tag run
  49376927243 green, pre-release `fw-v0.4.1-90ca62e6`, GitHub release v0.4.1 (`tools/release_trx64u.sh`). `trx64u.cor` sha256
  220df8b9…, 3,961,201 bytes; `trex_crt.u2a` unchanged. Pin sent to MultiCore. Done.
- **2026-12-14:** board test passed (Alex: "beide grün"): `trx64u-u36.cor` (pipeline 49166602705 of 13bfd32, c64_basic WNS
  0.002 ns, 87.45 % LUT) from `/SD/cores/` with the stock ROMs in its own `roms/`; `ram0001/test1.prg` and `ef2-inst4a.prg`
  both turn the border green. Alex: release it (v0.4.1).
  PR #31 merged (`integration` 456ad120; PR #30 counts as merged, same commits); its run 49329089517 green, tier 2
  benches (turbo PASS with `port01`), bitstream, emulator tests.
- **2026-12-13:** Alex: fix it now, not wait for PR #30's board test. Built on `u36-port-write-phi1`: PR #30's commits,
  Kawari's `port01` bench, `VICE_BORDER` in the Lorenz bench's header. Lorenz before/after and the turbo bench on the
  builder (§3).
