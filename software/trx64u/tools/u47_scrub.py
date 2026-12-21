# SPDX-License-Identifier: GPL-3.0-or-later
# U47 (issue #58): what tools/emu_ops.py's scrub checks need besides ue2emu: the generated test program (no game data), as a PRG and as an EasyFlash
# CRT, the picture it draws in each frame (the model), a reader for ue2emu's PNG and WAV files, and the classification of a picture into C64 colours.
#
# The program: a multicolour bitmap in VIC bank 1 (bitmap $6000, screen $4400) over cell rows 0-16, text (screen $4800, charset $5000) over rows
# 17-24 by a raster IRQ split (line 183 waits for 186 and sets text mode, line 251 does the frame's work and sets bitmap mode again), a frame counter
# whose 16 bits show in cell row 0 (screen colour $7A set, $25 clear) and in text row 20 ($A0 set, $20 clear), a block in cell row 12 that moves
# one cell per frame, a border colour per frame from a table without white and light blue, and SID voice 1 playing a steady sawtooth. The EasyFlash
# variant keeps the counter in the cartridge RAM ($DF00/$DF01), selects ROML bank (counter & 3) every frame, calls that bank's routine at $8000,
# which copies its pattern into cell row 8 (cells 0-4), and the split at line 186 sets the text background ($D021) from a byte of the bank in place.
# Two more raster IRQs only move the compare on: line 251 sets it to 300, line 300 to 8, line 8 to 183. So from line 8 to line 300 the VIC's raster
# compare is not the one a frame start has (8): a scrub step that keeps the compare of a freeze in those lines runs its frame without the split
# (the compare is a write-only register, no ring block carries it).
import struct
import zlib

BORDER = (0, 2, 4, 5, 6, 8, 9, 11)          # the border colour of a frame: counter & 7; no white (1), no light blue (14)
EF_PAT = (0x55, 0xAA, 0xFF, 0x00)           # the bitmap byte bank n's routine copies (multicolour: screen high, screen low, colour RAM, background)
EF_BG = (2, 5, 8, 11)                       # the text background bank n gives the split
# u64cfg.cc default_colors (the still's palette when the person set none), the colours classify() knows
PALETTE = ((0x00, 0x00, 0x00), (0xF7, 0xF7, 0xF7), (0x8D, 0x2F, 0x34), (0x6A, 0xD4, 0xCD), (0x98, 0x35, 0xA4), (0x4C, 0xB4, 0x42),
           (0x2C, 0x29, 0xB1), (0xEF, 0xEF, 0x5D), (0x98, 0x4E, 0x20), (0x5B, 0x38, 0x00), (0xD1, 0x67, 0x6D), (0x4A, 0x4A, 0x4A),
           (0x7B, 0x7B, 0x7B), (0x9F, 0xEF, 0x93), (0x6D, 0x6A, 0xEF), (0xB2, 0xB2, 0xB2))
TOLERANCE = 24                              # max channel difference to a palette colour: ue2emu's scaler shows Colodore, the still the palette above


# ---- a small 6502 assembler: one instruction or directive per line, labels end in ':', numbers $hex or decimal, <label / >label -------------
OPS = {
    "adc": {"imm": 0x69, "zp": 0x65}, "and": {"imm": 0x29}, "asl": {"acc": 0x0A}, "bcc": {"rel": 0x90}, "bne": {"rel": 0xD0},
    "bpl": {"rel": 0x10}, "clc": {"imp": 0x18}, "cld": {"imp": 0xD8}, "cli": {"imp": 0x58}, "cmp": {"imm": 0xC9, "abs": 0xCD},
    "cpx": {"imm": 0xE0}, "dex": {"imp": 0xCA}, "dey": {"imp": 0x88}, "sbc": {"imm": 0xE9}, "sec": {"imp": 0x38},
    "inc": {"zp": 0xE6, "abs": 0xEE}, "inx": {"imp": 0xE8}, "iny": {"imp": 0xC8}, "jmp": {"abs": 0x4C}, "jsr": {"abs": 0x20},
    "lda": {"imm": 0xA9, "zp": 0xA5, "abs": 0xAD, "absx": 0xBD}, "ldx": {"imm": 0xA2, "zp": 0xA6}, "ldy": {"imm": 0xA0}, "sty": {"zp": 0x84},
    "lsr": {"acc": 0x4A, "zp": 0x46}, "ora": {"imm": 0x09}, "ror": {"zp": 0x66}, "rts": {"imp": 0x60}, "sei": {"imp": 0x78},
    "sta": {"zp": 0x85, "abs": 0x8D, "absx": 0x9D, "indy": 0x91}, "stx": {"zp": 0x86}, "tax": {"imp": 0xAA}, "txa": {"imp": 0x8A},
    "txs": {"imp": 0x9A}, "tya": {"imp": 0x98},
}


