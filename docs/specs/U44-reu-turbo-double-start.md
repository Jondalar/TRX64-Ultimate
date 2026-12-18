# U44 — Turbo: one write to $DF01 starts one REU transfer, not two (issue #43, PR #45)

**Status:** ✅ done 2026-12-17: on `integration` (PR #47, a273ee8; PR #45's commit 4070f777 by NebulaSleuth unchanged, plus one correction
of its comment), integration run 50053774483 green; the board passed S4 (EXTRA 0 in every case); issue #43 closed.
**Repo:** TRX64-Ultimate: `cores/icepi/c64_top.v` (the REU's clock enable), `designs/c64_basic/sim/turbo/run.py` and
`t/reuexec.asm` (the bench), this spec, `TODO.md`. Kawari took the same as K13.

## 1. Origin and problem

Issue #43 (NebulaSleuth, trx64u 0.4.2 on a C64U): with turbo on (`$D031` = `$8F`) and the screen on, an REU transfer now and then moves one
byte more than its length register asks for: 143, 132 and 171 of 60,000 fetches; none at 1 MHz, none with the screen off. The cause, read
in the RTL on 2026-12-16:

- the REU takes a register write once in every PHI2 high, at the strobe `phi2_h` (`cores/icepi/c64_reu.v`, `if (reu_we && phi2_h)`;
  `phi2_h` is one clock of the one-hot `phi_phase_start` in `vicii.v`), and clears the execute bit at the end of a transfer as PHI2 rises
  (`ST_DONE`, `phi2_p`);
- the turbo engine ends its bus cycle only at a PHI2 fall with RDY (`c64_turbo.v`, `done_ok`), and RDY is low during the REU's DMA;
- so a write to `$DF01` in the cycle in which BA goes low stays on the bus through the badline and the transfer; after the DMA the arbiter
  gives the bus back to the CPU's address and write, and the REU takes the write again: execute is set a second time and one more byte moves.

## 2. Decisions

- **D1:** the contributor's fix as it is (PR #45): `reu_wheld` in `c64_top.v` keeps the REU's clock enable high for the access that was
  in the turbo stage when the transfer started, until the stage lets it go (`st_park`) or loads another (`st_ld`).
- **D2:** its commit goes in unchanged (U43), merged into this branch; one commit of ours corrects its comment: the REU takes a write once
  per PHI2 high at the strobe `phi2_h`, not "on every clock of PHI2 high" (Alex, 2026-12-16: "Mach du das bitte"). The board figures in
  the comment are credited to issue #43. A comment does not move the key: the entry stays `c64u-2cb4558165227250`.

## 3. Checks

- **S1:** the bitstream of PR #45's commit, built by the builder in PR #45's run (attempt 5): `builder/order` success, the entry published.
- **S2:** the turbo bench with `reuexec` (the control with the command written twice: 128 of 128 counted; 1 MHz and three turbo speeds: no
  second transfer). It had not run in CI before (PR #45's run had no benches). Done 2026-12-16: branch run 49907640441 (dispatched with
  the benches), turbo PASS in 3,323 s of its 5,400 s on GitHub's runners (3600 s times 1.5); every other bench green. Kawari's run of the
  same (K13): PASS in 2,896 s.
- **S3:** the core and emulator lanes on the new bitstream: green in run 49907640441 (and in PR #45's run, attempt 5).
- **S4:** the board: the issue's program `reu_turbo.prg` (attached to issue #43) at `$D031` = `$8F` with the screen on: EXTRA 0 in case B.
  Open (Alex).

## 4. History

- **2026-12-17:** PR #47 merged (a273ee8, GitHub marks #45 merged); integration run 50053774483 green. S4 on the C64U with that
  commit's core (`0.4.3-dev+a273ee81`), REU 16 MB, Turbo Control = U64 Turbo Registers, `reu_turbo.prg` from PR #45's attachment (sha256
  `d3610e7b…` as the issue names; built from VIC-X 65a25ba with ca65 2.18 it is 1,261 bytes, another file): PASS, every count 0 (A 20,000
  fetches, B, C and D 60,000 each; B had 94 to 171). Issue #43 closed with the result and Alex's photo.
- **2026-12-16:** issue #43 read against the RTL; PR #45 opened by the contributor; its run failed twice on the builder (U31 §5, U43),
  then built the entry. Branch `u44-reu-turbo-double-start`: PR #45 merged unchanged, the comment corrected; run 49907640441 green with
  every bench (turbo 3,323 s).
