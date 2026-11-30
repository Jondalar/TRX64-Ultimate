#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# U26: tb_protopad.v on cores/icepi/c64_protopad.v, then three mutants of the module the bench must catch (negative controls):
#   swap   group 1 gives A where B belongs
#   keep   Keep high does not end native mode
#   latch  native mode puts the live buttons on the lines instead of the latched ones
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
src=$root/cores/icepi/c64_protopad.v
out=$here/build
mkdir -p "$out"

run() {   # $1 the module file, $2 the name
  iverilog -g2012 -o "$out/$2.vvp" "$here/tb_protopad.v" "$1"
  vvp -n "$out/$2.vvp" | tee "$out/$2.log" | grep -E "^(PASS|FAIL)" | tail -1
}

r=$(run "$src" good)
echo "good: $r"
[ "$r" = "PASS" ] || { grep FAIL "$out/good.log" | head -20; exit 1; }

sed 's/data = {lat\[1\],  lat\[0\], lat\[11\]}/data = {lat[0],  lat[1], lat[11]}/' "$src" > "$out/mut_swap.v"
sed 's/end else if (drive\[4\]) begin/end else if (1'"'"'b0) begin/' "$src" > "$out/mut_keep.v"
sed '/data = {/s/lat\[/w[/g' "$src" > "$out/mut_latch.v"
bad=0
for m in swap keep latch; do
  if cmp -s "$src" "$out/mut_$m.v"; then echo "mutant $m: the edit did not apply"; bad=1; continue; fi
  r=$(run "$out/mut_$m.v" "mut_$m")
  case "$r" in
  FAIL*) echo "mutant $m: caught (${r#FAIL } checks)" ;;   # ci/sims.sh reads any FAIL in the output as a failed bench
  *) echo "mutant $m: not caught ($r)"; bad=1 ;;
  esac
done
[ $bad = 0 ] || { echo "FAIL: a negative control was not caught"; exit 1; }
echo PASS
