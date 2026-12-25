#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Memory lenses on the board (T21 §3.4.1): session/read_memory with lens cpu, cart and rom on an
emulated cartridge, running and paused, against the bytes the simulation's test CRTs hold
(designs/c64_basic/sim/cart/carts.py: every ROM chip is filled with P(bank, half, offset), one value
per 256-byte page).

    carts.py --emit DIR easyflash easyflash_xl     (once, in designs/c64_basic/sim/cart)
    lens_board.py DIR [name ...]                   (default: easyflash easyflash_xl)

Per cartridge: the CRT is started (carts_board.run), then the EasyFlash registers are set (mode 16K, a
bank), and
  - lens cart $8000/$A000/$E000 equal P(bank, half, i)
  - lens cpu $8000/$A000 equal the cartridge (16K mode, $01 = $37), $E000 equals lens rom
and all of it again with the machine paused. TRX64_HOST as in tests/board.py.
"""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import carts_board as cb  # noqa: E402
from board import Board  # noqa: E402


def P(bank, half, off):
    return (bank * 2 + half + (off >> 8) * 37 + 0x11) & 0xFF


def exp(bank, half, n=0x200):
    return bytes(P(bank, half, o) for o in range(n))


fails = 0


def check(what, got, want):
    global fails
    ok = got == want
    if not ok:
        fails += 1
    print("  %-46s %s%s" % (what, "ok" if ok else "FAILED", "" if ok else "\n    got  %s\n    want %s" % (got[:24].hex(), want[:24].hex())))


def checks(b, tag, bank):
    n = 0x200
    check(tag + "lens cart $8000 (ROML)", b.read(0x8000, n, "cart"), exp(bank, 0, n))
    check(tag + "lens cart $A000 (ROMH)", b.read(0xA000, n, "cart"), exp(bank, 1, n))
    check(tag + "lens cart $E000 (ROMH)", b.read(0xE000, n, "cart"), exp(bank, 1, n))
    check(tag + "lens cpu $8000 (16K: ROML)", b.read(0x8000, n, "cpu"), exp(bank, 0, n))
    check(tag + "lens cpu $A000 (16K: ROMH)", b.read(0xA000, n, "cpu"), exp(bank, 1, n))
    check(tag + "lens cpu $E000 = lens rom (KERNAL)", b.read(0xE000, n, "cpu"), b.read(0xE000, n, "rom"))


def one(b, d, name, bank):
    global fails
    print("%s, bank %d" % (name, bank))
    if not cb.run(b, d, name):
        fails += 1
        return
    b.write(0xDE02, [0x07], "io")       # 16K, $01 is $37 under BASIC
    b.write(0xDE00, [bank & 0xFF], "io")
    time.sleep(0.2)
    checks(b, "running: ", bank)
    b.call("debug/pause")
    try:
        checks(b, "paused:  ", bank)
    finally:
        b.call("debug/continue")
    b.write(0xDE00, [0], "io")


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    d = sys.argv[1]
    names = sys.argv[2:] or ["easyflash", "easyflash_xl"]
    banks = {"easyflash": 2, "easyflash_xl": 100}
    with Board() as b:
        b.set("Save Changed Cartridge", "Off")
        for n in names:
            one(b, d, n, banks.get(n, 1))
        b.remove_cart()
    print("all passed" if not fails else "%d failed" % fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
