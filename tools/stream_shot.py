#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""load_streams(): the 1541ultimate e2e decoder of the UDP streams (tests/e2e/lib/streams.py), for
designs/c64_basic/sim/check_audio.py. A picture from the board: tests/board.py shot OUT.png.

Set U64_E2E_LIB if the decoder is not in ~/Development/1541ultimate.
"""
import importlib.util
import os
import sys

LIB = os.environ.get("U64_E2E_LIB",
                     os.path.expanduser("~/Development/1541ultimate/tests/e2e/lib/streams.py"))


def load_streams():
    # streams.py imports the e2e test helpers (report, targets) at module
    # level; give it their directories, the module itself is used standalone.
    lib_dir = os.path.dirname(LIB)
    sys.path.insert(0, lib_dir)
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(lib_dir)), "lib"))
    spec = importlib.util.spec_from_file_location("u64_streams", LIB)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod
