# 2. File browser

> **Old state, no longer built.** This manual describes release 0.3.1, the stand-alone firmware with Gideon's
> application, installed with its own updater. TRX64 Ultimate now runs only as the core `trx64u` of
> [TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore): its menu is MultiCore's
> ([manual, 11.2](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/11-cores.md#112-trx64-c64)),
> installing and updating are MultiCore's ([INSTALL.md](../../INSTALL.md)).

![File browser, Commodore look](img/file-browser-commodore.png)

## Drives

| Entry | What it is |
|---|---|
| SD | The SD card |
| Usb0, Usb1, ... | USB sticks, one entry per partition |
| Flash | The internal flash disk: settings files, installed apps (`/Flash/apps`), the registry (`/Flash/config`), cartridges copied to flash. Not mounted in safe mode |
| Temp | A RAM disk; empty after power-off |
| Ftp | Saved FTP servers; their files appear like a drive |
| Net0, WiFi | Network interfaces with their address and link state (information only) |

The bottom line shows the current path.

## What every file and folder offers

RETURN opens the context menu. Every entry has, after its type's own entries:

| Entry | When | Effect |
|---|---|---|
| Enter | folders | Opens the folder |
| View / Hex View | files up to 256 KB | Text or hex viewer |
| Copy to... | | Pick a target folder; asks before overwriting |
| Move to... | writable drive | Pick a target folder |
| Rename | writable drive | Asks for the new name |
| Delete | writable drive | Asks, then deletes (folders with their content) |
| Run with App | a program `/Flash/apps/<EXT>.prg` exists for the extension | Loads the file into REU memory and starts that program |

Entries added by installed apps follow at the end ([8. Apps](08-apps.md)).

## Per file type

**Disk images (.d64, .g64, .d71, .g71, .d81)**

![Context menu of a D64](img/context-d64.png)

| Entry | Effect |
|---|---|
| Mount Disk | Puts the disk into drive A; the next disk of a set is found in the same folder |
| Run Disk | Mounts it and runs `LOAD"*",8,1` and RUN |
| Mount Disk Read Only | The C64 cannot write to it |
| Mount Disk Unlinked | Writes stay in memory and do not go back to the file |
| Load into MP3 Drv A..D | Only when that REU RAM drive is set up for this image type |

The Commodore look shows Run Disk first. Disk images open like folders (cursor right) and list
their files; a program inside offers **Mount & Run** (mount, then load over DMA and run) and
**Real Run** (mount, then a real `LOAD` over the serial bus and run).

Drive A is a 1541, a 1571 or a 1581 (Drive model, [4.](04-settings.md)): under Auto a `.d71` or
`.g71` makes it a 1571, a `.d81` a 1581. Each needs its drive ROM. `.g64` and `.g71` offer no
read-only mount and do not open like a folder; a `.d81` has no unlinked mount. A `.dnp` is for the
GEOS RAM drives only (Load into MP3 Drv).

**Programs (.prg, .p00)**

![Context menu of a PRG](img/context-prg.png)

| Entry | Effect |
|---|---|
| Run | Loads the program into memory over DMA and runs it |
| Load | Loads it, does not run it |
| DMA | Writes the bytes into memory; the menu stays open |

A `.cfg` file with the same name next to a program, disk or cartridge is loaded first, so a
program can bring its own settings.

**Cartridge images (.crt)**

![Context menu of a CRT](img/context-crt.png)

| Entry | Effect |
|---|---|
| Run Cart | Loads the image and starts it (a changed previous cartridge is saved first if set so, [5.](05-cartridges.md)) |
| Copy to Flash | Copies the file to the flash disk and makes it the startup cartridge |
| Write to Cartridge | (`trex_crt` app) writes the image to a real flash cartridge in the port |

**Others**

| Type | Entries |
|---|---|
| .sid, .mus, .str | Play Main Tune, Show Info, Play Song n (one per subtune) |
| .mod | Play MOD (through Ultimate Audio); Preload on Startup |
| .reu | Load into REU (refused while a cartridge image occupies the REU memory); Preload on Startup |
| .t64 | Opens like a folder |
| .bin, .rom, .64c | Set as Char ROM (4 KB); Set as Kernal ROM, Set as Basic ROM, Load Kernal (8 KB); Load Drive ROM, Set as 1541 ROM (16/32 KB); Set as 1571 ROM, Set as 1581 ROM (32 KB, .rom) |
| .cfg | Load Settings |
| .vpl | Apply Palette, Set as Default |
| .c64re, .c64rering | Load State: puts the machine back at that moment, with its medium ([7.](07-timewarp.md)) |
| .trxring | Load Ring: the whole timeline back, so it can be rewound again ([7.](07-timewarp.md)) |
| .u2a | Run App ([8.](08-apps.md)) |
| .cfw, .ue2 | Run as Softboot (`softboot` app) |
| .zip | Unzip to folder, Unzip here, Extract one file (`unzip` app) |
| .tap | Nothing: there is no tape port on this bitstream |

![Context menu of an update file](img/context-cfw.png)
![Context menu of a ZIP](img/context-zip.png)
