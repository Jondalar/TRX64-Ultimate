#!/bin/sh
# U46 P2-P5: the host test of devrpc.cc (test_devrpc.cc) against the pinned SDK's headers (fetch_sdk.sh first; ci/lint.sh core:trx64u runs it after the
# reverse lint fetched the SDK). The objects and the corever.h pack_cor.sh would write go to a temporary directory.
#   tests/devrpc/run.sh [<sdk dir>]      default: software/trx64u/.sdk/trx64-sdk-<sdk.pin's sdk_version>
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(cd "$HERE/../.." && pwd)"
SDK="${1:-$T/.sdk/trx64-sdk-$(sed -n 's/^sdk_version=//p' "$T/sdk.pin")}"
[ -f "$SDK/include/libapi.h" ] || { echo "tests/devrpc/run.sh: no SDK headers in $SDK (fetch_sdk.sh)" >&2; exit 1; }
O="$(mktemp -d)"
trap 'rm -rf "$O"' EXIT
CC="${CC:-cc}"
CXX="${CXX:-c++}"
V="0.0.0-test+0123abcd"
printf '#define TRX64U_CORE_VERSION "%s"\n' "$V" > "$O/corever.h"
for f in mlib mjson; do
    "$CC" -std=c11 -O1 -w -c -I"$T/trxmon" -o "$O/$f.o" "$T/trxmon/$f.c"
done
"$CC" -std=c11 -O1 -w -c -o "$O/trx_sha256.o" "$T/ring/trx_sha256.c"
"$CXX" -std=c++17 -O1 -Wall -c -I"$SDK/include" -I"$T/monitor" -I"$O" -o "$O/devrpc.o" "$T/monitor/devrpc.cc"
"$CXX" -std=c++17 -O1 -Wall -c -I"$SDK/include" -DTEST_CORE_VERSION="\"$V\"" -o "$O/test.o" "$HERE/test_devrpc.cc"
"$CXX" -o "$O/test_devrpc" "$O/test.o" "$O/devrpc.o" "$O/mlib.o" "$O/mjson.o" "$O/trx_sha256.o"
"$O/test_devrpc"
