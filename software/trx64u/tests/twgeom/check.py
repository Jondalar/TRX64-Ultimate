#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""U47 part 3: the Timewarp still lies where vic_scaler.v shows the live picture, in every HDMI row and scale, pixel for pixel.

  software/trx64u/tests/twgeom/check.py             the check (ci/lint.sh core:trx64u)
  software/trx64u/tests/twgeom/check.py --selftest  the negative controls: each wrong table must fail

The numbers come from the two files the machine uses, not from the generator: the gateware's window from designs/c64_basic/hdmi_modes.vh
(hm_row's hact / vact, hm_geom's hn, hd, vn, vd, xw0, yw0) and the still's place from software/trx64u/ring/twgeom.h. The models:
  - vic_scaler.v (:150-172, :175, :196-210): output pixel xw0 + k of the active line shows VIC column floor(k hn / hd) while that is
    below 400, line yw0 + j VIC line floor(j vn / vd) while below 270 (240 at 60 Hz); everything else is black.
  - the base's screen service (SDK 0.7.0 screensvc.cc show / write_set, ctrl): a buffer of wb x h pixels at x, y, each pixel S x S.
  - the base's grab (video.cc Video::grab, grab_columns, own_picture): buffer column c < gw shows VIC column c x 400 / gw, row r < gh VIC
    line r x rows / gh; twstill.cc copies column gw - 1 into columns gw .. w - 1 and leaves the rest of the buffer black.
The layer shows each buffer pixel as S x S output pixels, and where vic_scaler's step is no multiple of S (720p Fit and Fill, 1080p Fill,
1080p60 Fit's lines, ...) a VIC column's edge can fall inside a buffer pixel: there no plan can follow it (S = 1 would need more than 960
columns), and trx64g's plan (its lut_vx) shows the column of the buffer pixel's first output pixel, as twgeom.h's grab does. So:
  - the rectangle exactly: the still's first and last output pixel and line with a picture are the live picture's, except where the plan's
    last buffer column reaches past the window: there one output pixel shows VIC column 399 where the live picture is black (trx64g the same);
  - inside it, an output pixel may differ only next to a VIC column's / line's edge (closer than S), and only by that one column / line.
