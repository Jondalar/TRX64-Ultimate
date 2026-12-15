# SPDX-License-Identifier: GPL-3.0-or-later
# shellcheck shell=bash
# Sourced by the stage scripts (T31). Where a run keeps what one stage hands to
# the next: /cache/runs/<run id>/<stage>/ on the NAS runner (the volume the
# Vivado cache already uses), .ci/runs/local/<stage>/ in a checkout. A stage
# that finished writes its directory completely and a file DONE last.
# Two trees (U20 A7, MultiCore's form): CI_CODE is the one this file sits in, and
# every script below runs from it; ROOT is the one whose files are read (the git
# index the keys hash, ci/bitstream.sh's part). They are the same tree unless
# CI_DATA_ROOT names another checkout: ci/keys.sh --data sets it, so the builder
# can run the key code of its trusted ref over an outside commit's tree.
CI_CODE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="${CI_DATA_ROOT:-$CI_CODE}"
RUN_ID="${CI_RUN_ID:-${GITHUB_RUN_ID:-local}}"
if [ -n "${CI_HANDOFF:-}" ]; then
  HANDOFF="$CI_HANDOFF"
elif [ -d /cache ] && [ -w /cache ]; then
  HANDOFF="/cache/runs/$RUN_ID"
else
  HANDOFF="$ROOT/.ci/runs/$RUN_ID"
fi

# stage_dir <stage>: the stage's hand-over directory, emptied.
stage_dir() {
  rm -rf "${HANDOFF:?}/$1"
  mkdir -p "$HANDOFF/$1"
  printf '%s\n' "$HANDOFF/$1"
}

# need_stage <stage>: the directory of a finished earlier stage, or stop.
need_stage() {
  if [ ! -f "$HANDOFF/$1/DONE" ]; then
    echo "stage $1 left nothing in $HANDOFF/$1" >&2
    return 1
  fi
  printf '%s\n' "$HANDOFF/$1"
}

# lap: seconds since the previous lap (or the start of the script).
_lap_t=$SECONDS
lap() { local d=$((SECONDS - _lap_t)); _lap_t=$SECONDS; printf '%dm%02ds' $((d / 60)) $((d % 60)); }

# CI_BRANCH first: GitHub's workflows (U20 B) set it to pr-<number> on a pull request, where GITHUB_REF_NAME is <number>/merge;
# the Gitea workflows do not set it.
branch_slug() { printf '%s' "${CI_BRANCH:-${GITHUB_REF_NAME:-$(git -C "$ROOT" rev-parse --abbrev-ref HEAD)}}" | tr '/' '_'; }

# U38 (MultiCore's form, hand-over contract §2): the SemVer version every trx64u.cor carries in its manifest. VERSION (the root of the tree ROOT)
# holds the x.y.z being worked towards. A v<x.y.z> tag gives x.y.z and must name VERSION's; any other build gives <x.y.z>-dev+<sha8>, the
# commit's first 8 hex digits. At most 23 bytes: the core app keeps the version in char core_version[24] (SDK menusim/coreapp/src/ctx.h) and
# ue2emu's --handover refuses more (U33: run 47710621333).
cor_version() {
  local want ref sha v
  want="$(cat "$ROOT/VERSION" 2>/dev/null)" || { echo "cor_version: no VERSION in $ROOT" >&2; return 1; }
  [[ "$want" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]] || { echo "cor_version: VERSION holds '$want', not x.y.z" >&2; return 1; }
  ref="${CI_BRANCH:-${GITHUB_REF_NAME:-}}"
  if [ "${CI_REF_TYPE:-${GITHUB_REF_TYPE:-}}" = tag ]; then
    [ "$ref" = "v$want" ] || { echo "cor_version: the tag $ref is not v$want (VERSION)" >&2; return 1; }
    v="$want"
  else
    sha="$(git -C "$ROOT" rev-parse HEAD)" || return 1
    v="$want-dev+${sha:0:8}"
  fi
  [ "${#v}" -le 23 ] || { echo "cor_version: $v is longer than 23 bytes" >&2; return 1; }
  printf '%s\n' "$v"
}

