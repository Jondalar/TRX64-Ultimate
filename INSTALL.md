# Installing TRX64 Ultimate

TRX64 Ultimate does not install on its own. It is the core `trx64u` of
[TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore): one file, `trx64u.cor`, which MultiCore's host
starts on the C64 Ultimate and the Ultimate 64 Elite II (Artix-7 XC7A50T; for boards with the XC7A100T the release has `trx64u_100T.cor`, not tested on a board yet). This repository builds no installer and no
update file: no `.cfw`, no `.ue2`, no updater.

Installing, updating and going back are MultiCore's, and its manual is the guide:
[TRX64U-MultiCore manual](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/00-index.md).

## First installation (a board on the original firmware)

MultiCore's installer, `trx64host_update_<version>.ue2` or `.cfw`, is started from the file browser of the original
firmware (Commodore's or Gideon's). It writes MultiCore's host to the flash and copies the cores, `trx64u.cor` among
them, to the stick or the card:
[chapter 2, Installation](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/02-installation.md).

## Starting TRX64 Ultimate

The boot menu of MultiCore's host lists the cores; TRX64 Ultimate is the C64 core `trx64u`:
[chapter 4, Boot menu](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/04-boot-menu.md),
[11.2, TRX64 (C64)](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/11-cores.md#112-trx64-c64),
the ROMs it needs: [chapter 12](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/12-roms.md).

## Updating

A board that runs MultiCore is updated with the `.txu` of a MultiCore release: F3 (File Browser), select the `.txu`,
press **U** and follow the screen:
[9.3, Update](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/09-update-restore-package.md#93-update-u).
A new `trx64u.cor` comes with MultiCore's release. A release of this repository holds the same bytes; MultiCore pins
them by SHA-256.

## Going back

Back to the original firmware with **R** on Commodore's or Gideon's `.cfw`/`.ue2`, and the other ways back:
[chapter 14, Recovery and the way back](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/14-recovery-and-way-back.md).

## Before MultiCore

Up to release 0.3.1 (2026-11) TRX64 Ultimate was a firmware of its own, installed with its own updater
(`trx64_update_<commit>_<date>.cfw` / `.ue2`, **Run Update** in Gideon's file browser). That line is no longer built
(U20 A5), and its update files are not supported. A board still on it goes back to the original firmware first (its
file browser → Commodore's or Gideon's `.cfw`/`.ue2` → **Run Update**, as the 0.3.1 guide said) and then installs
MultiCore as above.
