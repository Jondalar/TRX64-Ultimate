#!/bin/sh
# U51: the host test of ring/flashorder.h (test_flash_order.cc). It needs no SDK.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
O="$(mktemp -d)"
trap 'rm -rf "$O"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -Wall -Werror -o "$O/t" "$HERE/test_flash_order.cc"
"$O/t"
