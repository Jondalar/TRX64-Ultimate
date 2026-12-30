#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# U27: the Vivado builds of job hz_vivado (.github/workflows/matrix.yml) on the repository's Hetzner server (ci/ephemeral/user-data-runner.sh):
# `ci/bitstream.sh <board>` in the image vivado-env:2024.1, with the build options of the tree's ci/vivado.env exported, into an empty bitstream
# cache. The entry's name (ci/keys.sh) is made in the same image, with the code-hash libraries of ci/ephemeral/codehash.sh (U31).
#
#   ci/ephemeral/vivado_build.sh OUT_DIR BOARD
#       this checkout for BOARD (c64u: the XC7A50T, c64u_100t: the XC7A100T; U54); OUT_DIR/<entry>/ gets the entry (bitstreams, key, from, wns.txt,
#       reports, *.vivado.log.gz, *.steps.txt), the job's summary its WNS and Vivado's time
#   ci/ephemeral/vivado_build.sh --parity SHA ENTRY OUT_DIR
#       the environment check: the tree of commit SHA of this repository (fetched by its hash into a repository of its own) is built the same way
#       for the XC7A50T; its entry must be ENTRY, a published key. The release <prefix>bit-ENTRY is downloaded (the builds repository
#       is public; SHA256SUMS checked) and ci/ephemeral/vivado_parity.py compares WNS, utilization and the configuration data; its table goes to
#       the job's summary, its verdict is the exit code. Nothing is published (the release of that key exists).
#
# The image is the one /etc/gh-ephemeral-image names (the snapshot's record, its ID checked); TRX_CACHE is the server's Vivado cache
# (EPH_VIVADO_CACHE, default /var/lib/gh-vivado/cache: the snapshot's IP and out-of-context entries and every one a build here added);
# TRX_VIVADO_THREADS is 8 (EPH_VIVADO_THREADS sets another; the logs: "Multithreading enabled for place_design using a
# maximum of 8 CPUs"); on a CCX23 Vivado still uses at most its 4 cores (the log: "maximum of 4 CPUs", fw-bit-c64u-3db636b51bf15e4f).
# The result does not depend on it (U27 D9, run 46684299220). ci/bitstream.sh fails on negative WNS.
#
# Live log (Alex, 2026-12-01): the container runs in the background, ci/ephemeral/vivado_follow.py beside it reads every
# designs/<design>/build/vivado.log as Vivado writes it and prints its progress lines (steps, phases, timing summaries, overlaps, ERROR,
# CRITICAL WARNING) at once; it ends with the container (15 s at most after it).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
die() { echo "vivado_build.sh: $*" >&2; exit 1; }

parity="" want=""
if [ "${1:-}" = --parity ]; then
  [ $# -eq 4 ] || die "usage: vivado_build.sh --parity SHA ENTRY OUT_DIR"
  parity=$2 want=$3
  shift 3
  [[ "$parity" =~ ^[0-9a-f]{40}$ ]] || die "--parity wants a full commit hash, not '$parity'"
  [[ "$want" =~ ^c64u-[0-9a-f]{16}$ ]] || die "--parity wants an entry c64u-<key>, not '$want'"
fi
if [ -n "$parity" ]; then
  [ $# -eq 1 ] || die "usage: vivado_build.sh --parity SHA ENTRY OUT_DIR"
  board=c64u
else
  [ $# -eq 2 ] || die "usage: vivado_build.sh OUT_DIR BOARD | --parity SHA ENTRY OUT_DIR"
  board=$2
fi
case "$board" in
  c64u) bdir=build ;;
  c64u_100t) bdir=build_100t ;;       # ci/bitstream.sh TRX_BUILD
  *) die "BOARD is c64u or c64u_100t, not '$board'" ;;
esac
out=$1

