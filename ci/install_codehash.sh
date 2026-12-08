#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# PROVENANCE: TRX64U-MultiCore ci/install_codehash.sh (main 701955634, T215; Alex Damhuis' code in both repositories), U31. Changed here: DIR is
# required (MultiCore's default is its install on the builder's cache, which our builds there read on loan, see ci/code_hash.py), and pip runs as
# `python3 -m pip`, so the install is made for the python3 that loads it.
# U31: the pinned tree-sitter install ci/code_hash.py needs (ci/codehash-requirements.txt: the versions decide the hash) into DIR, and the grammars
# of the languages it parses into DIR/grammars (the language pack's own download, made here, so a key run never downloads). ci/code_hash.py finds
# both with CODE_HASH_LIBS=DIR. The tree-sitter wheel is compiled for one Python minor version: DIR serves that python3 only.
# Used by the GitHub-hosted jobs that make a key without an image that carries the libraries (matrix.yml hz_publish, ephemeral-b.yml report) and
# on a Mac. The images carry their own (trx64u-build: /opt/codehash, made by this script in MultiCore's ci/build/Dockerfile; trx64u-sim: the same
# pins installed system-wide). An upgrade of the pins changes keys: decide it with Alex and with MultiCore (the two repositories hash alike).
#   ci/install_codehash.sh DIR
set -euo pipefail
dir="${1:?usage: ci/install_codehash.sh DIR}"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$dir"
python3 -m pip install --no-cache-dir --upgrade --target "$dir" -r "$here/codehash-requirements.txt"
TREE_SITTER_LANGUAGE_PACK_CACHE_DIR="$dir/grammars" PYTHONPATH="$dir" python3 -c \
  "import tree_sitter_language_pack as p; p.download(['verilog','vhdl','c','cpp','python','tcl','bash','toml'])"
echo "code_hash libs in $dir (CODE_HASH_LIBS=$dir; ci/code_hash.py takes the grammars from $dir/grammars)"
