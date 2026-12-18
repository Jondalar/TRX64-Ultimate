# 10. Differences to the stock firmware

> **Old state, no longer built.** This manual describes release 0.3.1, the stand-alone firmware with Gideon's
> application, installed with its own updater. TRX64 Ultimate now runs only as the core `trx64u` of
> [TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore): its menu is MultiCore's
> ([manual, 11.2](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/11-cores.md#112-trx64-c64)),
> installing and updating are MultiCore's ([INSTALL.md](../../INSTALL.md)).

The application is Gideon Zweijtzer's Ultimate application 3.15, modified, on our own bitstream.
It reports itself as version 0.3.1, ours and not his ([ADR-0059](../adr/0059-t135-installer-and-our-own-application-version.md)).
These parts of the stock firmware are not here.

## Not available

| Function | What you see |
|---|---|
| Drive B, 1571, 1581 | No drive B entries; `.d71`/`.d81`/`.dnp` cannot be mounted; BUILT-IN DRIVE B opens nothing |
| Tape port (Datasette, tapecart) | No tape entries; `.tap` has no menu |
| Software IEC drive, printer emulation, UltiCopy | No such pages or entries; PRINTERS opens nothing |
| Modem (SwiftLink/ACIA) | MODEMS opens nothing |
| Built-in Machine Code Monitor | Replaced by the monitor in the firmware ([6.](06-monitor.md)); C= O opens it |
| UltiSID filter tables | Replaced by the reSID8 engines and their curves |
| Analog video out, DVI, PC 1024 x 768 and 1280 x 1024 | No analog output; HDMI only; the two PC modes give 800 x 600 (576p at 50 Hz) |
| LED strip and keyboard light effects | The settings stay; only SHIFT LOCK lights |
| Drive and tape sound | The mixer items stay without effect |
| Debug and IEC streams | Only the video and audio streams |
| Serial bus mode, parallel cable, burst patch | The settings stay without effect |
| User port | No user port |
| Real-time clock | The time comes from the network at start |
| Pause/Resume, bus measurement, developer pokes | Not in the menu |

## Settings without effect

Analog Video Mode, Digital Video Mode, Vol/Pan Drive and Tape, Case Lights,
Keyboard Lights, Bus Operation Mode, Burst Mode Patch, Parallel Cable to Drive A, Serial Bus Mode,
Stream Debug to, Debug Stream Mode, Ulticopy Uses disk name, Joystick Input (Swapped and the WASD values) and C= J,
Paddle Override, the 1351 mouse in Mouse Mode, RAM Expansion Unit = GeoRAM Mode, the Speaker Mixer volumes except
reSID8 1 and Socket 1.

Settings with values that have no effect: reSID8 1 / 2 Address $DE00-$DFE0; System Mode PAL-60/L and NTSC-50/L
(they run as PAL-60 and NTSC-50); Bus Sharing - ROMs Both (acts as Internal), Bus Sharing - Interrupts External
(the same as Both).

## Only here

The monitor `trxmon`, part of the firmware, with the C64RE connection, Timewarp, reSID8 (up to 8 SIDs), the turbo up to
64 MHz, writing changed cartridge images back to their files, the cartridge tool for real
cartridges, the Freeze menu over the still picture, and HDMI Picture Scale (Integer, Fit, Fill).
