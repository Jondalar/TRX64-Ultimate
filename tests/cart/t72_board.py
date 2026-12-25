# SPDX-License-Identifier: GPL-3.0-or-later
"""T72 board check (ADR-0053): REU, Ultimate Audio and UCI are off while a cartridge runs.

    t72_board.py [--selftest]

A real EasyFlash in the port, running at its menu. REU, Ultimate Audio and the Command Interface are set to
Enabled for the run. The lenses do not show what answers at $DF00-$DFFF, so the CPU itself is the probe: the
machine is reset, paused at the menu, a routine at $C800 writes a pattern to the cart RAM $DF80-$DFFB, reads it
back, copies $DF00-$DFFF to $CA00 and ends with BRK; the result is read from C64 RAM. The cartridge flash is
never written ($DE02 only). The game state is lost: the script resets the machine at the end.
Phase 1 (cart in the port): the settings read Enabled; the CPU reads back the pattern at $DF80 (0 of 124
wrong); $DF1D is not $C9 (no UCI).
Then power off, pull the cart, power on (Enter). Phase 2 (no cart; the probe needs RAM-only run, nothing to
write to): $DF1D == $C9 (UCI answers); $DF00 bit 4 set (REU status).
Exit code 1 on any FAILED line. The settings are put back at the end. TRX64_HOST as in tests/board.py.
"""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from board import Board  # noqa: E402

ITEMS = {"RAM Expansion Unit": "Enabled", "Map Ultimate Audio $DF20-DFFF": "Enabled", "Command Interface (UCI)": "Enabled"}
N = 124
PAT = bytes((i * 7 + 0x13) & 0xFF for i in range(N))
TEST = """asm c800 <<T
sei
lda #$87
sta $de02
ldx #0
l1: lda $c900,x
sta $df80,x
inx
cpx #124
bne l1
ldx #0
l2: lda $df80,x
sta $c980,x
inx
cpx #124
bne l2
ldx #0
l3: lda $df00,x
sta $ca00,x
inx
bne l3
brk
T"""

fails = 0


def rec(what, ok, detail=""):
    global fails
    if not ok:
        fails += 1
    print("  %-52s %s%s" % (what, "ok" if ok else "FAILED", "" if ok else "  " + detail))


def set_pc(m):
    o = m("r pc=c800")
    return "pc=$c800" in o.lower() and "mid-instruction" not in o.lower() and "err" not in o.lower()


def reach_boundary(m, entry, reset, sleep):
    """Put the CPU at $C800 (trxmon `r pc=` is refused unless the stop is at an instruction boundary AND the gate is
    shut with the pending update settled: mach_cpu_write, hw_cpu). 1) pause + `z`, up to 6 times, `r pc=` after each;
    with a game running from Ultimax ROMH that did not get there on the board (8 z in a row stayed 'mid-instruction').
    2) The cartridge's first instruction as a known boundary: a breakpoint on the reset-vector target, reset, wait for
    the breakpoint stop, set the PC from there."""
    for _ in range(6):
        if set_pc(m):
            return "pause"
        m("z")
    m("g")
    m("del")
    m("bk %04x" % entry)
    reset()
    for _ in range(20):
        sleep(0.5)
        if "stop breakpoint" in m("r").lower():
            break
    m("del")
    if set_pc(m):
        return "breakpoint"
    raise RuntimeError("no instruction boundary for r pc= (pause+z and breakpoint at $%04X both refused)" % entry)


def probe(b):
    """Run the routine on the CPU; returns (read-back of $DF80.., the 256 bytes $DF00-$DFFF)."""
    m = lambda x: b.rpc.mon(x, timeout=30)  # noqa: E731
    m("g")
    b.reset("soft")
    time.sleep(8)
    m("pause")
    m("obs * del")
    m("del")
    m(TEST)
    vec = b.read(0xFFFC, 2, "cpu")
    reach_boundary(m, vec[0] | (vec[1] << 8), lambda: b.reset("soft"), time.sleep)
    b.write(0xC900, PAT)
    m("bk c82b")
    m("g")
    time.sleep(1.0)
    back, io = b.read(0xC980, N), b.read(0xCA00, 256)
    m("del")
    m("g")
    b.reset("soft")
    return back, io


