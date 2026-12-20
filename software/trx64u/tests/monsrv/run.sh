#!/bin/sh
# U24 T2, U46 P1, P1b: the host test of the monitor socket's handshake and gate (test_monsrv_gate.cc) against the pinned SDK's headers (fetch_sdk.sh first;
# ci/lint.sh core:trx64u runs it after the reverse lint fetched the SDK). The objects go to a temporary directory. First a check of the sources: -32001
# means "the board is held" and nothing else (U46 D4), so no source of the monitor library or of trxmon writes the number but rpc.h's RPC_BUSY_CODE,
# and only the busy refusal (monsrv.cc refuse_answer) sends that.
#   tests/monsrv/run.sh [<sdk dir>]      default: software/trx64u/.sdk/trx64-sdk-<sdk.pin's sdk_version>
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(cd "$HERE/../.." && pwd)"
SDK="${1:-$T/.sdk/trx64-sdk-$(sed -n 's/^sdk_version=//p' "$T/sdk.pin")}"
[ -f "$SDK/include/libapi.h" ] || { echo "tests/monsrv/run.sh: no SDK headers in $SDK (fetch_sdk.sh)" >&2; exit 1; }
cd "$T"
n="$(grep -rn -e '-32001' monitor trxmon | grep -v '^trxmon/rpc.h:[0-9]*:#define RPC_BUSY_CODE  *-32001$' || true)"
u="$(grep -rn -w 'RPC_BUSY_CODE' monitor trxmon | grep -v '^trxmon/rpc.h:[0-9]*:#define RPC_BUSY_CODE ' | grep -E -v '^[^:]*:[0-9]*:[[:space:]]*(//|/\*|\*)' || true)"
if [ -n "$n" ] || [ "$(printf '%s\n' "$u" | grep -c .)" -ne 1 ] || ! printf '%s\n' "$u" | grep -q 'ws_refusal(x->h, RPC_BUSY_CODE,'; then
    echo "tests/monsrv/run.sh: -32001 is written or sent outside the busy refusal (U46 D4):" >&2
    printf '%s\n' "$n" "$u" >&2
    exit 1
fi
echo "-32001: only rpc.h's RPC_BUSY_CODE, sent only by the busy refusal"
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
