#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# U31 (docs/specs/U31-code-hash-keys.md): the pinned libraries of ci/code_hash.py (tree-sitter, its language pack and the grammars, the versions
# of ci/codehash-requirements.txt) for the Vivado builds on the Hetzner server. The keys there are made inside the snapshot's vivado-env:2024.1
# (ci/keys.sh, ci/bitstream.sh), which has Python 3.10, no pip and no such install; the server's own Python is another version. So the server
# takes the install the pipeline's build image carries (/opt/codehash of trx64u-build, Python 3.10, made by ci/install_codehash.sh) by the
# digest below, the one the dispatcher's job runs in (ci/lint.sh checks that every trx64u-build digest of the workflows is this one): the keys
# on the server are made with the libraries the dispatcher's key was made with.
#
#   ci/ephemeral/codehash.sh DIR IMAGE
#       DIR (empty or new) gets a copy of /opt/codehash; then `ci/code_hash.py check` of this tree runs in IMAGE (the Vivado image) with it, as
#       the builds will: a copy that does not load there stops the job here, with code_hash.py's message, not after Vivado. The callers give
#       their docker run the options  -v DIR:/opt/codehash -e CODE_HASH_LIBS=/opt/codehash -e TREE_SITTER_LANGUAGE_PACK_CACHE_DIR=/opt/codehash/grammars
set -euo pipefail
BUILD_IMAGE=ghcr.io/jondalar/trx64u-build@sha256:706a976b56de400970d5af3bac9358d063c1d87defe6a3630d3ed26c5bae0c08
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
die() { echo "codehash.sh: $*" >&2; exit 1; }
[ $# -eq 2 ] || die "usage: codehash.sh DIR IMAGE"
dir=$1 image=$2
mkdir -p "$dir"
[ -z "$(ls -A "$dir")" ] || die "$dir is not empty"
dir="$(cd "$dir" && pwd)"

# the image is public (the pipeline's jobs pull it without credentials); a pull that fails is tried twice more
for i in 1 2 3; do
  docker pull -q "$BUILD_IMAGE" > /dev/null && break
  [ "$i" -lt 3 ] || die "cannot pull $BUILD_IMAGE"
  sleep 10
done
cid=$(docker create "$BUILD_IMAGE")
rc=0
docker cp "$cid:/opt/codehash/." "$dir/" || rc=$?
docker rm -f "$cid" > /dev/null || true
[ "$rc" = 0 ] || die "no /opt/codehash in $BUILD_IMAGE"

docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT:/w" -w /w -v "$dir:/opt/codehash" \
  -e CODE_HASH_LIBS=/opt/codehash -e TREE_SITTER_LANGUAGE_PACK_CACHE_DIR=/opt/codehash/grammars \
  "$image" python3 -I ci/code_hash.py check || die "the code-hash libraries of $BUILD_IMAGE do not load in $image"
echo "code-hash libraries: /opt/codehash of $BUILD_IMAGE, checked in $image" >&2