def settings_enabled(b):
    for key, value in ITEMS.items():
        b.set(key, value)
        rec("setting '%s' reads %s" % (key, value), b.setting(key) == value, b.setting(key))


def phase1(b):
    print("phase 1: cartridge in the port")
    settings_enabled(b)
    back, io = probe(b)
    bad = [k for k in range(N) if back[k] != PAT[k]]
    rec("cart RAM $DF80..: CPU reads back the pattern", not bad, "%d of %d wrong, first %s" % (len(bad), N, bad[:8]))
    rec("UCI off: $DF1D != $C9", io[0x1D] != 0xC9, "$%02X" % io[0x1D])


def phase2(b):
    print("phase 2: no cartridge")
    settings_enabled(b)
    _, io = probe(b)
    rec("UCI identifier $DF1D == $C9", io[0x1D] == 0xC9, "$%02X" % io[0x1D])
    rec("REU status $DF00 bit 4 set", bool(io[0x00] & 0x10), "$%02X" % io[0x00])


def selftest():
    """Offline: the checks against a stub probe."""
    global fails, probe
    probe_ = probe

    class Stub:
        def set(self, key, value):
            pass

        def setting(self, key):
            return "Enabled"

    b = Stub()
    good_io = bytes(256)
    probe = lambda b: (PAT, good_io)  # noqa: E731
    fails = 0
    phase1(b)
    assert fails == 0
    probe = lambda b: (PAT[:5] + b"\x00" + PAT[6:], good_io)  # noqa: E731
    phase1(b)
    assert fails == 1, fails          # one wrong byte
    fails = 0
    probe = lambda b: (PAT, bytes(0x1D) + b"\xc9" + bytes(256 - 0x1E))  # noqa: E731
    phase1(b)
    assert fails == 1, fails          # UCI answers next to a cart
    fails = 0
    probe = lambda b: (b"", bytes([0x10]) + bytes(0x1C) + b"\xc9" + bytes(256 - 0x1E))  # noqa: E731
    phase2(b)
    assert fails == 0, fails
    probe = probe_
    # reach_boundary: boundary found after some z; or only through the breakpoint; or never
    log = []
    stuck = {"n": 0}

    def mk(refuse_until, bp_ok):
        def m(x):
            log.append(x)
            if x.startswith("r pc="):
                stuck["n"] += 1
                if stuck["n"] <= refuse_until or (refuse_until >= 99 and not bp_ok):
                    return "ERR r: mid-instruction: step to the boundary first (z)"
                return "set pc=$c800"
            if x == "r":
                return "ADDR\n stop breakpoint"
            return ""
        return m
    stuck["n"] = 0
    assert reach_boundary(mk(3, True), 0xE000, lambda: None, lambda t: None) == "pause"
    assert log.count("z") == 3 and "bk e000" not in log, log
    log.clear()
    stuck["n"] = 0
    assert reach_boundary(mk(6, True), 0xE000, lambda: log.append("reset"), lambda t: None) == "breakpoint"
    assert "bk e000" in log and log.index("reset") > log.index("bk e000"), log
    stuck["n"] = 0
    try:
        reach_boundary(mk(99, False), 0xE000, lambda: None, lambda t: None)
        raise SystemExit("selftest: reach_boundary must fail when no boundary is reached")
    except RuntimeError:
        pass
    print("selftest: ok")


def main():
    if "--selftest" in sys.argv:
        selftest()
        return 0
    with Board() as b:
        phase1(b)
    input("Power off, pull the cartridge, power on, wait for the C64 screen, then press Enter ")
    with Board() as b:
        phase2(b)
    print("T72 board check: %s" % ("FAILED (%d)" % fails if fails else "all ok"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
