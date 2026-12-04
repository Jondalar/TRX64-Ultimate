#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# tb_hdmi_iec.v on hdmi_enc/packet_picker.sv (the encoder c64_basic builds, build.tcl), then a mutant the bench must catch (negative control):
#   old   the frame counter wraps on the old value (as before, MultiCore T275): 196-frame blocks, two B flags four frames apart
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
enc=$root/designs/c64_basic/hdmi_enc
vnd=$root/cores/icepi/hdmi
pp=$enc/packet_picker.sv
out=$here/build
mkdir -p "$out"

run() {   # $1 packet_picker.sv, $2 the name
  nice -n 15 iverilog -g2012 -o "$out/$2.vvp" -s tb_hdmi_iec "$here/tb_hdmi_iec.v" "$1" "$enc/audio_clock_regeneration_packet.sv" \
    "$enc/auxiliary_video_information_info_frame.sv" "$vnd/audio_sample_packet.sv" "$vnd/audio_info_frame.sv" \
    "$vnd/source_product_description_info_frame.sv" 2> "$out/$2.iv.log" || { cat "$out/$2.iv.log" >&2; return 1; }   # iverilog's "sorry" notes
  nice -n 15 vvp -n "$out/$2.vvp" | tee "$out/$2.log" | grep -E "^(PASS|FAIL)" | tail -1
}

r=$(run "$pp" good)
grep -E "sample packets" "$out/good.log" || true
echo "good: $r"
[ "$r" = "PASS" ] || { grep FAIL "$out/good.log" | head -20; exit 1; }

python3 -I - "$pp" "$out/mut_old.v" <<'PY'
import sys
s = open(sys.argv[1]).read()
new = """        if (frame_counter >= 8'd188)
            frame_counter <= frame_counter - 8'd188;
        else
            frame_counter <= frame_counter + 8'd4;
"""
old = """        frame_counter <= frame_counter + 8'd4;
        if (frame_counter >= 8'd192)
            frame_counter <= frame_counter - 8'd192;
"""
open(sys.argv[2], "w").write(s.replace(new, old))
PY
bad=0
for m in old; do
  if cmp -s "$pp" "$out/mut_$m.v"; then echo "mutant $m: the edit did not apply"; bad=1; continue; fi
  r=$(run "$out/mut_$m.v" "mut_$m")
  case "$r" in
  FAIL*) echo "mutant $m: caught (${r#FAIL } checks)" ;;   # ci/sims.sh reads any FAIL in the output as a failed bench
  *) echo "mutant $m: not caught ($r)"; bad=1 ;;
  esac
done
[ $bad = 0 ] || { echo "FAIL: a negative control was not caught"; exit 1; }
echo PASS
