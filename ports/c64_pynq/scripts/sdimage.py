#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The content of the SD card that keeps the application's flash (arm/card.c):
block 0 with the card's name, the 16 MB flash image from block 2048 on.

    sdimage.py <out.img> [flash.bin]

Without flash.bin the image is an erased flash (0xFF). Write out.img to the
card as it is, from its first block on; the card holds nothing else.
"""
import sys

MAGIC = b"TRX64 PYNQ-Z2 FLASH 1\0"
IMAGE_BLOCK = 2048
FLASH_SIZE = 16 * 1024 * 1024

out = sys.argv[1]
flash = b""
if len(sys.argv) > 2:
    with open(sys.argv[2], "rb") as f:
        flash = f.read()
assert len(flash) <= FLASH_SIZE, "the flash image is larger than 16 MB"
with open(out, "wb") as f:
    f.write(MAGIC.ljust(512, b"\0"))
    f.write(bytes(IMAGE_BLOCK * 512 - 512))
    f.write(flash.ljust(FLASH_SIZE, b"\xff"))
print(f"{out}: {(IMAGE_BLOCK * 512 + FLASH_SIZE) // 1024} KiB")
