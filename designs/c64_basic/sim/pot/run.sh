#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# U29: tb_pot.v on the POT path (trx_io.v, cores/trx_sid/rtl/pot_port.v, cores/trx_sid/rtl/trx_sid.v), then six mutants the bench
# must catch (negative controls):
#   strobe   trx_sid's POT counter steps on phi2_n itself (as before U29): the generator's values arrive one too high
#   phase    trx_sid exports the count phase as the discharge
#   ports    pot_port takes port 2's comparator for port 1's POT X and the other way round
#   cross    pot_port reads port 1 crossed as Y1 X1 (U29 D8, reversed by D9): the board's PADDLE_CMP[0] is port 1's X
#   pins     pot_pins drives the count phase's bits in the discharge and the other way round
#   regs     trx_io writes POT_X1 into POT_Y1 and the other way round
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
sid=$root/cores/trx_sid/rtl/trx_sid.v
pot=$root/cores/trx_sid/rtl/pot_port.v
tio=$root/designs/c64_basic/trx_io.v
out=$here/build
mkdir -p "$out"

run() {   # $1 trx_sid.v, $2 pot_port.v, $3 trx_io.v, $4 the name
  nice -n 15 iverilog -g2012 -o "$out/$4.vvp" -s tb_pot "$here/tb_pot.v" "$here/engine_stub.v" "$1" "$2" "$3"
  nice -n 15 vvp -n "$out/$4.vvp" | tee "$out/$4.log" | grep -E "^(PASS|FAIL)" | tail -1
}

r=$(run "$sid" "$pot" "$tio" good)
grep -E "^POT_PINS|checks$" "$out/good.log" || true
echo "good: $r"
[ "$r" = "PASS" ] || { grep -E "FAIL|want" "$out/good.log" | head -20; exit 1; }

sed 's/    if (pot_stb) begin/    if (phi2_n) begin/' "$sid" > "$out/mut_strobe.v"
sed 's/^assign pot_dis = !pc\[8\];/assign pot_dis = pc[8];/' "$sid" > "$out/mut_phase.v"
sed 's/(sel1 \&\& (mode_s ? gx : cmp\[0\])) || (sel2 \&\& cmp\[2\])/(sel1 \&\& (mode_s ? gx : cmp[2])) || (sel2 \&\& cmp[0])/' "$pot" > "$out/mut_ports.v"
sed -e 's/mode_s ? gx : cmp\[0\]/mode_s ? gx : cmp[1]/' -e 's/mode_s ? gy : cmp\[1\]/mode_s ? gy : cmp[0]/' "$pot" > "$out/mut_cross.v"
sed 's/<= d_s\[1\] ? pins\[3:0\] : pins\[7:4\]/<= d_s[1] ? pins[7:4] : pins[3:0]/' "$pot" > "$out/mut_pins.v"
sed -e 's/12.h052: pot_x1 /12'"'"'h052: pot_y1 /' -e 's/12.h053: pot_y1 /12'"'"'h053: pot_x1 /' "$tio" > "$out/mut_regs.v"
bad=0
for m in strobe phase ports cross pins regs; do
  case $m in
  strobe|phase) s=$out/mut_$m.v; p=$pot; i=$tio; orig=$sid ;;
  ports|cross|pins) s=$sid; p=$out/mut_$m.v; i=$tio; orig=$pot ;;
  regs)         s=$sid; p=$pot; i=$out/mut_$m.v; orig=$tio ;;
  esac
  if cmp -s "$orig" "$out/mut_$m.v"; then echo "mutant $m: the edit did not apply"; bad=1; continue; fi
  r=$(run "$s" "$p" "$i" "mut_$m")
  case "$r" in
  FAIL*) echo "mutant $m: caught (${r#FAIL })" ;;   # ci/sims.sh reads any FAIL in the output as a failed bench
  *) echo "mutant $m: not caught ($r)"; bad=1 ;;
  esac
done
[ $bad = 0 ] || { echo "a negative control was not caught"; exit 1; }
echo PASS
