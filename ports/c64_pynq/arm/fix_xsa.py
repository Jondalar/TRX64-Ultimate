#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Vivado writes the block design of a project whose top level is Verilog into
the hardware description as REFERENCE_BD, and xsdb's open_hw_design then finds
"no IPI block design hardware handoff files". This marks it as the default
block design.      fix_xsa.py <in.xsa> <out.xsa>
"""
import sys
import zipfile

src, dst = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
    seen = 0
    for item in zin.infolist():
        data = zin.read(item.filename)
        if item.filename == "hwdef.xml":
            seen = data.count(b'BD_TYPE="REFERENCE_BD"')
            data = data.replace(b'BD_TYPE="REFERENCE_BD"', b'BD_TYPE="DEFAULT_BD"')
        zout.writestr(item, data)
assert seen == 1, f"hwdef.xml: {seen} reference block designs"
