#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""LOAD"$",8 and LIST at CPU speeds 1, 4, 16 and 64 on the board (T29 IEC window, T29-gap check).

    tests/turbo-gideon/iec_board.py DISK.d64 [speed ...]      default: 1 4 16 64; TRX64_HOST as in tests/board.py

Mounts the disk on drive 8, sets Turbo Control = Manual and CPU Speed, resets the machine, waits out the 4.26 s
post-reset hold, types LOAD"$",8 and LIST and reads the screen. The old settings are put back at the end. Exit code 0 = every speed ok.
"""
import os, sys, time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from board import Board  # noqa: E402


def one(b, disk, speed):
    b.set("Turbo Control", "Manual")
    b.set("CPU Speed", str(speed))
    b.mount(disk, unit=8)
    b.reset("soft")
    time.sleep(6.5)                                   # past the 2^22 PHI2 cycle hold (4.26 s) and the boot
    b.wait_ready(10)
    b.type('LOAD"$",8\r')
    bad = lambda r: any("?" in x for x in r)  # noqa: E731
    loaded = lambda r: any(x == "READY." for x in r[next((i for i, y in enumerate(r) if y.startswith('LOAD"$"')), 25) + 1:])  # noqa: E731
    rows = b.wait_screen(lambda r: loaded(r) or bad(r), 20)
    ok_load = loaded(rows) and not bad(rows)
    b.type("LIST\r")
    rows2 = b.wait_screen(lambda r: any("BLOCKS FREE" in x for x in r) or bad(r), 20)
    ok_list = any("BLOCKS FREE" in x for x in rows2)
    print(f"{speed:>2} MHz: LOAD {'ok' if ok_load else 'FAILED'}, LIST {'ok' if ok_list else 'FAILED'}")
    for x in rows2:
        if x:
            print("   |", x)
    return ok_load and ok_list


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    speeds = [int(a) for a in argv[1:]] or [1, 4, 16, 64]
    with Board() as b:
        disk = b.upload(os.path.basename(argv[0]), open(argv[0], "rb").read())
        bad = [s for s in speeds if not one(b, disk, s)]
        b.call("media/unmount", unit=8)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