def assemble(src, org, labels=None):
    """The bytes of `src` from `org`; two passes, labels before their use or after. `labels`: a dict that gets the labels' addresses."""
    labels = {} if labels is None else labels

    def val(t, final):
        t = t.strip()
        if t[0] in "<>":
            v = val(t[1:], final)
            return v & 0xFF if t[0] == "<" else v >> 8
        if "+" in t:
            a, b = t.split("+", 1)
            return val(a, final) + val(b, final)
        if t[0] == "$":
            return int(t[1:], 16)
        if t[0].isdigit():
            return int(t)
        if t in labels:
            return labels[t]
        if final:
            raise ValueError("u47_scrub: unknown label %s" % t)
        return 0

    for final in (False, True):
        out, pc = bytearray(), org
        for raw in src.splitlines():
            line = raw.split(";", 1)[0].strip()
            if not line:
                continue
            if line.endswith(":"):
                labels[line[:-1]] = pc
                continue
            op, _, arg = line.partition(" ")
            arg = arg.strip()
            if op == ".byte":
                data = bytes(val(x, final) & 0xFF for x in arg.split(","))
            elif op == ".word":
                data = b"".join(struct.pack("<H", val(x, final) & 0xFFFF) for x in arg.split(","))
            elif op == ".text":
                data = arg.strip('"').encode("ascii")
            else:
                modes = OPS[op]
                if not arg:
                    data = bytes([modes["imp"] if "imp" in modes else modes["acc"]])
                elif arg[0] == "#":
                    data = bytes([modes["imm"], val(arg[1:], final) & 0xFF])
                elif "rel" in modes:
                    d = val(arg, final) - (pc + 2)
                    if final and not -128 <= d <= 127:
                        raise ValueError("u47_scrub: branch out of range: %s" % raw)
                    data = bytes([modes["rel"], d & 0xFF])
                elif arg.startswith("(") and arg.endswith("),y"):
                    data = bytes([modes["indy"], val(arg[1:-3], final)])
                elif arg.endswith(",x"):
                    data = bytes([modes["absx"]]) + struct.pack("<H", val(arg[:-2], final))
                else:
                    v = val(arg, final)
                    if "zp" in modes and v < 0x100 and (arg[0] == "$" and len(arg) <= 3 or "abs" not in modes):
                        data = bytes([modes["zp"], v])
                    else:
                        data = bytes([modes["abs"]]) + struct.pack("<H", v)
            out += data
            pc += len(data)
    return bytes(out)


