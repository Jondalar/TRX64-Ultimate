#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""TwoMegabyter on the board (T33 §4.2 B2): the test cartridge of build.sh, started
twice from one file. Each start saves one highscore page through Protovision's
flash API; the base applies the flash operations to the image and writes the CRT
back (Save Changed Cartridge = Auto for the run). The second start loads the
written-back file, so its counter is one higher.

    build.sh && tmb_board.py            (TRX64_HOST, see tests/board.py)
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from easyflash_eapi_test import Board, Failure  # noqa: E402

CRT = HERE / "build" / "tmb_test.crt"
NAME = "tmb_test.crt"


def run_once(board, number):
    board.write(0x07E7, [0])
    board.mount(board.paths[NAME])
    if not board.wait(0x07E7, 0xAA, 30):
        raise Failure("run %d: no end marker, $0400: %s" % (number, board.read(0x0400, 4).hex()))
    r = board.read(0x0400, 4)
    print("run %d: bank errors %d, mode errors %d, saves %d, save errors %d" % (number, r[0], r[1], r[2], r[3]))
    if r[0] or r[1] or r[3]:
        raise Failure("run %d: errors %s" % (number, r.hex()))
    return r[2]


def main():
    crt = CRT.read_bytes()
    with Board() as board:
        board.autosave_on()
        board.install(NAME, crt)
        first = run_once(board, 1)
        board.written_back()
        second = run_once(board, 2)
    ok = first == 1 and second == 2
    print("PASS" if ok else "FAILED: counters %d, %d (want 1, 2)" % (first, second))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