# U31 (MultiCore T215, docs/specs/U31-code-hash-keys.md): every content key hashes the NORMALISED content of a file (ci/code_hash.py:
# tree-sitter cuts the comments out; a comment that carries a tool directive - synthesis, translate_off/on, pragma, lint_off, verilator ... -
# stays), the same function ci/lane.sh and ci/dispatch.py decide "changed" with. A comment never moves a key, and neither does a documentation
# file (code_hash.py is_doc: FROM, *.md, README*, PROVENANCE*, LICENSE*, COPYING*). A file of a type code_hash.py has no grammar for (.mem,
# .txt, ...) and a file whose parse it cannot trust are hashed as they are. CODE_HASH=raw turns the normalising off, CODE_HASH_DOCS=keep puts
# the documentation files back; both together give the keys as they were before U31. Fail-closed: without the pinned libraries
# (ci/codehash-requirements.txt) `code_hash.py check` fails and there is no key, and a stage that fails inside gives no key either (every
# stage ends in its own `|| exit 1`: bash ignores set -e and pipefail in a subshell on the left of `||`).

# tree_key <pathspec...>: 16 hex digits over the normalised content of the tracked
# files under the pathspecs (as the git index has them) and the free text in
# $KEY_EXTRA. Only the content counts, not commits: a push that leaves these files
# alone, or changes only their comments, gets the same key.
tree_key() {
  python3 -I "$CI_CODE/ci/code_hash.py" check >&2 || return 1
  local body; body="$(mktemp)"
  (
    set -eo pipefail
    idx="$(mktemp)" || exit 1
    git -C "$ROOT" ls-files -s -- "$@" > "$idx" || { rm -f "$idx"; exit 1; }
    (cd "$ROOT" && python3 -I "$CI_CODE/ci/code_hash.py" index < "$idx") || { rm -f "$idx"; exit 1; }
    rm -f "$idx"
    printf '%s\n' "${KEY_EXTRA:-}"
  ) > "$body" || { rm -f "$body"; echo "tree_key: a stage failed, no key" >&2; return 1; }
  sha256sum < "$body" | cut -c1-16
  rm -f "$body"
}

