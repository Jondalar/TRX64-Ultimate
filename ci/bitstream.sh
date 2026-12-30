#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Vivado builds of one FPGA part, in vivado-env:2024.1. The C64 Ultimate and the Ultimate 64 Elite II exist with two parts (U54):
#
#   ci/bitstream.sh c64u        XC7A50T:  every designs/*/build.tcl
#   ci/bitstream.sh c64u_100t   XC7A100T: designs/c64_basic, the core's bitstream; the two test designs are the 50T's alone
#
# A bitstream is built only when something that goes into it changed
# (gateware_key in lib.sh): a push that only moves the software, the docs, the
# benches, the CI or the comments of the RTL (U31: the key hashes code only) gets
# the bitstream of the last good build with the same key from /cache/bit/. A bitstream with failed timing is not a good build: WNS < 0
# fails the stage and is not cached. The files have the same names for both parts: the entry <board>-<key> says which part it is.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

board="${1:?c64u or c64u_100t}"
case "$board" in
  c64u) part=xc7a50tfgg484-1; designs=("$ROOT"/designs/*/build.tcl) ;;
  c64u_100t) part=xc7a100tfgg484-1; designs=("$ROOT/designs/c64_basic/build.tcl")
        export TRX_PART="$part" TRX_BUILD=build_100t ;;
  *) echo "unknown board $board" >&2; exit 2 ;;
esac
out="$(stage_dir "bit-$board")"

key="$(gateware_key "$part")"
cache="${CI_BIT_CACHE:-/cache/bit}/$board-$key"
echo "gateware key $key ($part)"
echo "$key" > "$out/key"
if [ -f "$cache/DONE" ]; then
  echo "=== $board: nothing that goes into the bitstream changed since $(cat "$cache/from"); using $cache"
  cp "$cache"/* "$out/"
  echo "cache $(cat "$cache/from")" > "$out/from"
else
  heavy_lock
  export HOME=/tmp/vivado-home
  export TRX_CACHE="${TRX_CACHE:-/cache}"
  mkdir -p "$HOME"
  for tcl in "${designs[@]}"; do
    d="$(dirname "$tcl")"; n="$(basename "$d")"
    b="$d/${TRX_BUILD:-build}"
    echo "=== $n ($board)"
    # Vivado opens its log before build.tcl runs: the directory has to exist
    # (without it: "CRITICAL WARNING [Common 17-183] Failed to open handle build/vivado.log")
    mkdir -p "$b"
    (cd "$d" && vivado -mode batch -nojournal -log "${TRX_BUILD:-build}/vivado.log" -source build.tcl) \
      | grep -E "^(ERROR|CRITICAL WARNING|===)" || true
    if ! test -f "$b/$n.bit"; then
      echo "no bitstream for $n; post-synthesis utilization:"
      grep -E "^\| (Slice LUTs|LUT as Memory|Slice Registers|Block RAM Tile|DSPs|Bonded IOB) " \
        "$b/utilization_synth.rpt" 2>/dev/null || true
      echo "post-synthesis utilization by module (top of the hierarchy):"
      head -60 "$b/utilization_hier_synth.rpt" 2>/dev/null || true
      tail -40 "$b/vivado.log" 2>/dev/null || true
      exit 1
    fi
    grep -m1 -E "^Slack" "$b/timing.rpt" || true
    wns="$({ grep -A2 'WNS(ns)' "$b/timing.rpt" || true; } | sed -n 3p | awk '{print $1}')"
    echo "WNS $n: ${wns:-none} ns"
    grep -E "^=== (impl pass|kept:)" "$b/vivado.log" 2>/dev/null || true
    echo "$n ${wns:-none}" >> "$out/wns.txt"
    # the reports go out whether timing passed or not
    cp "$b/timing.rpt" "$out/$n.timing.rpt"
    cp "$b/utilization.rpt" "$out/$n.utilization.rpt"
    for r in utilization_hier utilization_synth utilization_hier_synth design_analysis qor_suggestions cdc; do
      cp "$b/$r.rpt" "$out/$n.$r.rpt" 2>/dev/null || true
    done
    gzip -c "$b/vivado.log" > "$out/$n.vivado.log.gz" 2>/dev/null || true
    # where the time goes: Vivado's own timer per command, elapsed
    grep -E '^(create_project|link_design|generate_target|synth_ip|synth_design|opt_design|place_design|phys_opt_design|route_design|write_checkpoint|write_bitstream|report_[a-z_]+): Time \(s\)' "$b/vivado.log" \
      | sed -E 's/^([a-z_]+): Time \(s\): cpu = ([0-9:.]+) ; elapsed = ([0-9:.]+).*/\1 \3 (cpu \2)/' > "$out/$n.steps.txt" || true
    echo "--- Vivado steps, $n (elapsed)"; cat "$out/$n.steps.txt"
    # a LOC or a pblock range on a site this part does not have: Vivado only warns and places the cell anywhere
    if grep -E -i '^(CRITICAL WARNING|ERROR): .*(not a valid site|invalid site|site .*(does not exist|not found)|cannot set LOC)' "$b/vivado.log"; then
      echo "a constraint of $n names a site that the $part does not have"
      exit 1
    fi
    if [ -n "$wns" ] && awk -v w="$wns" 'BEGIN { exit !(w < 0) }'; then
      echo "utilization of the failed build (the package is not made):"
      grep -E "^\| (Slice LUTs|Slice Registers) " "$b/utilization.rpt" || true
      echo "timing failed for $n (WNS $wns ns); worst paths:"
      grep -A14 "Slack (VIOLATED)" "$b/timing.rpt" \
        | grep -E "Slack \(VIOLATED\)|Source:|Destination:|Path Group:|Requirement:|Data Path Delay:|Logic Levels:" \
        | head -48 || true
      exit 1
    fi
    cp "$b/$n.bit" "$out/$n.bit"
  done
  (cd "$out" && sha256sum *.bit > SHA256SUMS)
  git -C "$ROOT" rev-parse --short=8 HEAD > "$out/from"
  cache_put "$out" "$cache"
  : > "$cache/DONE"
  echo "built $(cat "$out/from")" > "$out/from"
fi
ls -l "$out"
: > "$out/DONE"

echo "=== bit-$board done in $(lap)"