rec=/etc/gh-ephemeral-image
[ -r "$rec" ] || die "no $rec: this server was not made from the Vivado snapshot"
image=$(awk '$1 == "image_ref" { print $2 }' "$rec")
id_want=$(awk '$1 == "image_id" { print $2 }' "$rec")
id_got=$(docker image inspect --format '{{.Id}}' "$image")
[ "$id_got" = "$id_want" ] || die "image $image is $id_got, the snapshot's record says $id_want"
cache=${EPH_VIVADO_CACHE:-/var/lib/gh-vivado/cache}
[ -d "$cache" ] && [ -w "$cache" ] || die "no writable Vivado cache $cache"
# U31: the keys (ci/keys.sh below, ci/bitstream.sh in the build) are made in the image, with the code-hash libraries of the pipeline's build
# image mounted (ci/ephemeral/codehash.sh): the image has none of its own, and the server's Python is not the image's
ch_dir=$(mktemp -d "${RUNNER_TEMP:-/tmp}/codehash.XXXXXX")
trap 'rm -rf "$ch_dir"' EXIT
"$HERE/codehash.sh" "$ch_dir" "$image"
ch=(-v "$ch_dir:/opt/codehash" -e CODE_HASH_LIBS=/opt/codehash -e TREE_SITTER_LANGUAGE_PACK_CACHE_DIR=/opt/codehash/grammars)

