#!/bin/sh
# U24 T2: the host test of the monitor socket's gate (test_monsrv_gate.cc) against the pinned SDK's headers (fetch_sdk.sh first; ci/lint.sh core:trx64u
# runs it after the reverse lint fetched the SDK). The objects go to a temporary directory.
#   tests/monsrv/run.sh [<sdk dir>]      default: software/trx64u/.sdk/trx64-sdk-<sdk.pin's sdk_version>
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(cd "$HERE/../.." && pwd)"
SDK="${1:-$T/.sdk/trx64-sdk-$(sed -n 's/^sdk_version=//p' "$T/sdk.pin")}"
[ -f "$SDK/include/libapi.h" ] || { echo "tests/monsrv/run.sh: no SDK headers in $SDK (fetch_sdk.sh)" >&2; exit 1; }
O="$(mktemp -d)"
trap 'rm -rf "$O"' EXIT
CC="${CC:-cc}"
CXX="${CXX:-c++}"
for f in ws mlib mjson; do
    "$CC" -std=c11 -O1 -w -c -I"$T/trxmon" -o "$O/$f.o" "$T/trxmon/$f.c"
done
"$CXX" -std=c++17 -O1 -Wall -Wno-unused-function -c -I"$SDK/include" -I"$T/monitor" -o "$O/monsrv.o" "$T/monitor/monsrv.cc"
"$CXX" -std=c++17 -O1 -Wall -c -I"$SDK/include" -o "$O/test.o" "$HERE/test_monsrv_gate.cc"
"$CXX" -o "$O/test_monsrv_gate" "$O/test.o" "$O/monsrv.o" "$O/ws.o" "$O/mlib.o" "$O/mjson.o"
"$O/test_monsrv_gate"
