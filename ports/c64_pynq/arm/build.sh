#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the ARM side in ports/c64_pynq/build/sw: the first-stage boot loader
# (Xilinx's zynq_fsbl) and this folder's program, both against the board
# support package that xsdb generates from the hardware description of the
# last build.tcl run. Needs Vivado's bin (vivado, xsdb) and arm-none-eabi-gcc
# in PATH. Vivado alone has no processor driver for the Cortex-A9; it comes
# from Xilinx's embeddedsw at the tag of the same release.
#   ports/c64_pynq/arm/build.sh
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="$here/../build"; sw="$build/sw"
tag=xilinx_v2024.1
mkdir -p "$sw"

# 1. the hardware description. Vivado marks a block design below a Verilog top
#    as a reference, and xsdb then finds no handoff in it.
if [ ! -s "$sw/c64_pynq.xsa" ] || [ "$build/c64_pynq.bit" -nt "$sw/c64_pynq.xsa" ]; then
  vivado -mode batch -nojournal -nolog -notrace -source "$here/xsa.tcl" -tclargs "$build/prj/c64_pynq.xpr" "$sw/raw.xsa" > "$sw/xsa.log" 2>&1 || true
  [ -s "$sw/raw.xsa" ] || { echo "no hardware description, see $sw/xsa.log" >&2; exit 1; }
  python3 "$here/fix_xsa.py" "$sw/raw.xsa" "$sw/c64_pynq.xsa"
fi

# 2. the processor driver
if [ ! -d "$sw/embeddedsw/XilinxProcessorIPLib/drivers/cpu_cortexa9" ]; then
  git clone -q --depth 1 --branch "$tag" --filter=blob:none --sparse https://github.com/Xilinx/embeddedsw.git "$sw/embeddedsw"
  git -C "$sw/embeddedsw" sparse-checkout set XilinxProcessorIPLib/drivers/cpu_cortexa9
fi

# 3. boot loader with its support package, and an empty application for the linker script of a program in the DDR
if [ ! -s "$sw/fsbl/Makefile" ] || [ "$sw/c64_pynq.xsa" -nt "$sw/fsbl/Makefile" ]; then
  mkdir -p "$sw/old"; for d in fsbl empty; do [ ! -e "$sw/$d" ] || mv "$sw/$d" "$sw/old/$d.$(date +%s)"; done
  xsdb "$here/gen.tcl" "$sw/c64_pynq.xsa" "$sw" "$sw/embeddedsw" > "$sw/gen.log" 2>&1
  grep -q '^GEN OK zynq_fsbl' "$sw/gen.log" && grep -q '^GEN OK empty_application' "$sw/gen.log" || { echo "generation failed, see $sw/gen.log" >&2; exit 1; }
fi
make -C "$sw/fsbl" > "$sw/fsbl.log" 2>&1 || { echo "boot loader failed, see $sw/fsbl.log" >&2; exit 1; }

# 4. this folder's program
bsp="$sw/fsbl/zynq_fsbl_bsp/ps7_cortexa9_0"
flags=(-mcpu=cortex-a9 -mfpu=vfpv3 -mfloat-abi=hard -O2 -g -Wall -Wextra -ffunction-sections -fdata-sections)
arm-none-eabi-gcc "${flags[@]}" -I"$bsp/include" -o "$sw/c64_pynq.elf" "$here"/*.c \
  -L"$bsp/lib" -T"$sw/empty/lscript.ld" -specs="$sw/empty/Xilinx.spec" -Wl,-build-id=none -Wl,--gc-sections \
  -Wl,--start-group,-lxil,-lgcc,-lc,--end-group
# 5. the flash tool of scripts/qspi.tcl
arm-none-eabi-gcc "${flags[@]}" -I"$bsp/include" -o "$sw/qspi.elf" "$here"/qspi/*.c \
  -L"$bsp/lib" -T"$sw/empty/lscript.ld" -specs="$sw/empty/Xilinx.spec" -Wl,-build-id=none -Wl,--gc-sections \
  -Wl,--start-group,-lxil,-lgcc,-lc,--end-group
arm-none-eabi-size "$sw/fsbl/executable.elf" "$sw/c64_pynq.elf" "$sw/qspi.elf"
