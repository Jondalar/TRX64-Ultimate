#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""T40 on the board: the setting System Mode switched (the old value is put back at the end).

    tests/t40_modes.py [modes ...]      default: PAL NTSC PAL-60 NTSC-50 PAL

For every mode, while a probe at $C000 runs (started once, with SYS 49152):
  - the VIC's chip, cycles per line and lines per frame as ping names them
    are printed;
  - the probe goes on (its loop counter), the KERNAL's jiffy clock runs, and
    $D011/$D018/$D020 as the probe last copied them are what they were;
  - SID voice 1 (triangle, frequency register 0x1CD6 = 440 Hz at PAL's phi2)
    in the audio stream: the pitch follows phi2 (x 1.038 at 60 Hz modes);
  - one frame of the video stream: its height (272 at 50 Hz, 240 at 60 Hz).
TRX64_HOST as in tests/board.py; numpy for the pitch.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board import Board  # noqa: E402

FS = 48003.07                       # our audio frame rate (T25.3, mode independent)
PHI2 = {"PAL": 50e6 * 56.75 / 90 / 32, "NTSC": 50e6 * 47.125 / 72 / 32,
        "PAL-60": 50e6 * 43.25 / 66 / 32, "NTSC-50": 50e6 * 35.375 / 56 / 32}
SID_F = 0x1CD6
V60 = {"NTSC", "PAL-60"}
SID = 0xD400

PROBE = bytes([
    0xA9, 0x00, 0x8D, 0x0B, 0xDC, 0x8D, 0x0A, 0xDC, 0x8D, 0x09, 0xDC, 0x8D, 0x08, 0xDC,
    0xAD, 0x08, 0xDC, 0x8D, 0x00, 0xC1, 0xAD, 0x09, 0xDC, 0x8D, 0x01, 0xC1,
    0xEE, 0x02, 0xC1, 0xD0, 0x03, 0xEE, 0x03, 0xC1,
    0xAD, 0x18, 0xD0, 0x8D, 0x04, 0xC1, 0xAD, 0x20, 0xD0, 0x8D, 0x05, 0xC1,
    0xAD, 0x11, 0xD0, 0x29, 0x7F, 0x8D, 0x06, 0xC1, 0x4C, 0x0E, 0xC0])


def pitch(b, seconds=1.0):
    import numpy as np
    with b.stream("audio") as s:
        pcm, _ = s.record(seconds)
    x = np.frombuffer(pcm, dtype="<i2")[0::2].astype(float)
    x -= x.mean()
    spec = np.abs(np.fft.rfft(x * np.hanning(len(x)), n=1 << 20))
    k = int(np.argmax(spec[1:])) + 1
    return k * FS / (1 << 20)


def main(b, modes):
    fails = 0
    b.remove_cart()
    if not b.wait_ready():
        print("no READY.")
        return 1
    b.write(0xC000, PROBE)
    b.type("SYS49152\r")
    time.sleep(1.0)
    regs0 = b.read(0xC104, 3)
    # SID voice 1: triangle at SID_F, full volume, sustain
    b.write(SID, [SID_F & 0xFF, SID_F >> 8, 0, 0, 0x11, 0x00, 0xF0], "io")
    b.write(SID + 0x18, [0x0F], "io")
    for m in modes:
        t0 = time.time()
        b.set("System Mode", m)
        time.sleep(2.0)
        v = b.call("ping")["device"]["video"]
        print("== %s: %s, %d cycles x %d lines" % (m, v["chip"], v["cyclesPerLine"], v["linesPerFrame"]))
        j0, l0 = b.read(0xA2, 1)[0], b.read(0xC103, 1)[0]
        time.sleep(1.0)
        j1, l1 = b.read(0xA2, 1)[0], b.read(0xC103, 1)[0]
        regs = b.read(0xC104, 3)
        f = pitch(b)
        want = SID_F * PHI2[m] / 2 ** 24
        height = b.picture()[1]
        print(f"jiffies/s {(j1 - j0) & 0xFF}, probe loop +{(l1 - l0) & 0xFF}, VIC regs {regs.hex()} (was {regs0.hex()}), "
              f"SID {f:.1f} Hz (want {want:.1f}), picture {height} lines  [{time.time() - t0:.1f} s]")
        ok = ((j1 - j0) & 0xFF) > 40 and ((l1 - l0) & 0xFF) and regs == regs0 and abs(f / want - 1) < 0.003 \
            and height == (240 if m in V60 else 272)
        if not ok:
            fails += 1
            print("FAIL")
    b.write(SID + 0x18, [0], "io")
    print("PASS" if not fails else f"FAIL {fails}")
    return 1 if fails else 0


if __name__ == "__main__":
    with Board() as board:
        rc = main(board, sys.argv[1:] or ["PAL", "NTSC", "PAL-60", "NTSC-50", "PAL"])
    sys.exit(rc)
