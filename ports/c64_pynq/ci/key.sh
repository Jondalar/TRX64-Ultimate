#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The name of this tree's PYNQ-Z2 bitstream entry: pynq-<16 hex digits>, a hash
# over the files the build reads (git's blob names of the index, so the same
# on every machine), the part and the Vivado version. Documentation, the xsdb
# scripts, the module firmware patch and this folder do not move it.
#   ports/c64_pynq/ci/key.sh            prints the name
#   ports/c64_pynq/ci/key.sh --clean    also fails when one of the hashed files differs from the index
set -euo pipefail
root="$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)"
specs=(ports/c64_pynq designs constraints cores vendor/gideon tools/vivado_lib.tcl tools/vendor_gideon.sh tools/patches/gideon
  tools/gen_cart_descriptors.py tools/cart_descriptors
  ':(exclude)designs/*/sim/**' ':(exclude)designs/*/build/**' ':(exclude)ports/*/build/**' ':(exclude)*.md'
  ':(exclude)ports/c64_pynq/scripts/**' ':(exclude)ports/c64_pynq/ci/**' ':(exclude)ports/c64_pynq/arm/**'
  ':(exclude)ports/c64_pynq/esp32/**')
if [ "${1:-}" = "--clean" ]; then
  git -C "$root" diff --quiet -- "${specs[@]}" || { echo "key.sh: hashed files differ from the index (commit or stage them first)" >&2; exit 1; }
fi
key="$( { echo "xc7z020clg400-1 vivado-2024.1"; git -C "$root" ls-files -s -- "${specs[@]}"; } | sha256sum | cut -c1-16)"
[[ "$key" =~ ^[0-9a-f]{16}$ ]] || { echo "key.sh: no key" >&2; exit 1; }
echo "pynq-$key"