# build TREE DEST: ci/bitstream.sh $board of TREE (a git checkout), the entry into DEST/<entry> and its seconds into DEST/<entry>.seconds;
# prints the entry's name on stdout, everything else on stderr (the step log)
build() {
  local tree=$1 dest=$2 entry line n=0 opts=() logs=() w dpid fpid rc=0 t t0 t1 d threads=${EPH_VIVADO_THREADS:-8}
  entry=$(docker run --rm --user "$(id -u):$(id -g)" -v "$tree:/w" -w /w "${ch[@]}" "$image" ci/keys.sh | awk -v b="$board-" 'index($0, b) == 1')
  [[ "$entry" =~ ^"$board"-[0-9a-f]{16}$ ]] || die "ci/keys.sh printed '$entry', not one entry $board-<key>"
  # the build options of the tree's ci/vivado.env, taken as ci/keys.sh takes them (TRX_*, T79_*, T16_* with a plain value only)
  while IFS= read -r line || [ -n "$line" ]; do
    n=$((n + 1))
    [[ "$line" =~ ^[[:space:]]*(#.*)?$ ]] && continue
    [[ "$line" =~ ^((TRX|T79|T16)_[A-Z0-9_]+)=([A-Za-z0-9_.,:+-]*)$ ]] || die "ci/vivado.env line $n is not a build option"
    opts+=(-e "${BASH_REMATCH[1]}=${BASH_REMATCH[3]}")
  done < "$tree/ci/vivado.env"
  w=$(mktemp -d "${RUNNER_TEMP:-/tmp}/hz.XXXXXX")
  mkdir -p "$w/bit" "$w/handoff"
  rm -rf "$tree"/designs/*/"$bdir"
  for t in "$tree"/designs/*/build.tcl; do logs+=("$(dirname "$t")/$bdir/vivado.log"); done
  echo "=== $entry: Vivado in $image, $threads threads on $(nproc) cores, TRX_CACHE $cache ($(find "$cache" -mindepth 1 -maxdepth 1 | wc -l) entries)" >&2
  t0=$(date -u +%s)
  docker run --rm --user "$(id -u):$(id -g)" -v "$tree:/w" -v "$cache:/trx-cache" -v "$w:/hz" -w /w ${opts[@]+"${opts[@]}"} "${ch[@]}" \
    -e TRX_VIVADO_THREADS="$threads" -e TRX_CACHE=/trx-cache -e CI_BIT_CACHE=/hz/bit -e CI_HANDOFF=/hz/handoff -e CI_RUN_ID=hz \
    "$image" ci/bitstream.sh "$board" >&2 &
  dpid=$!
  python3 -I "$HERE/vivado_follow.py" --pid "$dpid" "${logs[@]}" >&2 &
  fpid=$!
  wait "$dpid" || rc=$?
  # the follower reads what is left and ends by itself: 15 s at most
  for _ in $(seq 30); do kill -0 "$fpid" 2> /dev/null || break; sleep 0.5; done
  kill "$fpid" 2> /dev/null || true
  wait "$fpid" 2> /dev/null || true
  t1=$(date -u +%s)
  [ "$rc" = 0 ] || die "ci/bitstream.sh $board of $entry failed (exit $rc) after $(((t1 - t0) / 60)) min $(((t1 - t0) % 60)) s"
  d="$w/bit/$entry"
  [ -f "$d/DONE" ] || die "ci/bitstream.sh left no entry $entry (its key differs from ci/keys.sh's?): $(ls "$w/bit")"
  mkdir -p "$dest"
  rm -rf "${dest:?}/$entry"
  cp -R "$d" "$dest/$entry"
  rm -rf "$w"
  echo "$((t1 - t0))" > "$dest/$entry.seconds"
  echo "$entry"
}

if [ -z "$parity" ]; then
  mkdir -p "$out"
  entry=$(build "$ROOT" "$out")
  s=$(cat "$out/$entry.seconds")
  rm -f "$out/$entry.seconds"
  {
    echo "### Vivado on Hetzner: $entry"
    echo
    echo "Built from \`$(cat "$out/$entry/from")\` in $((s / 60)) min $((s % 60)) s (${EPH_VIVADO_THREADS:-8} threads on $(nproc) cores)."
    echo
    echo '```'
    cat "$out/$entry/wns.txt"
    echo '```'
  } >> "${GITHUB_STEP_SUMMARY:-/dev/stdout}"
  ls -l "$out/$entry"
  exit 0
fi

# ---- --parity: the tree of SHA, built and compared with the builder's release
# shellcheck disable=SC1091
. "$ROOT/ci/pkg.env"
src=$(mktemp -d "${RUNNER_TEMP:-/tmp}/parity.XXXXXX")
# a repository of its own (ci/bitstream.sh asks git inside the container, which sees only the mounted tree: a worktree's .git points outside)
git init --quiet "$src/tree"
git -C "$src/tree" fetch --quiet --no-tags --depth 1 "$(git -C "$ROOT" remote get-url origin)" "$parity"
git -C "$src/tree" -c advice.detachedHead=false checkout --quiet --detach "$parity"
entry=$(build "$src/tree" "$out")
[ "$entry" = "$want" ] || die "commit $parity is entry $entry, not $want"
s=$(cat "$out/$entry.seconds")
rm -f "$out/$entry.seconds"
b="$src/builder"
mkdir -p "$b"
base="https://github.com/$MC_BUILDS_REPO/releases/download/${BUILDS_TAG_PREFIX}bit-$entry"
for f in SHA256SUMS key wns.txt reports.tar.gz c64_basic.bit ddr2_test.bit hdmi_test.bit; do
  curl -fsSL --retry 3 -o "$b/$f" "$base/$f" || die "the builder's release ${BUILDS_TAG_PREFIX}bit-$entry has no $f"
done
(cd "$b" && awk '$2 ~ /^(key|wns\.txt|reports\.tar\.gz|[a-z0-9_]+\.bit)$/' SHA256SUMS | sha256sum --check --strict --quiet -) \
  || die "the builder's release does not match its SHA256SUMS"
tar -xzf "$b/reports.tar.gz" -C "$b"
rc=0
python3 -I "$HERE/vivado_parity.py" "$out/$entry" "$b" > "$src/parity.md" || rc=$?
{
  echo "### Vivado on Hetzner: parity build of \`$parity\` ($entry)"
  echo
  echo "Built in $((s / 60)) min $((s % 60)) s, ${EPH_VIVADO_THREADS:-8} threads on $(nproc) cores, nothing published (the builder's release exists)."
  echo
  cat "$src/parity.md"
} | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
rm -rf "$src"
exit "$rc"