def main_source(ef):
    """The program from $0810. `ef`: the EasyFlash variant (counter in $DF00/$DF01, the bank's routine and background)."""
    cnt_lo, cnt_hi = ("$df00", "$df01") if ef else ("$fd", "$fe")
    bank = """
        lda %s
        and #3
        sta $de00               ; ROML bank counter & 3
        jsr $8000               ; its routine: its pattern into cell row 8
""" % cnt_lo if ef else ""
    split_bg = """
        lda $8128               ; the text background: a byte of the bank in place
        sta $d021
""" if ef else ""
    return """
        sei
        lda #$7f
        sta $dc0d               ; CIA 1 IRQs off
        lda $dc0d
        lda #0
        sta $fb
        lda #$60
        sta $fc
        ldy #0
        lda #$1b                ; the bitmap $6000-$7FFF: $1B
fill1:
        sta ($fb),y
        iny
        bne fill1
        inc $fc
        ldx $fc
        cpx #$80
        bne fill1
        lda #$50
        sta $fc
        lda #0                  ; the charset $5000-$57FF: 0, glyph $A0 solid
fill2:
        sta ($fb),y
        iny
        bne fill2
        inc $fc
        ldx $fc
        cpx #$58
        bne fill2
        ldx #7
        lda #$ff
fill3:
        sta $5500,x
        dex
        bpl fill3
        ldx #0
fill4:
        lda #$25                ; the bitmap's screen $4400: $25
        sta $4400,x
        sta $4500,x
        sta $4600,x
        sta $4700,x
        lda #6                  ; colour RAM 6, cell row 12 7, text rows 17-24 13
        sta $d800,x
        sta $d900,x
        sta $da00,x
        sta $db00,x
        inx
        bne fill4
        ldx #39
        lda #7
fill5:
        sta $d9e0,x
        dex
        bpl fill5
        ldx #0
fill6:
        lda #13
        sta $daa8,x             ; colour RAM of text rows 17-24 ($D800 + 680)
        sta $db48,x
        ldy #17                 ; the checker: (row + column) & 1; offset 680 + x is row 17 + x / 40, column x mod 40
        txa
        jsr parity
        sta $4aa8,x             ; the text screen $4800 + 680
        ldy #21
        txa
        jsr parity
        sta $4b48,x
        inx
        cpx #160
        bne fill6
        lda $dd00
        and #$fc
        ora #$02
        sta $dd00               ; VIC bank 1
        lda #$3b
        sta $d011
        lda #$18
        sta $d016
        sta $d018
        lda #0
        sta $d021
        lda #$45                ; SID voice 1: sawtooth $1D45, sustain 15, gate, volume 15
        sta $d400
        lda #$1d
        sta $d401
        lda #0
        sta $d405
        lda #$f0
        sta $d406
        lda #$21
        sta $d404
        lda #$0f
        sta $d418
        lda #0
        sta %(lo)s
        sta %(hi)s
        sta $04
        lda #<irq0
        sta $0314
        lda #>irq0
        sta $0315
        lda #8
        sta $d012
        lda #1
        sta $d01a
        sta $d019
        cli
idle:
        jmp idle

parity:                         ; A = 0..159 cells from the start of row Y -> $A0 where (row + column) is odd, else $20; X kept
        sty $06                 ; row
par1:
        cmp #40
        bcc par2
        sec
        sbc #40
        inc $06
        jmp par1
par2:
        clc
        adc $06                 ; row + column
        and #1
        cmp #1
        bne par3
        lda #$a0
        rts
par3:
        lda #$20
        rts

irq0:                           ; line 8: the compare to 183
        lda #<irq1
        sta $0314
        lda #>irq1
        sta $0315
        lda #183
        sta $d012
        lda #1
        sta $d019
        jmp $ea81

irq3:                           ; line 300: the compare to 8 ($D011 as line 251 set it, raster bit 8 clear)
        lda #$3b
        sta $d011
        lda #8
        sta $d012
        lda #<irq0
        sta $0314
        lda #>irq0
        sta $0315
        lda #1
        sta $d019
        jmp $ea81

irq1:                           ; line 183: wait for 186, then text mode
        lda #186
wait1:
        cmp $d012
        bne wait1
        lda #$1b
        sta $d011
        lda #$08
        sta $d016
        lda #$24
        sta $d018
%(split)s
        lda #<irq2
        sta $0314
        lda #>irq2
        sta $0315
        lda #251
        sta $d012
        lda #1
        sta $d019
        jmp $ea81

irq2:                           ; line 251: the frame's work, bitmap mode for the next frame
        inc %(lo)s
        bne irq2a
        inc %(hi)s
irq2a:
        lda %(lo)s
        and #7
        tax
        lda btab,x
        sta $d020               ; on line 252 (the model's border), so before the bank's routine
        lda #0
        sta $d021
        lda #$3b
        sta $d011
        lda #$18
        sta $d016
        sta $d018
%(bank)s        lda %(lo)s
        sta $02
        lda %(hi)s
        sta $03
        ldx #0
bits:
        ldy #$25
        lda #$20
        sta $05
        lsr $03
        ror $02
        bcc bits1
        ldy #$7a
        lda #$a0
        sta $05
bits1:
        tya
        sta $4400,x             ; cell row 0
        lda $05
        sta $4b20,x             ; text row 20 ($4800 + 800)
        inx
        cpx #16
        bne bits
        jsr ptr
        ldy #7
        lda #$1b
erase:
        sta ($06),y
        dey
        bpl erase
        ldx $04
        inx
        cpx #40
        bne nowrap
        ldx #0
nowrap:
        stx $04
        jsr ptr
        ldy #7
        lda #$ff
draw:
        sta ($06),y
        dey
        bpl draw
        lda #<irq3
        sta $0314
        lda #>irq3
        sta $0315
        lda #$2c                ; the compare to 300 ($12C): $D011 bit 7 is its bit 8, the rest as set above
        sta $d012
        lda #$bb
        sta $d011
        lda #1
        sta $d019
        jmp $ea81

ptr:                            ; ($06) = $6F00 + 8 * column ($04): the block's cell in row 12
        lda $04
        asl
        asl
        asl
        sta $06
        lda #$6f
        adc #0
        sta $07
        rts

btab:
        .byte 0, 2, 4, 5, 6, 8, 9, 11
""" % {"lo": cnt_lo, "hi": cnt_hi, "bank": bank, "split": split_bg}


