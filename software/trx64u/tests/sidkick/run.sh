#!/bin/sh
# U56: the host test of base/sid_kick.h (test_sidkick.cc) against a model of the SIDKick pico's configuration mode. It needs no SDK.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
O="$(mktemp -d)"
trap 'rm -rf "$O"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -Wall -Werror -o "$O/t" "$HERE/test_sidkick.cc"
"$O/t"
