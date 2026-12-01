#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# U23: av_out.v (tb_av_out.v) in each System Mode: sync widths and period, RGB and Y/C levels, burst, composite, the halt.
set -e
here=$(cd "$(dirname "$0")" && pwd)
d=$(cd "$here/../.." && pwd)
out=$here/build
mkdir -p "$out"
iverilog -g2012 -o "$out/tb.vvp" "$d/sim/tb_av_out.v" "$d/av_out.v" "$d/pal_ram.v"
fail=0
for vm in 0 1 2 3; do
  vvp -n "$out/tb.vvp" +vm=$vm > "$out/vm$vm.log" 2>&1 || true
  grep -h "^vm \|^FAIL" "$out/vm$vm.log"
  grep -q "^PASS av_out vm $vm" "$out/vm$vm.log" || fail=1
done
[ $fail = 0 ] || { echo "FAIL avout"; exit 1; }
echo "PASS avout (PAL, NTSC, PAL-60, NTSC-50: sync, RGB, Y/C, burst, composite, halt)"
