#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# tests/cart: cartridge flash and EEPROM write-back on the board, over the RPC (tests/board.py:
# TRX64_HOST and the token).
#   tests/run_cart_tests.sh [easyflash_eapi] [flash_amd] [gmod2_eeprom]   (default: all)
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
tests=("$@")
[[ ${#tests[@]} -eq 0 ]] && tests=(easyflash_eapi flash_amd gmod2_eeprom)
status=0
for t in "${tests[@]}"; do
    echo "== $t"
    python3 "$HERE/cart/${t}_test.py" run || status=1
done
exit $status
