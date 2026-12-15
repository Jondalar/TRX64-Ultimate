#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Stage `cor`: the large core of this commit's CI package, trx64u.cor (U18): the package's c64_basic.bit, the pinned TRX64 SDK from
# MultiCore's release in the builds repository (software/trx64u/sdk.pin, fetch_sdk.sh --release) and our libraries, TOMLs, icon and files (software/trx64u/pack_cor.sh:
# the app linked from the SDK with c64_basic's TOML A and our TOML B, the SDK's symbol check, the heap of word 0 checked against the
# image) make trx64u_<commit8>.cor. It goes into the same package version (<branch>-<commit8> and <branch>-latest of trx64-ultimate)
# with its SHA256SUMS extended. Runs in u64-build-env:ci after `package`, on every branch that has software/trx64u; on any other it
# prints "cor SKIPPED" and ends green at once (decided here, never by a job-level `if:`, docs/specs/T31-ci-pipeline.md decision 2).
# trx64g.cor (MultiCore T239.3 D46: this bitstream with Gideon's ultimate.app) left with the firmware submodule (U20 A5, D13); the
# Gitea branch gideon-app packs it, on demand.
#
#   PACKAGE_TOKEN=... ci/cor.sh
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

T="$ROOT/software/trx64u"
if [ ! -f "$T/pack_cor.sh" ]; then
  echo "cor SKIPPED: this branch has no software/trx64u"
  exit 0
fi
: "${PACKAGE_TOKEN:?PACKAGE_TOKEN is not set: the package cannot be read or extended}"
: "${GITHUB_SERVER_URL:?}" "${GITHUB_REPOSITORY:?}"

OWNER="${GITHUB_REPOSITORY%%/*}"
API="$GITHUB_SERVER_URL/api/packages/$OWNER/generic/trx64-ultimate"
sha8="$(git -C "$ROOT" rev-parse --short=8 HEAD)"
ver="$(branch_slug)-$sha8"          # the package version this stage reads and extends
cver="$(cor_version)"               # the version trx64u_<sha8>.cor carries (ci/lib.sh, U38)
pcurl() { curl -sf -H "Authorization: token $PACKAGE_TOKEN" "$@"; }

W="$ROOT/.cor"
rm -rf "$W"; mkdir -p "$W/in" "$W/pub"

echo "=== inputs: trx64-ultimate/$ver"
pcurl -o "$W/in/manifest.json" "$API/$ver/manifest.json" || { echo "no package trx64-ultimate/$ver: stage package did not publish it" >&2; exit 1; }
python3 - "$W/in/manifest.json" "$(git -C "$ROOT" rev-parse HEAD)" > "$W/in/files.txt" <<'PY'
import json, sys
m = json.load(open(sys.argv[1]))
if m["trx64_commit"] != sys.argv[2]:
    sys.exit("package commit %s is not the commit of this run %s" % (m["trx64_commit"], sys.argv[2]))
for f in ("c64_basic.bit",):
    print(f, m["files"][f]["sha256"])
PY
while read -r f sum; do
  pcurl -o "$W/in/$f" "$API/$ver/$f"
  [ "$(sha256sum "$W/in/$f" | cut -d' ' -f1)" = "$sum" ] || { echo "$f: SHA-256 differs from the manifest" >&2; exit 1; }
done < "$W/in/files.txt"
echo "inputs match the manifest ($(cut -d' ' -f1 "$W/in/files.txt" | tr '\n' ' '))"

echo "=== SDK"
sh "$T/fetch_sdk.sh" --release

echo "=== trx64u.cor"
sh "$T/pack_cor.sh" --bit "$W/in/c64_basic.bit" --bit-commit "$sha8" --version "$cver" --out "$W/pub/trx64u_$sha8.cor"

# SHA256SUMS of the package version: its lines for earlier .cor files (a rerun) go, ours is added; those earlier files are
# removed from both versions below.
pcurl -o "$W/in/SHA256SUMS" "$API/$ver/SHA256SUMS" || { echo "package $ver has no SHA256SUMS" >&2; exit 1; }
{ grep -v ' trx64u_.*\.cor$' "$W/in/SHA256SUMS" || true; (cd "$W/pub" && sha256sum -- trx64u_*.cor); } > "$W/pub/SHA256SUMS"
for v in "$ver" "$(branch_slug)-latest"; do
  pcurl "$GITHUB_SERVER_URL/api/v1/packages/$OWNER/generic/trx64-ultimate/$v/files" 2>/dev/null \
    | python3 -c 'import json,sys
for r in json.load(sys.stdin):
    if r["name"].startswith("trx64u_") and r["name"].endswith(".cor"): print(r["name"])' 2>/dev/null \
    | while read -r old; do
        [ -e "$W/pub/$old" ] || curl -s -o /dev/null -X DELETE -H "Authorization: token $PACKAGE_TOKEN" "$API/$v/$old" || true
      done || true
done

publish_files "$W/pub"
echo "=== cor done in $(lap): trx64u_$sha8.cor"
