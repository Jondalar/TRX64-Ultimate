# c64_pynq: TRX64 Ultimate on the PYNQ-Z2

Goal: the C64 core with the 1541 drive of `designs/c64_basic`, with the Ultimate application
running next to it, on a PYNQ-Z2 (XC7Z020) instead of the C64 Ultimate board.

## How the board differs

| C64 Ultimate | PYNQ-Z2 | Here |
|---|---|---|
| 128 MB DDR2 on the FPGA | no memory on the PL; 512 MB DDR3 on the PS | 128 MB of the PS DDR through `S_AXI_HP0` (`ui2axi.v` behind c64_basic's `mig_arb`) |
| app loaded from the SPI flash | no flash on the PL | the ARM side puts the application into the memory and writes the boot ROM's magic (`pynq_mgmt.v`) |
| console UART on a header | USB serial belongs to the PS | a FIFO read through `pynq_mgmt.v`; also 115200 8N1 on PMODA pin 1 (out), pin 2 (in) |
| HDMI through GTP transceivers, clock synthesizers | TMDS pairs on the PL, one 125 MHz oscillator | stage B |
| ESP32 WiFi module on a UART | none | an ESP32 board with Gideon's module firmware on PMODB (wiring below); joins a network, REST answers over WiFi |
| configuration flash (W25Q128) on the FPGA | none on the PL; an SD card slot on the PS | the application's flash window goes to the ARM side (`make_sys.py`, `pynq_mgmt.v`), which answers as that chip and keeps its content on the SD card (`arm/flash.c`, `arm/card.c`) |
| Ethernet PHY (RMII) on the FPGA | a gigabit PHY on the PS's MAC | the application's MAC stays; `pynq_eth.v` takes the place of the RMII transceiver and of the PHY on the MDIO lines, the ARM side passes the frames to and from the PS's MAC (`arm/eth.c`) |
| USB on the FPGA | one host port on the PS | open |
| C64 keyboard | none | an original C64 keyboard on the Arduino header, scanned by `c64_matrix_kbd.v` (wiring below); the ARM side's key registers stay |
| joysticks, expansion port, IEC port | none | open |

## Stages

- **A: the application side.** Gideon's RISC-V with `ultimate_sys.vhd` unchanged at 100 MHz (FCLK0), its
  memory in the PS DDR, the C64 side answered by stubs (`docs/ultimate-app-hw-spec.md` 6.1). Capability
  word `0x25640202` (c64_basic's without USB).
  Passed on the board: the unmodified U64-II application of Gideon's repository (commits `a01c04e8`, 3.15, and `a2f09a6a`, 3.16)
  runs through its init functions into the main loop; no error on the memory port.
- **B: the C64.** `c64_core` (icepi), the serial bus to drive A, DMA and ROM load, cartridge and REU
  ports of `mig_arb`, picture and sound on HDMI.
  On the board (22-Dec-2026): the application starts the C64 with its built-in KERNAL (welcome text on
  the C64's screen); with the three original ROMs written by `scripts/c64.tcl roms` the C64 comes up to
  `READY.`, and a key pressed through the matrix registers (`c64.tcl key 1 2`) appears as `A`.
  On HDMI (23-Dec-2026): picture and sound in the System Modes PAL (576p50; a game with its music and
  samples) and NTSC (640x480 at 60 Hz). The pixel clock's MMCM is set for the mode's family through its
  DRP (`pynq_pix_drp.v`; the words come from `scripts/pix_drp_gen.v`).
  DMA load (23-Dec-2026): a program sent to the REST interface's `run_prg` starts. Gideon's application
  writes no cartridge descriptor; `pynq_cart_desc.v` takes the one of `tools/gen_cart_descriptors.py`
  for the application's cartridge type.
  Drive A's sound (23-Dec-2026) is in the HDMI sound as the application's mixer source Drive 1
  (`pynq_drive_audio.v`), heard while a game loaded.
  Drive A on the serial bus (23-Dec-2026): a D64 mounted through the REST interface, its directory loaded
  and listed on the C64. The drive needs its ROM as `/Flash/roms/1541.rom`.
  REU (23-Dec-2026, set to 16 MB): a BASIC program stashes one byte each into banks $00, $01, $1F, $7F and
  $FF and fetches all five back unchanged, and a block of 256 bytes comes back from bank $02 as written.
- **C: the outside world.** Storage for disk images, network, keyboard.

## Build and start

    vivado -mode batch -nojournal -nolog -source ports/c64_pynq/build.tcl
    xsdb ports/c64_pynq/scripts/start.tcl <ultimate.bin> [seconds]

The build (Vivado 2024.1) leaves `build/c64_pynq.bit` and `build/ps7_init.tcl`.
`start.tcl` needs no Linux and no SD card on the board: it resets the PS over JTAG, loads the bitstream,
runs `ps7_init`, writes `ultimate.bin` (flat binary for 0x30000) to the DDR, releases the RISC-V and prints
its console for the given seconds. `xsdb .../start.tcl - 10` only prints the console of a running system.

Stage B: 26,776 LUTs (50 %), 63.5 block RAM tiles (45 %); timing met (worst setup slack 0.071 ns). `c64_core` is synthesized out of context and cached, which takes 8.5 of the build's 23 minutes
the first time. `vivado` and `xsdb` are in `/tools/Xilinx/Vivado/2024.1/bin`.

    xsdb ports/c64_pynq/scripts/c64.tcl roms <kernal> <basic> <chargen>
    xsdb ports/c64_pynq/scripts/c64.tcl screen

## An original C64 keyboard

The keyboard's 20-pin connector, wire by wire (3.3 V on all lines, the FPGA's pull-ups; pin 2 is the
key, pin 4 (5 V) stays open):

| Keyboard pin | Line | Board |
|---|---|---|
| 1 | ground | GND |
| 3 | RESTORE | Raspberry Pi header pin 8 (GPIO14) |
| 12, 11, 10, 5, 8, 7, 6, 9 | rows, CIA 1 port B bits 0 to 7 | Arduino D0 to D7 |
| 13, 19, 18, 17, 16 | columns, CIA 1 port A bits 0 to 4 | Arduino D8, D9, D11, D12, D13 |
| 15, 14, 20 | columns, port A bits 5, 6, 7 | Arduino D10, SCL, SDA |

The Arduino header's A0 to A5 are not used: the board's dividers for the analog inputs load them to
ground (TUL schematic, sheet 4). Without a keyboard no key reads as pressed. Not yet tried with a keyboard.

## The WiFi module

An ESP32 board with the module firmware of Gideon's repository on PMODB (3.3 V). The lines cross: what
the FPGA sends goes to the module's receiver.

| PMODB pin | FPGA line | ESP32 with `software/wifi/raw_u64` | ESP32-S3 with `software/u64ctrl` |
|---|---|---|---|
| 1 | `WIFI_TXD` (out) | GPIO3 (RX) | GPIO44 (RX) |
| 2 | `WIFI_RXD` (in) | GPIO1 (TX) | GPIO43 (TX) |
| 3 | `WIFI_RTS` (out) | GPIO35 (CTS) | GPIO16 (CTS) |
| 4 | `WIFI_CTS` (in) | GPIO32 (RTS) | GPIO15 (RTS) |
| 5 | ground | GND | GND |
| 7 | `WIFI_EN` (pulled low or released) | EN | EN (RST) |
| 8 | `WIFI_IO0` (pulled low or released) | GPIO0 | GPIO0 |

Pins 7 and 8 let the application reset the module and put it into its download mode, which it does when
it looks for the module and when it writes the module's firmware; `make_sys.py` brings the two lines out of
`ultimate_sys.vhd`, where c64_basic leaves them open. The module is powered from its own USB socket; PMODB
pin 6 (3.3 V) stays open then. The GPIO numbers are those of the firmware's `main/pinout.h`.

The firmware needs two changes for this port, both in `esp32/raw_u64.patch` (apply it in Gideon's
repository, then build `software/wifi/raw_u64` with ESP-IDF 5.3.1):

- The U64-II application talks to the module at 5 Mbit/s (`software/io/wifi/wifi_cmd.cc`), while `raw_u64`
  starts at 6,666,667 bit/s; without the change the application gets no reply.
- Once the module is identified, the application asks it for the board voltages of an Ultimate 64 Elite II
  and shows `Low input voltage.` below 8.5 V. The module has no such sensing here, so it reports the nominal
  values (12 V, 5 V, 3.3 V, 1.8 V, 1.0 V).

A 30-pin ESP32 DevKit has no GPIO0 pin, pin 8 stays open there; the firmware is then written over the
board's USB socket with the wire to RX0 taken off and BOOT held, and BOOT released before the reset at the
end. Tried on 23-Dec-2026 with an ESP32-D0WDQ6 DevKit: the console shows
`Identify: ESP32 WiFi Bridge V1.5`, the module joins a network from the menu and the board answers ping and
the REST interface on its WiFi address.

## The ARM side

Nothing runs on the ARM cores but the program in `arm/`, without an operating system. It starts the
RISC-V (what `scripts/start.tcl` does over JTAG) and passes the application's console to the PS UART,
which is the board's USB serial port (115200 baud).

    ports/c64_pynq/arm/build.sh                  # boot loader and program, into build/sw
    ports/c64_pynq/arm/boot.sh <ultimate.bin>    # build/BOOT.BIN
    xsdb ports/c64_pynq/scripts/arm.tcl <ultimate.bin>

`build.sh` needs `arm-none-eabi-gcc` beside Vivado; Vitis is not needed. It takes the hardware
description from the project of the last bitstream build, lets `xsdb` generate Xilinx's first-stage boot
loader and the board support package from it, and fetches the one driver Vivado does not ship (the
Cortex-A9's) from Xilinx's embeddedsw at the release's tag. `boot.sh` puts boot loader, bitstream,
program and the Ultimate application into one `BOOT.BIN` for the board's QSPI flash; the boot loader
places the application at 0x30000 of the RISC-V's memory. `scripts/arm.tcl` starts the same parts over
JTAG.

The board's QSPI flash is read and written over JTAG, with a second small ARM program (`arm/qspi`):

    xsdb ports/c64_pynq/scripts/qspi.tcl id
    xsdb ports/c64_pynq/scripts/qspi.tcl read  <file>          # all 16 MB, for a backup
    xsdb ports/c64_pynq/scripts/qspi.tcl write build/BOOT.BIN  # erases, writes, reads back and compares

With `BOOT.BIN` in the flash and the boot jumper on QSPI the board starts by itself.

### The application's flash on the SD card

The application keeps its settings and its flash drive (ROMs, cartridges, the web pages) in a 16 MB SPI
flash. Here every access of its flash window waits in `pynq_mgmt.v` until the ARM program has answered
it; `arm/flash.c` behaves as Gideon's SPI block with a W25Q128 behind it, on a 16 MB image in the DDR.
`arm/card.c` reads that image from the SD card at the start and writes changed 4 KB blocks back once the
application has left the flash alone for a quarter of a second.

The card holds nothing else and has no file system of its own: block 0 names it, the image starts at
block 2048. A card without the name is never written; without a card, or with another one, the
application gets an empty flash that forgets at power-off. The content for a new card:

    ports/c64_pynq/scripts/sdimage.py card.img [flash.bin]

Write `card.img` to the card from its first block on. With `CTRL` bit 1 clear (`scripts/start.tcl`) no
program is asked and the flash window reads as an empty chip at once.

### Ethernet

The application keeps its own MAC and network stack. Where c64_basic has the RMII transceiver, `pynq_eth.v`
holds a frame the application sends until the ARM program has fetched it, and plays a frame the ARM
program brings to the MAC as the transceiver would. `arm/eth.c` moves the frames to and from the PS's
MAC (GEM0, every frame taken, polled, no interrupts); the application's MAC does the filtering. On its
MDIO lines the application meets a PHY in `pynq_eth.v` with the identifier its driver looks for and one
live bit: the link, which `arm/eth.c` copies from the board's PHY four times a second. So the
application's network comes up when a cable with a partner is plugged in, and goes down when it is
pulled. Speed and duplex follow what the board's PHY has negotiated.

Tried over JTAG: the application runs into its main loop, its console on the serial port; the QSPI flash
answers (S25FL128S) and reads the same twice; without a card the application finds its flash, formats
its flash drive and writes its settings into the image; without a cable the application finds its PHY and
sees no link; with the PS's MAC looping back (`eth_selftest` in `arm/eth.c`) it sees the link, and every
frame it sends comes back to it with a good checksum. With a cable (23-Dec-2026): the application gets its address from the DHCP server, answers 300 of 300
pings of 1400 bytes (25 ms on average: the ARM program polls) and serves its REST interface, FTP and Telnet.
With a card (23-Dec-2026): the settings saved by the application and the ROM files on its flash drive
are there again after a restart.
From the flash (23-Dec-2026): with `BOOT.BIN` written by `scripts/qspi.tcl` and the boot jumper on QSPI the
board starts by itself after power-on and after a reset; the card is read, the picture and the drive sound
are there, and without a network cable the module brings the board into the WiFi network on its own.
`scripts/arm.tcl` and `scripts/qspi.tcl` work with the jumper on QSPI as well: they stop the processor right
after the reset, before the boot loader from the flash gets in their way.

## The bitstream as a release

    ports/c64_pynq/ci/key.sh
    ports/c64_pynq/ci/publish.sh <owner/repository> [board-report.txt]

`key.sh` prints the entry name of the tree, `pynq-<key>`: a hash over the files the build reads.
`publish.sh` puts `build/c64_pynq.bit` with `ps7_init.tcl`, the reports and checksums into a
pre-release of that name; `.github/workflows/pynq.yml` then finds it for every commit with that key
and checks the timing recorded there. The order for a new state: build, try on the board, commit,
publish, push.

## Memory map on the ARM side

- `0x43C0_0000`: `pynq_mgmt.v` (registers in its header).
- `RAM_BASE` (reset `0x1000_0000`) + the C64U's DDR2 byte address: the application's 64 MB from 0,
  REU at 16 MB, and so on as in `docs/ultimate-app-hw-spec.md` 3a.

## Open decisions

- Which application in the end: Gideon's U64-II application, or TRX64's own (`software/trx64u`, built
  against the MultiCore SDK).
- USB: the PS has the board's one host port; Gideon's USB block wants a PHY on the PL.

Decided: no operating system on the PS, only the program in `arm/`; storage and Ethernet go through it.
