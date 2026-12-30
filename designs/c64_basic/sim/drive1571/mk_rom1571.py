#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""T56 (from trx64-mc/c128 cores/c128/sim/mk_rom1571.py, T170 D8): the test program of tb_drive1571.vhd as hex, one byte a line, the file of the 32 KB the drive sees at $8000-$FFFF. Not a drive ROM: 70 bytes of 6502 code and the reset vector.
Markers are written to $0010 (RAM), the received byte to $0020. Usage: mk_rom1571.py out.hex"""
import sys
code = bytearray()
def emit(*b): code.extend(b)
def sta(addr): emit(0x8D, addr & 255, addr >> 8)
def lda(v): emit(0xA9, v)
def marker(n): lda(n); sta(0x0010)
def delay():                                   # LDX #0; DEX; BNE -3: 256 rounds of 5 cycles
    emit(0xA2, 0x00, 0xCA, 0xD0, 0xFD)
emit(0x78, 0xD8)                               # SEI CLD
lda(0x1A); sta(0x1802)                         # VIA 1 DDRB: ATN ack, CLK out, DATA out are outputs
lda(0x00); sta(0x1800)                         # ORB 0: DATA, CLK released
lda(0x26); sta(0x1803)                         # DDRA: bit 1 fast serial direction, bit 2 side, bit 5 2 MHz
marker(0)
lda(0x04); sta(0x1801); delay(); marker(1)     # side 1, 1 MHz
lda(0x24); sta(0x1801); delay(); marker(2)     # side 1, 2 MHz
lda(0x20); sta(0x1801); marker(3)              # side 0, 2 MHz (marker 3 also opens the bench's burst capture)
lda(0x02); sta(0x1801)                         # fast serial out, 1 MHz
lda(0x02); sta(0x4004)                         # CIA timer A latch 2
lda(0x00); sta(0x4005)
lda(0x41); sta(0x400E)                         # CRA: start, SPMODE = output
lda(0xA5); sta(0x400C)                         # SDR: send 0xA5
wait = len(code)
emit(0xAD, 0x0D, 0x40, 0x29, 0x08, 0xF0, 0xF9) # LDA $400D; AND #8; BEQ -7
marker(4)
lda(0x00); sta(0x400E)                         # CRA: SPMODE = input
lda(0x00); sta(0x1801)                         # serial direction in
marker(5)
emit(0xAD, 0x0D, 0x40, 0x29, 0x08, 0xF0, 0xF9) # wait for the SP flag
emit(0xAD, 0x0C, 0x40)                         # LDA $400C
sta(0x0020)
marker(6)
here = 0x8000 + len(code)
emit(0x4C, here & 255, here >> 8)              # JMP *
rom = bytearray(0x8000)
rom[:len(code)] = code
rom[0x7FFC] = 0x00; rom[0x7FFD] = 0x80         # reset vector -> $8000
open(sys.argv[1], "w").write("".join("%02X\n" % b for b in rom))
