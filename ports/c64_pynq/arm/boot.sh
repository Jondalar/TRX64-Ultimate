#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# BOOT.BIN for the board's QSPI flash: boot loader, bitstream, the ARM program
# and the Ultimate application, which the boot loader puts at 0x30000 of the
# RISC-V's memory.     ports/c64_pynq/arm/boot.sh <ultimate.bin>
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="$(cd "$here/../build" && pwd)"
app="$(realpath "$1")"
cat > "$build/sw/boot.bif" <<BIF
c64_pynq: {
  [bootloader] $build/sw/fsbl/executable.elf
  $build/c64_pynq.bit
  $build/sw/c64_pynq.elf
  [load = 0x10030000] $app
}
BIF
bootgen -arch zynq -image "$build/sw/boot.bif" -w on -o "$build/BOOT.BIN"
ls -l "$build/BOOT.BIN"