Also: wb a multiple of 8 and at most 960 (PX_STRIDE, the base's line buffer), the layer inside the output, and twgeom.h what
tools/hdmi_modes.py gen writes."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
VH = os.path.join(ROOT, "designs/c64_basic/hdmi_modes.vh")
TG = os.path.join(ROOT, "software/trx64u/ring/twgeom.h")
WIN = {0: (400, 270), 1: (400, 240)}
OVERHANG = 1                                   # output pixels past the window that may show column / line 399 (269, 239)


def read_vh(path):
    text = open(path).read()
    rows, geom = {}, {}
    for m, ha, va in re.findall(r"4'd(\d+): hm_row = \{7'd\d+, 4'd\d+, 12'd(\d+), 12'd\d+, 12'd\d+, 12'd\d+, 1'b\d, 11'd(\d+),", text):
        rows[int(m)] = (int(ha), int(va))
    pat = r"\{2'd(\d), 4'd(\d+)\}: hm_geom = \{6'd(\d+), 6'd(\d+), 6'd(\d+), 6'd(\d+), 6'd\d+, 6'd\d+, 12'd(\d+), 11'd(\d+),"
    for sc, m, hn, hd, vn, vd, xw0, yw0 in re.findall(pat, text):
        geom[(int(m), int(sc))] = dict(hn=int(hn), hd=int(hd), vn=int(vn), vd=int(vd), xw0=int(xw0), yw0=int(yw0))
    return rows, geom


def read_tg(path):
    text = open(path).read()
    out = {}
    for line in text.splitlines():
        m = re.match(r"\s*\{ (\{.*\}) \},\s*// (\d+):", line)
        if not m:
            continue
        ents = re.findall(r"\{ ([\d, ]+) \}", m.group(1))
        for sc, e in enumerate(ents):
            v = [int(x) for x in e.split(",")]
            out[(int(m.group(2)), sc)] = dict(zip(("x", "y", "s", "w", "h", "wb", "gw", "gh"), v))
    return out


def live_axis(n_out, x0, num, den, src):
    """vic_scaler.v along one axis: the VIC column / line each output position shows, None for black."""
    out = []
    for p in range(n_out):
        k = p - x0
        v = k * num // den if k >= 0 else None
        out.append(v if v is not None and v < src else None)
    return out


def still_axis(n_out, x0, s, w, wb, g, src):
    """The layer along one axis: buffer index c = (p - x0) / s inside x0 .. x0 + s wb; c < g the grab's c * src / g, g <= c < w a copy of
    g - 1, the rest black; None outside the layer means the layer does not cover it (the live picture shows there, which is black)."""
    out = []
    for p in range(n_out):
        k = p - x0
        if k < 0 or k >= s * wb:
            out.append(None)
            continue
        c = k // s
        if c < g:
            out.append(c * src // g)
        elif c < w:
            out.append((g - 1) * src // g)
        else:
            out.append(None)
    return out


def compare(live, still, s, src, what):
    """The still against the live picture along one axis (the rules in the head of this file). Returns the failures and the number of
    output positions inside the picture that differ at an edge."""
    lv = [p for p in range(len(live)) if live[p] is not None]
    sv = [p for p in range(len(still)) if still[p] is not None]
    errs = []
    if not sv or sv[0] != lv[0]:
        errs.append("%s: the still starts at %s, the live picture at %d" % (what, sv[0] if sv else None, lv[0]))
    if sv and not (lv[-1] <= sv[-1] <= lv[-1] + OVERHANG and all(still[p] == src - 1 for p in range(lv[-1] + 1, sv[-1] + 1))):
        errs.append("%s: the still ends at %d, the live picture at %d" % (what, sv[-1], lv[-1]))
    edge = 0
    for p in lv:
        if still[p] == live[p]:
            continue
        near = any(0 <= q < len(live) and live[q] == still[p] for q in range(p - s + 1, p + s))
        if still[p] is None or abs(still[p] - live[p]) != 1 or not near:
            errs.append("%s: output %d shows %s, the live picture %s (not one column / line at an edge)" % (what, p, still[p], live[p]))
            break
        edge += 1
    return errs, edge


def check(rows, geom, tg, quiet=False):
    errs, n = [], 0
    for (m, sc), g in sorted(geom.items()):
        fam = 1 if m >= 6 else 0
        wpx, wln = WIN[fam]
        ha, va = rows[m]
        t = tg.get((m, sc))
        what = "row %d scale %d" % (m, sc)
        if not t or not t["s"]:
            errs.append("%s: twgeom.h has no entry" % what)
            continue
        if t["wb"] % 8 or t["wb"] > 960 or t["wb"] < t["w"]:
            errs.append("%s: buffer width %d (w %d): not a multiple of 8, above 960 or below w" % (what, t["wb"], t["w"]))
        if t["x"] + t["s"] * t["wb"] > ha or t["y"] + t["s"] * t["h"] > va or t["x"] < 0 or t["y"] < 0:
            errs.append("%s: the layer %dx%d at (%d, %d) leaves the output %dx%d" % (what, t["s"] * t["wb"], t["s"] * t["h"], t["x"], t["y"], ha, va))
        if t["s"] < 1 or t["s"] > 3 or min(t["s"] * t["wb"] // t["wb"], t["s"] * t["h"] // t["h"]) != t["s"]:
            errs.append("%s: factor %d is not what the base's ctrl() gives for %dx%d shown %dx%d" % (what, t["s"], t["wb"], t["h"], t["s"] * t["wb"], t["s"] * t["h"]))
        ec, nc = compare(live_axis(ha, g["xw0"], g["hn"], g["hd"], wpx), still_axis(ha, t["x"], t["s"], t["w"], t["wb"], t["gw"], wpx), t["s"], wpx,
                         what + " columns")
        el, nl = compare(live_axis(va, g["yw0"], g["vn"], g["vd"], wln), still_axis(va, t["y"], t["s"], t["h"], t["h"], t["gh"], wln), t["s"], wln,
                         what + " lines")
        errs += ec + el
        if not quiet and (nc or nl):
            print("  %s: S %d, %d of %d columns and %d of %d lines one VIC column / line off at an edge (the step is no multiple of S)"
                  % (what, t["s"], nc, ha, nl, va))
        n += 1
    if not quiet:
        for e in errs:
            print("FAIL:", e)
    return n, errs


def generated_current():
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import hdmi_modes                                   # noqa: E402
    return open(TG).read() == hdmi_modes.twgeom(hdmi_modes.compute())


def selftest(rows, geom, tg):
    def mut(name, f):
        t2 = {k: dict(v) for k, v in tg.items()}
        f(t2)
        _, e = check(rows, geom, t2, quiet=True)
        print("  mutation %-58s %s" % (name, "caught" if e else "NOT CAUGHT"))
        return bool(e)
    res = [
        mut("1080p50 Fit one factor to the right (x + S)", lambda t: t[(2, 1)].update(x=t[(2, 1)]["x"] + t[(2, 1)]["s"])),
        mut("1080p60 Fit one line down (y + 1)", lambda t: t[(8, 1)].update(y=t[(8, 1)]["y"] + 1)),
        mut("720p50 Fit grabbed at the plan width (gw = w)", lambda t: t[(1, 1)].update(gw=t[(1, 1)]["w"])),
        mut("720p60 Fit buffer width 534 (no multiple of 8)", lambda t: t[(7, 1)].update(wb=534)),
        mut("1080p50 Fill at factor 1", lambda t: t[(2, 2)].update(s=1)),
        mut("576p50 Integer lines grabbed at 485", lambda t: t[(0, 0)].update(gh=485)),
        mut("800x600 Fill missing", lambda t: t.pop((9, 2))),
    ]
    print("selftest: %d of %d mutations caught" % (sum(res), len(res)))
    return 0 if all(res) else 1


def main():
    rows, geom = read_vh(VH)
    tg = read_tg(TG)
    if len(geom) != 21 or len(rows) != 7:
        print("FAIL: hdmi_modes.vh gave %d rows and %d geometries (7 and 21 expected): the parser does not match the file" % (len(rows), len(geom)))
        return 1
    if "--selftest" in sys.argv[1:]:
        return selftest(rows, geom, tg)
    n, errs = check(rows, geom, tg)
    if not generated_current():
        errs.append("twgeom.h is not what tools/hdmi_modes.py gen writes")
        print("FAIL: twgeom.h is not what tools/hdmi_modes.py gen writes")
    if errs:
        return 1
    print("PASS twgeom: %d rows x scales: the still's rectangle is the live picture's to the output pixel (one overhang pixel in 720p Fit), inside it "
          "every pixel the live picture's VIC column and line or one off next to an edge, buffers a multiple of 8 and at most 960 wide, inside the "
          "output, twgeom.h current" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