def program(ef):
    """The main program's bytes, loaded at $0801: the BASIC line 10 SYS2064, then the code from $0810."""
    stub = bytes([0x0B, 0x08, 10, 0, 0x9E]) + b"2064" + bytes([0, 0, 0])
    stub += bytes(0x0810 - 0x0801 - len(stub))
    return stub + assemble(main_source(ef), 0x0810)


def prg():
    """The PRG variant (load address $0801)."""
    return struct.pack("<H", 0x0801) + program(False)


def label(name, ef=False):
    """The address of a label of the main program (the PRG's, or the EasyFlash variant's)."""
    labels = {}
    assemble(main_source(ef), 0x0810, labels)
    return labels[name]


EF_BOOT = """
        sei
        cld
        ldx #$ff
        txs
        lda #$2f
        sta $00
        lda #$37
        sta $01
        lda #$3f
        sta $dd02
        lda #$97
        sta $dd00
        ldx #0
copy:
        lda STUB,x              ; the stub into $0340: it leaves Ultimax, where this code is the only ROM
        sta $0340,x
        inx
        cpx #STUBLEN
        bne copy
        jmp $0340
"""

EF_STUB = """
        lda #$07
        sta $de02               ; 16K mode: ROML $8000, ROMH $A000, KERNAL $E000
        ldx #0
copy:
        lda $a400,x             ; the program at ROMH + $0400 to $0801
        sta $0801,x
        lda $a500,x
        sta $0901,x
        lda $a600,x
        sta $0a01,x
        lda $a700,x
        sta $0b01,x
        lda $a800,x
        sta $0c01,x
        lda $a900,x
        sta $0d01,x
        inx
        bne copy
        jmp $0810
"""

EF_ROUTINE = """
        ldx #39
copy:
        lda $8100,x
        sta $6a00,x             ; cell row 8, cells 0-4
        dex
        bpl copy
        rts
"""


def crt():
    """The EasyFlash variant: CRT type 32; bank 0 ROMH boots (Ultimax at $E000) and holds the program at offset $0400, ROML banks 0-3 the routine,
    the pattern at $8100 and the text background at $8128."""
    stub = assemble(EF_STUB, 0x0340)
    head = len(assemble(EF_BOOT.replace("STUB,x", "$e000,x").replace("STUBLEN", "0"), 0xE000))
    boot = assemble(EF_BOOT.replace("STUB,x", "$%04x,x" % (0xE000 + head)).replace("STUBLEN", str(len(stub))), 0xE000) + stub
    main = program(True)
    if len(main) > 6 * 256:
        raise ValueError("u47_scrub: the program is longer than the stub copies")
    romh = bytearray(b"\xff" * 0x2000)
    romh[0:len(boot)] = boot
    romh[0x400:0x400 + len(main)] = main
    romh[0x1FFA:0x2000] = struct.pack("<HHH", 0xE000, 0xE000, 0xE000)
    routine = assemble(EF_ROUTINE, 0x8000)

    def roml(n):
        d = bytearray(b"\xff" * 0x2000)
        d[0:len(routine)] = routine
        d[0x100:0x128] = bytes([EF_PAT[n]]) * 40
        d[0x128] = EF_BG[n]
        return bytes(d)

    def chip(n, addr, data):
        return b"CHIP" + struct.pack(">IHHHH", 0x10 + len(data), 2, n, addr, len(data)) + data

    head = b"C64 CARTRIDGE   " + struct.pack(">IHHBB", 0x40, 0x0100, 32, 1, 0) + bytes(6) + b"U47 SCRUB TEST".ljust(32, b"\0")
    out = head + chip(0, 0x8000, roml(0)) + chip(0, 0xA000, bytes(romh))
    for n in (1, 2, 3):
        out += chip(n, 0x8000, roml(n))
    return out


