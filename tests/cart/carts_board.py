#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The cartridge-type tests of the simulation (designs/c64_basic/sim/cart/carts.py)
on the board (T33 §4.2 B1/B3): every CRT is uploaded and started over the RPC
(tests/board.py), and its result block ($0400.., done when $07E7 = $AA) compared
with what the simulation expects.

    carts.py --emit DIR [name ...]          (once, in designs/c64_basic/sim/cart)
    carts_board.py DIR [name ...]

Every run uploads the CRT again: a flash test changes its image, and the base
writes it back when "Save Changed Cartridge" says so.
"""
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from board import Board, TrxmonError  # noqa: E402


def run(b, d, name, timeout=20.0):
    if name.startswith("easyflash3"):
        timeout = 90.0                      # an 8 MiB CRT, and the menu start's reset
    crt = open(os.path.join(d, name + ".crt"), "rb").read()
    want = bytes.fromhex(open(os.path.join(d, name + ".expect")).read().strip())
    path = b.upload(name + ".crt", crt)
    b.write(0x07E7, [0])
    try:
        b.mount(path)
    except TrxmonError as e:
        print("%-14s FAILED: %s" % (name, e))
        return False
    if not b.wait(0x07E7, 0xAA, timeout):
        print("%-14s FAILED: no end marker; $0400: %s" % (name, b.read(0x0400, len(want) or 16).hex()))
        return False
    got = b.read(0x0400, len(want))
    ok = got == want
    print("%-14s %s" % (name, "ok" if ok else "FAILED\n  got  %s\n  want %s" % (got.hex(), want.hex())))
    return ok


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    d = sys.argv[1]
    names = sys.argv[2:] or sorted(f[:-4] for f in os.listdir(d) if f.endswith(".crt"))
    with Board() as b:
        b.set("Save Changed Cartridge", "Off")
        bad = [n for n in names if not run(b, d, n)]
        b.remove_cart()
    print("all passed" if not bad else "failed: " + " ".join(bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