# files_key <pathspec...>: 16 hex digits over the normalised CONTENT (working tree,
# so an edited checkout counts as well as a clean clone) of the tracked files under
# the pathspecs, plus the commit of any gitlink among them. Returns 1, printing
# nothing, when a plain pathspec matches no tracked file: a typo in a dependency
# list must never turn into "depends on nothing". A pathspec that starts with
# ':(exclude)' only narrows the others.
files_key() {
  local spec list names body outer=()
  python3 -I "$CI_CODE/ci/code_hash.py" check >&2 || return 1
  for spec in "$@"; do
    case "$spec" in
      ':(exclude)'*) outer+=("$spec"); continue ;;
    esac
    if [ -z "$(git -C "$ROOT" ls-files -- "$spec" | head -1)" ]; then
      echo "files_key: '$spec' matches no tracked file" >&2
      return 1
    fi
    outer+=("$spec")
  done
  list="$(mktemp)"; names="$(mktemp)"; body="$(mktemp)"
  if [ ${#outer[@]} -gt 0 ]; then
    git -C "$ROOT" ls-files -s -- "${outer[@]}" > "$list" || { rm -f "$list" "$names" "$body"; echo "files_key: git ls-files failed, no key" >&2; return 1; }
  else
    : > "$list"
  fi
  # documentation (code_hash.py is_doc) never enters a key: `keep` drops it from the list
  awk -F'\t' '{ split($1, a, " "); if (a[1] != "160000") print $2 }' "$list" | (cd "$ROOT" && python3 -I "$CI_CODE/ci/code_hash.py" keep) > "$names" \
    || { rm -f "$list" "$names" "$body"; echo "files_key: the path list failed, no key" >&2; return 1; }
  (
    set -eo pipefail
    awk -F'\t' '{ split($1, a, " "); if (a[1] == "160000") print "submodule", a[2], $2 }' "$list" || exit 1
    hp="$(mktemp)" || exit 1
    (cd "$ROOT" && python3 -I "$CI_CODE/ci/code_hash.py" hash-paths < "$names") > "$hp" || { rm -f "$hp"; exit 1; }
    paste -d' ' "$hp" "$names" || { rm -f "$hp"; exit 1; }
    rm -f "$hp"
  ) > "$body" || { rm -f "$list" "$names" "$body"; echo "files_key: a stage failed, no key" >&2; return 1; }
  sha256sum < "$body" | cut -c1-16
  rm -f "$list" "$names" "$body"
}

# tool_versions: the first version line of each simulator on PATH, on one line.
tool_versions() {
  { iverilog -V 2>/dev/null | head -1; ghdl --version 2>/dev/null | head -1; verilator --version 2>/dev/null | head -1; } | tr '\n' ' '
}

# gateware_key <part>: what decides a bitstream. The RTL and the build scripts
# (not the benches), the constraints, our copy of Gideon's files in vendor/gideon
# (U20 A1: a renewal that moves them counts), the options that change the
# netlist, the part and the Vivado image. Two parts of vendor/gideon are left
# out: VENDOR.md only records the commit the copy was made from (hashing it tied
# the key to the app commit, 2026-10-30, b151154b -> 11265524; MultiCore leaves
# it out too; since U31 code_hash.py is_doc drops it as well, the exclude stays so
# that CODE_HASH=raw CODE_HASH_DOCS=keep gives the pre-U31 key), and
# software/io/audio holds a bench input only (sid_coeff.c).
#
# The excludes need the '/**': a pathspec without it matches the directory
# entry, not what is under it, so ':(exclude)designs/*/sim' excluded nothing and
# every bench edit rebuilt the bitstream (found 2026-10-30, U5). Check with
#   git ls-files designs ':(exclude)designs/*/sim/**' | grep -c /sim/   -> 0
# GATEWARE_SPECS: the pathspecs of the key (also ci/lane.sh core:trx64u changed, which asks code_hash.py whether their code changed since the base).
GATEWARE_SPECS=(designs constraints cores vendor/gideon tools/vivado_lib.tcl tools/vendor_gideon.sh tools/patches/gideon
  ':(exclude)designs/*/sim/**' ':(exclude)designs/*/build/**'
  ':(exclude)vendor/gideon/VENDOR.md' ':(exclude)vendor/gideon/software/io/audio/**')
gateware_key() {
  KEY_EXTRA="$1 vivado-env:2024.1 sid=${TRX_SID:-} slot=${T16_SLOT:-} features=${TRX_FEATURES:-}" tree_key "${GATEWARE_SPECS[@]}"
}

# cache_put <dir> <key-dir>: copy a finished stage directory into the cache
# atomically; keep the 8 newest entries of that kind.
cache_put() {
  local src="$1" dst="$2"
  mkdir -p "$(dirname "$dst")"
  rm -rf "$dst.tmp.$$"
  cp -R "$src" "$dst.tmp.$$"
  rm -rf "$dst"
  mv "$dst.tmp.$$" "$dst"
  # shellcheck disable=SC2012
  ls -1dt "$(dirname "$dst")"/"$(basename "$dst" | sed 's/-[0-9a-f]*$//')"-* 2>/dev/null | tail -n +9 | xargs rm -rf
}

# publish_files <dir> [reset]: every file of <dir> into the generic package
# trx64-ultimate, versions <branch>-<8 digit commit> and <branch>-latest of the
# Gitea registry. A file cannot be replaced in place, so the old one is deleted
# first; with "reset" the whole version goes first. Needs PACKAGE_TOKEN.
publish_files() {
  local dir="$1" reset="${2:-}" owner version f
  if [ -z "${PACKAGE_TOKEN:-}" ]; then
    echo "PACKAGE_TOKEN is not set for this repository; nothing is published"
    return 0
  fi
  owner="${GITHUB_REPOSITORY%%/*}"
  local api="${GITHUB_SERVER_URL}/api/packages/${owner}/generic/trx64-ultimate"
  for version in "$(branch_slug)-$(git -C "$ROOT" rev-parse --short=8 HEAD)" "$(branch_slug)-latest"; do
    [ -z "$reset" ] || curl -s -o /dev/null -X DELETE -H "Authorization: token ${PACKAGE_TOKEN}" "$api/$version" || true
    for f in "$dir"/*; do
      curl -s -o /dev/null -X DELETE -H "Authorization: token ${PACKAGE_TOKEN}" "$api/$version/$(basename "$f")" || true
      curl -sf -X PUT -H "Authorization: token ${PACKAGE_TOKEN}" --upload-file "$f" "$api/$version/$(basename "$f")"
    done
    echo "published trx64-ultimate $version"
  done
}

# heavy_lock: one heavy stage at a time per machine, across all runs. Two pipelines
# can be admitted together (the `gateware` group only sees a run between two of its
# jobs as idle), so the heavy stages take this lock first: the file lives on /cache,
# flock works across the job containers of one host because they share its kernel.
# The builder reaches /cache over NFS; there flock becomes a POSIX lock on the NAS,
# which a NAS-local flock does not see, so NAS and builder each run one heavy stage.
# Held until the calling script exits.
heavy_lock() {
  [ -d /cache ] && [ -w /cache ] && command -v flock >/dev/null || return 0
  exec 9>/cache/heavy.lock
  if ! flock -n 9; then
    echo "waiting for another heavy stage (/cache/heavy.lock)"
    flock 9
  fi
  echo "heavy lock held"
}