# ---- the picture a frame shows -------------------------------------------------------------------------------------------------------------
# The window both pictures show: 400 x 270 VIC pixels, raster lines 16-285, pixel x 0 at the window's left (the display area at x 40-359, lines
# 51-250). A frame "with counter c" is one whose cell row 0 shows c: the IRQ at line 251 of the frame before counted to c and drew it.
SPLIT_LINES = (186, 251)                    # the program writes the VIC in the middle of these lines: not compared


def model(c, ef):
    """The 400 x 270 colour indices of the frame with counter c."""
    g = []
    for y in range(270):
        line = 16 + y
        row = [BORDER[c & 7] if line < 251 else BORDER[(c + 1) & 7]] * 400
        if 51 <= line < 187:
            cy = (line - 51) // 8
            for cx in range(40):
                scr = 0x7A if cy == 0 and cx < 16 and (c >> cx) & 1 else 0x25
                colram = 7 if cy == 12 else 6
                pat = 0x1B
                if cy == 12 and cx == c % 40:
                    pat = 0xFF
                if ef and cy == 8 and cx < 5:
                    pat = EF_PAT[c & 3]
                for px in range(4):
                    v = (0, scr >> 4, scr & 15, colram)[(pat >> (6 - 2 * px)) & 3]
                    row[40 + 8 * cx + 2 * px] = row[41 + 8 * cx + 2 * px] = v
        elif 187 <= line < 251:
            cy = (line - 51) // 8
            bg = EF_BG[c & 3] if ef else 0
            for cx in range(40):
                on = (c >> cx) & 1 if cy == 20 and cx < 16 else (cy + cx) & 1
                for k in range(8):
                    row[40 + 8 * cx + k] = 13 if on else bg
        g.append(row)
    return g


def png_read(path):
    """(width, height, bytes per pixel, pixels) of an 8 bit RGB or RGBA PNG (ue2emu's `png`)."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("u47_scrub: %s is no PNG" % path)
    pos, idat, w, h, bpp = 8, b"", 0, 0, 3
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            if depth != 8 or ctype not in (2, 6):
                raise ValueError("u47_scrub: %s: depth %d colour type %d" % (path, depth, ctype))
            bpp = 3 if ctype == 2 else 4
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    out = bytearray(h * stride)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        if f == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 255
        elif f == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride):
                line[i] = (line[i] + (((line[i - bpp] if i >= bpp else 0) + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b, c = prev[i], (prev[i - bpp] if i >= bpp else 0)
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return w, h, bpp, bytes(out)


def classify(rgb):
    """The palette index whose colour is within TOLERANCE on every channel, else -1."""
    best, bi = None, -1
    for i, c in enumerate(PALETTE):
        d = max(abs(rgb[0] - c[0]), abs(rgb[1] - c[1]), abs(rgb[2] - c[2]))
        if best is None or d < best:
            best, bi = d, i
    return bi if best <= TOLERANCE else -1


class Pic:
    def __init__(self, path):
        self.w, self.h, self.bpp, self.px = png_read(path)
        self.cache = {}

    def rgb(self, x, y):
        o = (y * self.w + x) * self.bpp
        return self.px[o], self.px[o + 1], self.px[o + 2]

    def idx(self, x, y):
        c = self.rgb(x, y)
        k = self.cache.get(c)
        if k is None:
            k = self.cache[c] = classify(c)
        return k

    def white_rows(self):
        """The output rows with a pure white (FFFFFF) pixel. No colour of the test program is white, and the palettes' white is F7F7F7 (the still)."""
        rows = []
        for y in range(self.h):
            o = y * self.w * self.bpp
            for x in range(0, self.w * self.bpp, self.bpp * 4):
                if self.px[o + x] == 0xFF and self.px[o + x + 1] == 0xFF and self.px[o + x + 2] == 0xFF:
                    rows.append(y)
                    break
        return rows


