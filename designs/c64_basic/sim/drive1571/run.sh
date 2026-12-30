#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# T56: drive A's mm_drive (designs/c64_basic/mm_drive/) as a 1571. tb_drive1571.vhd runs a test program on the drive's 6502 and checks the drive type register,
# the side line, the 2 MHz mode and the fast serial burst out and in (from trx64-mc/c128 cores/c128/sim/run_drive1571.sh). Run from the repository root; needs
# ghdl (the sim image) and python3.
set -e
root=$(pwd)
out=${TMPDIR:-/tmp}/trx64_drive1571
mkdir -p "$out"
d=$root/designs/c64_basic/mm_drive
k=$root/designs/c64_basic
names="io_bus_pkg io_bus_splitter c1541_timing pkg_6502_defs pkg_6502_decode proc_control bit_cpx_cpy shifter alu implied data_oper proc_registers proc_interrupt proc_core cpu6502 via6522 cia_pkg cia_timer tl_string_util_pkg cia_registers sync_fifo stepper mem_bus_pkg wd177x noise_generator floppy_stream pseudo_dpram_8x32 pseudo_dpram_8x32_x7 endianness_pkg floppy_param_mem floppy_mem floppy floppy_sound c1541_pkg mem_bus_arbiter_pri mem_to_mem32"
files=""
for n in $names; do                             # the drive's folder, the design's own files, then vendor/gideon
  if [ -f "$d/$n.vhd" ]; then x="$d/$n.vhd"; elif [ -f "$k/$n.vhd" ]; then x="$k/$n.vhd"; else x=$(find "$root/vendor/gideon/fpga" "$root/vendor/gideon/target/simulation" -name "$n.vhd" | head -1); fi
  [ -n "$x" ] || { echo "no $n.vhd"; exit 1; }
  files="$files $x"
done
files="$files $d/mm_drive_cpu.vhd $d/drive_registers.vhd $d/mm_drive.vhd"
python3 "$root/designs/c64_basic/sim/drive1571/mk_rom1571.py" "$out/rom1571.hex"
cd "$out"
rm -f work-obj*.cf
ghdl -a --std=93c -fsynopsys -fexplicit -frelaxed-rules -Wno-hide --work=work $files "$root/designs/c64_basic/sim/drive1571/tb_drive1571.vhd" > ghdl.log 2>&1 || { cat ghdl.log; exit 1; }
ghdl -e --std=93c -fsynopsys -fexplicit -frelaxed-rules -Wno-hide tb_drive1571 >> ghdl.log 2>&1 || { cat ghdl.log; exit 1; }
ghdl -r --std=93c -fsynopsys -fexplicit -frelaxed-rules -Wno-hide tb_drive1571 --stop-time=40ms 2>&1 | tee log | grep -E "ok |FAIL|PASS|delay loop" || true
grep -q "PASS tb_drive1571" log || { grep -v "metavalue" log | tail -30; echo "bench failed"; exit 1; }
echo "PASS run_drive1571"
