#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# U27: the Vivado build of job hz_vivado (.github/workflows/matrix.yml) on the repository's Hetzner server (ci/ephemeral/user-data-runner.sh), the
# same build the builder runs: `ci/bitstream.sh c64u` (every designs/*/build.tcl for the XC7A50T) in the image vivado-env:2024.1, with the build
# options of ci/vivado.env exported, into an empty bitstream cache, so the cache entry c64u-<key> it leaves is the one the builder would publish.
#
#   ci/ephemeral/vivado_build.sh OUT_DIR
#
# The image is the one /etc/gh-ephemeral-image names (the snapshot's record, its ID checked); TRX_CACHE is the server's Vivado cache
# (EPH_VIVADO_CACHE, default /var/lib/gh-vivado/cache: the snapshot's IP and out-of-context entries and every one a build here added);
# TRX_VIVADO_THREADS the server's cores. ci/bitstream.sh fails on negative WNS, as on the builder. OUT_DIR/<entry>/ gets the entry
# (bitstreams, key, from, wns.txt, reports, *.vivado.log.gz, *.steps.txt) and the job's summary its WNS and Vivado's time.
set -euo pipefail
die() { echo "vivado_build.sh: $*" >&2; exit 1; }
out=${1:?OUT_DIR}
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
rec=/etc/gh-ephemeral-image
[ -r "$rec" ] || die "no $rec: this server was not made from the Vivado snapshot"
image=$(awk '$1 == "image_ref" { print $2 }' "$rec")
want=$(awk '$1 == "image_id" { print $2 }' "$rec")
got=$(docker image inspect --format '{{.Id}}' "$image")
[ "$got" = "$want" ] || die "image $image is $got, the snapshot's record says $want"
cache=${EPH_VIVADO_CACHE:-/var/lib/gh-vivado/cache}
[ -d "$cache" ] && [ -w "$cache" ] || die "no writable Vivado cache $cache"
entry=$("$ROOT/ci/keys.sh")
[[ "$entry" =~ ^c64u-[0-9a-f]{16}$ ]] || die "ci/keys.sh printed '$entry', not one entry c64u-<key>"

# the build options of ci/vivado.env, taken as ci/keys.sh takes them (TRX_*, T79_*, T16_* with a plain value only), into the container
opts=()
n=0
while IFS= read -r line || [ -n "$line" ]; do
  n=$((n + 1))
  [[ "$line" =~ ^[[:space:]]*(#.*)?$ ]] && continue
  [[ "$line" =~ ^((TRX|T79|T16)_[A-Z0-9_]+)=([A-Za-z0-9_.,:+-]*)$ ]] || die "ci/vivado.env line $n is not a build option"
  opts+=(-e "${BASH_REMATCH[1]}=${BASH_REMATCH[3]}")
done < "$ROOT/ci/vivado.env"

w=$(mktemp -d "${RUNNER_TEMP:-/tmp}/hz.XXXXXX")
mkdir -p "$w/bit" "$w/handoff"
rm -rf "$ROOT"/designs/*/build
echo "=== $entry: Vivado in $image, $(nproc) threads, TRX_CACHE $cache ($(find "$cache" -mindepth 1 -maxdepth 1 | wc -l) entries)"
t0=$(date -u +%s)
docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT:/w" -v "$cache:/trx-cache" -v "$w:/hz" -w /w ${opts[@]+"${opts[@]}"} \
  -e TRX_VIVADO_THREADS="$(nproc)" -e TRX_CACHE=/trx-cache -e CI_BIT_CACHE=/hz/bit -e CI_HANDOFF=/hz/handoff -e CI_RUN_ID=hz \
  "$image" ci/bitstream.sh c64u
t1=$(date -u +%s)
d="$w/bit/$entry"
[ -f "$d/DONE" ] || die "ci/bitstream.sh left no entry $entry (its key differs from ci/keys.sh's?): $(ls "$w/bit")"
mkdir -p "$out"
rm -rf "${out:?}/$entry"
cp -R "$d" "$out/$entry"
rm -rf "$w"
{
  echo "### Vivado on Hetzner: $entry"
  echo
  echo "Built from \`$(cat "$out/$entry/from")\` in $(((t1 - t0) / 60)) min $(((t1 - t0) % 60)) s ($(nproc) threads)."
  echo
  echo '```'
  cat "$out/$entry/wns.txt"
  echo '```'
} >> "${GITHUB_STEP_SUMMARY:-/dev/stdout}"
ls -l "$out/$entry"
