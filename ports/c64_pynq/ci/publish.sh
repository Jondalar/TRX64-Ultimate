#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Publishes the bitstream that ports/c64_pynq/build.tcl left in build/ as a
# pre-release of the repository given, named after the tree's key (key.sh):
# the builder's side of the check in .github/workflows/pynq.yml.
#   ports/c64_pynq/ci/publish.sh <owner/repository> [board-report.txt]
# Assets: c64_pynq.bit, ps7_init.tcl (scripts/start.tcl needs both), wns.txt
# (worst setup slack in ns), key, from (the commit), utilization.rpt,
# timing.rpt.gz, board.txt (what was seen on the board, if given), SHA256SUMS.
# Refuses a tree whose hashed files are not committed, a bitstream older than
# one of them, a failed timing, and an entry that is published already.
set -euo pipefail
repo="${1:?publish.sh <owner/repository> [board-report.txt]}"
board="${2:-}"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
build="$here/../build"
entry="$("$here/key.sh" --clean)"
git -C "$root" diff --quiet --cached || { echo "publish.sh: staged changes are not committed" >&2; exit 1; }
sha="$(git -C "$root" rev-parse HEAD)"
bit="$build/c64_pynq.bit"
[ -s "$bit" ] || { echo "publish.sh: no $bit" >&2; exit 1; }
newer="$(cd "$root" && find ports/c64_pynq designs/c64_basic -maxdepth 1 -type f \( -name '*.v' -o -name '*.vhd' -o -name '*.tcl' -o -name '*.xdc' -o -name '*.py' \) -newer "$bit" | head -3)"
[ -z "$newer" ] || { echo "publish.sh: the bitstream is older than: $newer" >&2; exit 1; }
wns="$(sed -n 's/^=== WNS \(-\{0,1\}[0-9.]*\) ns$/\1/p' "$build/vivado.log" | tail -1)"
[ -n "$wns" ] || { echo "publish.sh: no WNS line in $build/vivado.log" >&2; exit 1; }
awk -v w="$wns" 'BEGIN { exit !(w >= 0) }' || { echo "publish.sh: timing not met (WNS $wns ns)" >&2; exit 1; }
if gh release view "$entry" -R "$repo" >/dev/null 2>&1; then echo "publish.sh: $entry is published already in $repo" >&2; exit 1; fi
out="$(mktemp -d)"
cp "$bit" "$build/ps7_init.tcl" "$build/utilization.rpt" "$out/"
gzip -9 -n -c "$build/timing.rpt" > "$out/timing.rpt.gz"
echo "$wns" > "$out/wns.txt"
echo "${entry#pynq-}" > "$out/key"
echo "$sha" > "$out/from"
[ -z "$board" ] || cp "$board" "$out/board.txt"
(cd "$out" && sha256sum -- * > SHA256SUMS)
gh release create "$entry" -R "$repo" --prerelease --latest=false --target "$(gh repo view "$repo" --json defaultBranchRef --jq .defaultBranchRef.name)" \
  --title "$entry" --notes "PYNQ-Z2 bitstream of ports/c64_pynq, built from commit $sha with Vivado 2024.1. Worst setup slack $wns ns." \
  "$out"/*
echo "published $entry in $repo"
