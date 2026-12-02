#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build trx64u's sub-app against the pinned TRX64 SDK (U18; sdk.pin, fetch_sdk.sh first).
#   software/trx64u/build.sh [trex_crt]        (default: trex_crt)
#   software/trx64u/build.sh --check           (only check the unpacked SDK against sdk.pin)
# The SDK is .sdk/trx64-sdk-<sdk_version>/; its VERSION must name the pinned commit, base API and hashes (a dev build
# and the release of the same version unpack to the same folder).
# Base 4.0 (MultiCore T239.3 D58) loads no library file: our libraries trx64u, ring, monitor and the online search are linked into the app from
# app/toml_b.toml by pack_cor.sh, not built here. What stays a file is the sub-app TREX CRT (apps/trex_crt, MultiCore T239.3 P2-5), which the core
# installs in its folder: it is built in build/trex_crt/ from a copy of its folder with the SDK's mk/app.mk; its Makefile makes the driver table of
# c64_basic's TOML A (gateware/c64_basic.toml, passed as GATEWARE) with the SDK's descrec.py (api.md 6.17). Softboot is not built here (Alex,
# 2026-11-24, and U20 D22: not ours to ship). In the build image (riscv32-unknown-elf-g++ on PATH) it runs make directly; elsewhere it runs itself in
# the u64-build-env container.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
pin() { sed -n "s/^$1=//p" "$HERE/sdk.pin"; }
VER="$(pin sdk_version)"
SDK="$HERE/.sdk/trx64-sdk-$VER"
if [ ! -f "$SDK/VERSION" ]; then
    echo "build.sh: no SDK $VER in $HERE/.sdk: run fetch_sdk.sh <tarball> first" >&2
    exit 1
fi
# VERSION's keys against the pin's: sdk, base_api, abi_major, api_headers_sha256, commit, base_archive_sha256.
for kv in "sdk sdk_version" "base_api base_api" "abi_major abi_major" "api_headers_sha256 api_headers_sha256" \
          "commit source_commit" "base_archive_sha256 base_archive_sha256"; do
    k="${kv% *}"; p="${kv#* }"
    have="$(sed -n "s/^$k //p" "$SDK/VERSION")"
    if [ "$have" != "$(pin "$p")" ]; then
        echo "build.sh: $SDK/VERSION has $k '$have', sdk.pin's $p is '$(pin "$p")': run fetch_sdk.sh <tarball>" >&2
        exit 1
    fi
done
if [ "${1:-}" = --check ]; then
    exit 0
fi
if ! command -v riscv32-unknown-elf-g++ >/dev/null 2>&1; then
    exec container run --rm --name "trx64u-build-$$" --rosetta --arch amd64 -v "$ROOT:/trx" -w /trx u64-build-env \
        sh /trx/software/trx64u/build.sh "$@"
fi
LIBS="${*:-trex_crt}"
rc=0
for lib in $LIBS; do
    case "$lib" in
        trex_crt) src="apps/$lib" ;;
        *) echo "build.sh: no sub-app $lib (base 4.0: the libraries are linked into the app by pack_cor.sh)" >&2; exit 1 ;;
    esac
    B="$HERE/build/$lib"
    # app.mk tracks no header (no .d files): the sub-app is built from a clean copy each time
    rm -rf "$B"
    mkdir -p "$B"
    cp -Rp "$HERE/$src/." "$B/"
    echo "== $lib"
    make -C "$B" SDK="$SDK" GATEWARE="$HERE/gateware" RV_PREFIX=riscv32-unknown-elf- || rc=1
done
exit $rc
