# Gap audit: what TRX64U leaves out of Gideon's Ultimate

> [!CAUTION]
> # ⛔ DISCLAIMER: THIS IS NOT A TO-DO LIST
>
> **The features this audit lists as missing are left out of TRX64U on purpose. They will NOT be built into TRX64U.
> Please do not open pull requests that add them here.**
>
> **Why the list exists.** It was made to decide what to leave out, so that the bitstream fits into the chip. A gap in it is a
> decision, not an oversight.
>
> **What TRX64U is.** It is an enhanced C64 runtime: the baseline for debugging and reverse engineering. It is not meant to compete with
> Gideon's original firmware or to match it feature by feature. For other needs there is
> [TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore), which runs other cores beside this one.
>
> **Where such features are welcome:**
>
> - **The sister core [TRX64-Ultimate-Kawari](https://github.com/Jondalar/TRX64-Ultimate-Kawari)** (TRX64UK, with the Kawari VIC-II): you are
>   invited to work on it with us.
> - **Your own fork of TRX64U**, with or without Kawari, for example a version that aims for compatibility with Gideon's original bitstream
>   and application. We can add its maintainer to the trusted repositories later, and the core to the MultiCore registry.
>
> **How to read the table.** It lists only what is missing. What has been built since the audit is no longer in it. (Alex, 2026-12-23)

## What TRX64U does not have

Audit of 2026-10-04 (every register, pin and capability bit Gideon's application drives, against `designs/c64_basic`), brought up to date
from the code on 2026-12-23.

| ID | Feature | What is missing in TRX64U |
|----|---------|---------------------------|
| G03 | Some cartridge types, GeoRAM | No Final Cartridge I and III, Super Snapshot 5, KCS Power, Atomic / Nordic Power, Epyx Fastload, Westermann, COMAL 80, EXOS, Pagefox, Kingsoft Business Basic, Blackbox V3/V4/V8/V9, Super Games, Zaxxon, GeoRAM. The supported types are in `tools/cart_descriptors/` |
| G07 | Serial bus routing | No Serial Bus Mode (always all connected), no parallel cable, no burst mode |
| G08 | User port | No user port pins: no RS-232 or modem interfaces, printer cables, MIDI |
| G10 | DVI output | The output is always HDMI, never plain DVI |
| G12 | Drive and tape sound | No motor and head sounds; the mixer sources Drive 1/2 and Tape Read/Write do nothing |
| G13 | ACIA / modem | No SwiftLink or Turbo232, no modem emulation |
| G15 | Debug and IEC network streams | Only video and audio are streamed; the TRX ring and monitor take the place of the bus streams |
| G16 | LED strip driven by the C64 | Writes to $D200-$D2FF do not reach the LEDs |
| G18 | Some interrupts to the application | None for monitor hot plug, UNLOCK, GURU |
| G19 | Some board pins | No S/PDIF, no `WIFI_BOOT` / `WIFI_DIS`, SRQ of the serial bus not read, no `RMII_IRQn`, `RMII_RX_ER`, `BOARD_REVn` |
| G21 | IEC processor | No SoftIEC drive, no printer emulation, no UltiCopy, no SoftIEC target of the UCI |
| T47 | Joystick extras | No WASD as a joystick, no port swap |
| T56 | Drive B | One drive only. Drive A as a 1571 or 1581 is **not** a left-out feature: it is planned (TODO T56) |
| T58 | Tape port | No Datasette, no tapecart |

A G number that is not in the table (G01, G02, G04, G05, G06, G09, G11, G14, G17) is built, or was a summary (G20). The full audit of
2026-10-04 is in this file's git history.
