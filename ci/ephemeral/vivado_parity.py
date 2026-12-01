#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""U27: is the Hetzner server's Vivado the builder's? One entry built on the server against the builder's release of the same key.

    ci/ephemeral/vivado_parity.py HZ_DIR BUILDER_DIR

HZ_DIR       the entry c64u-<key> that ci/ephemeral/vivado_build.sh --parity built (bitstreams, wns.txt, key, <design>.utilization.rpt)
BUILDER_DIR  the builder's release <prefix>bit-c64u-<key>: its bitstreams, wns.txt, key, and reports.tar.gz unpacked

Per design: WNS (wns.txt), the utilization of ci/ephemeral/vivado_report.py (Slice LUTs, Slice Registers, Block RAM Tile, DSPs) and the
configuration data after the sync word, byte for byte. Parity, exit 0: the same key, and for every design the same WNS, the same
utilization and the same configuration data but at most 8 bytes in c64_basic, the USR_ACCESS timestamp word of its pins.xdc and the CRC
after it (U20 F-b measured exactly these). Else exit 1. Markdown on stdout.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vivado_report as vr  # noqa: E402  (one reading of wns.txt, the reports and the .bit files)

TIMESTAMPED = {"c64_basic": 8}      # bytes that differ in every build: USR_ACCESS TIMESTAMP and its CRC


def compare(hz, bld):
    rows, ok = [], True
    kh, kb = ((vr.read(os.path.join(d, "key")) or "-").strip() for d in (hz, bld))
    if kh != kb or kh == "-":
        ok = False
    wh, wb = vr.wns(hz), vr.wns(bld)
    for design in vr.DESIGNS:
        uh, ub = vr.util(hz, design), vr.util(bld, design)
        a, b = vr.bitbody(os.path.join(hz, design + ".bit")), vr.bitbody(os.path.join(bld, design + ".bit"))
        if a is None or b is None:
            bits, good_bits = "a bitstream is missing", False
        elif len(a) != len(b):
            bits, good_bits = "length %d against %d" % (len(a), len(b)), False
        else:
            diff = [i for i in range(len(a)) if a[i] != b[i]]
            bits = "equal" if not diff else "%d bytes differ (offsets %s%s)" % (
                len(diff), ", ".join(str(i) for i in diff[:8]), ", ..." if len(diff) > 8 else "")
            good_bits = len(diff) <= TIMESTAMPED.get(design, 0)
        good_wns = design in wh and wh.get(design) == wb.get(design)
        good_util = uh == ub and "-" not in uh.values()
        ok = ok and good_bits and good_wns and good_util
        rows.append((design, wh.get(design, "-"), wb.get(design, "-"), uh, ub, bits, good_wns and good_util and good_bits))
    return ok, kh, kb, rows


def main():
    if len(sys.argv) != 3 or not all(os.path.isdir(d) for d in sys.argv[1:]):
        sys.exit("usage: vivado_parity.py HZ_DIR BUILDER_DIR (both directories)")
    ok, kh, kb, rows = compare(sys.argv[1], sys.argv[2])
    p = print
    p("### Parity: Vivado on this server against the builder's release")
    p()
    p("Key: Hetzner `%s`, builder `%s`%s." % (kh, kb, "" if kh == kb else " (**not the same gateware**)"))
    p()
    p("| design | WNS Hetzner | WNS builder | LUT / FF / BRAM / DSP Hetzner | builder | configuration data after the sync word | same |")
    p("|---|---|---|---|---|---|---|")
    for design, wh, wb, uh, ub, bits, same in rows:
        p("| %s | %s | %s | %s | %s | %s | %s |" % (design, wh, wb, " / ".join(uh[k] for k in vr.UTIL), " / ".join(ub[k] for k in vr.UTIL),
                                                   bits, "yes" if same else "**no**"))
    p()
    p("**Parity: %s.** (c64_basic may differ in 8 bytes: its USR_ACCESS timestamp and the CRC after it.)" % ("yes" if ok else "NO"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
