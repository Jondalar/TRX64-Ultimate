#!/bin/sh
# Issue #75: the host test of trex_crt's DUMP and FLASH against cartridge models (test_trexcart.c), with the pinned SDK's headers (fetch_sdk.sh first;
# ci/lint.sh core:trx64u runs it). The objects and the dumped file go to a temporary directory.
#   tests/trexcart/run.sh [<trex_crt source folder>]     default: apps/trex_crt/src       LOGS=1 prints the tools' own log
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(cd "$HERE/../.." && pwd)"
SRC="${1:-$T/apps/trex_crt/src}"
SDK="$T/.sdk/trx64-sdk-$(sed -n 's/^sdk_version=//p' "$T/sdk.pin")"
[ -f "$SDK/include/u2p_app.h" ] || { echo "tests/trexcart/run.sh: no SDK headers in $SDK (fetch_sdk.sh)" >&2; exit 1; }
O="$(mktemp -d)"
trap 'rm -rf "$O"' EXIT
"${CC:-cc}" -std=gnu11 -O1 -w -DHOST_TEST -include "$HERE/drv_host.h" -I"$SDK/include" -I"$SRC" -o "$O/t" "$HERE/test_trexcart.c" \
    "$SRC/cart_base.c" "$SRC/cart_dumper.c" "$SRC/cart_writer.c" "$SRC/cart_screen.c" "$SRC/ui_shim.c" "$SRC/eapi_drivers.c"
"$O/t" "$O" ${LOGS:+v}