def rect(pic, level=24):
    """U47 part 3: the bounding box (left, right, top, bottom) of the output pixels that are not black (a channel above `level`), None when all are.
    Outside vic_scaler.v's window the output is black (000000), so on a frame whose border colours are not black this is the picture's rectangle."""
    tbl = bytes(0 if v <= level else 1 for v in range(256))
    stride = pic.w * pic.bpp
    left = right = top = bottom = None
    for y in range(pic.h):
        row = bytearray(pic.px[y * stride:(y + 1) * stride])
        if pic.bpp == 4:
            row[3::4] = bytes(pic.w)                                  # the alpha channel is no colour
        row = bytes(row).translate(tbl)
        a = row.find(1)
        if a < 0:
            continue
        z = row.rfind(1)
        top = y if top is None else top
        bottom = y
        left = a // pic.bpp if left is None else min(left, a // pic.bpp)
        right = z // pic.bpp if right is None else max(right, z // pic.bpp)
    return None if top is None else (left, right, top, bottom)


def edge_diff(a, b, r, width=8, y_skip=()):
    """U47 part 3: the output pixels around the four edges of rectangle r = (left, right, top, bottom) where pictures a and b differ in colour: the
    columns left - width .. left + width - 1 and right - width + 1 .. right + width, the rows top .. top + width - 1 and bottom - width + 1 ..
    bottom (and the rows above and below the rectangle the window leaves black), every row / column in between; rows in y_skip left out."""
    left, right, top, bottom = r
    xs = list(range(max(0, left - width), min(a.w, left + width))) + list(range(max(0, right - width + 1), min(a.w, right + width + 1)))
    ys = [y for y in range(max(0, top - width), min(a.h, bottom + width + 1)) if y not in y_skip]
    bad = []
    for y in ys:
        for x in xs:
            if a.idx(x, y) != b.idx(x, y):
                bad.append((x, y, a.idx(x, y), b.idx(x, y)))
    edge_rows = list(range(max(0, top - width), min(a.h, top + width))) + list(range(max(0, bottom - width + 1), min(a.h, bottom + width + 1)))
    for y in edge_rows:
        if y in y_skip:
            continue
        for x in range(max(0, left - width), min(a.w, right + width + 1)):
            if a.idx(x, y) != b.idx(x, y):
                bad.append((x, y, a.idx(x, y), b.idx(x, y)))
    return bad


def grid(pic, x0, sx, y0, sy, rows):
    """The window's VIC pixel (x, y) -> colour index, sampled at the centre of the output pixels it covers."""
    return [[pic.idx(int(x0 + (x + 0.5) * sx), int(y0 + (y + 0.5) * sy)) for x in range(400)] for y in range(rows)]


def counter(g):
    """The counter cell row 0 shows (cell i yellow: bit i set, red: clear), None when a cell is neither."""
    c = 0
    for i in range(16):
        v = g[51 - 16 + 3][40 + 8 * i + 2]
        if v == 7:
            c |= 1 << i
        elif v != 2:
            return None
    return c


def diff(a, b):
    """The (x, y, a, b) where two grids differ, the split lines left out."""
    bad = []
    for y in range(min(len(a), len(b))):
        if 16 + y in SPLIT_LINES:
            continue
        ra, rb = a[y], b[y]
        for x in range(400):
            if ra[x] != rb[x]:
                bad.append((x, y, ra[x], rb[x]))
    return bad


def wav_windows(path, start, end, ms=20, level=200):
    """In the 16 bit stereo WAV that ue2emu writes, the windows of `ms` between byte offsets start and end (file sizes taken while it ran) whose
    peak-to-peak exceeds `level` on either side: (count, total, the largest peak-to-peak)."""
    data = open(path, "rb").read()
    rate = struct.unpack("<I", data[24:28])[0]
    start, end = max(start, 44), min(end, len(data))
    start -= (start - 44) % 4
    n = rate * ms // 1000
    loud = total = top = 0
    for o in range(start, end - 4 * n + 1, 4 * n):
        s = struct.unpack("<%dh" % (2 * n), data[o:o + 4 * n])
        pp = max(max(s[0::2]) - min(s[0::2]), max(s[1::2]) - min(s[1::2]))
        top = max(top, pp)
        total += 1
        loud += pp > level
    return loud, total, top
