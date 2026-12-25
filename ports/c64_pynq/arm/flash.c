// SPDX-License-Identifier: GPL-3.0-or-later
// The application's configuration flash, which this board does not have on the
// FPGA: the application's accesses to its flash window wait in pynq_mgmt.v
// (FLASH_REQ) until this code has answered them. It behaves as Gideon's
// spi_peripheral_io with a W25Q128 behind it: the registers of the SPI block
// (data at 0-3, chip select control at 8) and the commands of the chip that
// the application's driver uses (software/io/flash/w25q_flash.cc). The chip's
// content is flash_image; card.c keeps it on the SD card.
#include <string.h>
#include "xil_io.h"
#include "flash.h"

#define FLASH_REQ   0x60
#define FLASH_ACK   0x64

uint8_t *const flash_image = (uint8_t *)0x0A000000u;
uint8_t flash_dirty[FLASH_SIZE / FLASH_BLOCK];
uint32_t flash_writes;

static uint8_t force_ss, level_ss = 1;  // the SPI block's chip select control
static uint8_t selected;                // the chip sees its CS low
static uint32_t idx;                    // bytes of this transfer so far
static uint8_t cmd, wel;
static uint32_t addr;

static void erase(uint32_t a, uint32_t size)
{
    a &= ~(size - 1) & (FLASH_SIZE - 1);
    memset(flash_image + a, 0xFF, size);
    for (uint32_t b = a; b < a + size; b += FLASH_BLOCK) flash_dirty[b / FLASH_BLOCK] = 1;
    flash_writes++;
}

// CS has gone high: the commands that act at the end of their transfer
static void deselect(void)
{
    if (!selected) return;
    selected = 0;
    switch (cmd) {
    case 0x06: if (idx == 1) wel = 1; break;
    case 0x04: wel = 0; break;
    case 0x20: if (wel && idx == 4) erase(addr, 0x1000); wel = 0; break;
    case 0x52: if (wel && idx == 4) erase(addr, 0x8000); wel = 0; break;
    case 0xD8: if (wel && idx == 4) erase(addr, 0x10000); wel = 0; break;
    case 0xC7: case 0x60: if (wel && idx == 1) erase(0, FLASH_SIZE); wel = 0; break;
    case 0x02: case 0x01: case 0x31: case 0x11: wel = 0; break;
    default: break;
    }
}

static void select(void)
{
    if (selected) return;
    selected = 1;
    idx = 0;
    cmd = 0;
}

// one byte on the wire; returns what the chip sends meanwhile
static uint8_t transfer(uint8_t tx)
{
    static const uint8_t id[3] = { 0xEF, 0x40, 0x18 };          // Winbond, W25Q, 128 Mbit
    static const uint8_t serial[8] = { 'C', '6', '4', 'P', 'Y', 'N', 'Q', '2' };
    uint8_t rx = 0xFF;
    uint32_t i = idx++;
    if (i == 0) { cmd = tx; return rx; }
    switch (cmd) {
    case 0x9F: rx = id[(i - 1) % 3]; break;
    case 0x05: rx = (uint8_t)(wel << 1); break;                 // never busy
    case 0x35: rx = 0x00; break;
    case 0x4B: if (i >= 5) rx = serial[(i - 5) & 7]; break;
    case 0x03: case 0x0B: case 0x02: case 0x20: case 0x52: case 0xD8:
        if (i <= 3) { addr = (i == 1 ? 0 : addr << 8) | tx; break; }
        if (cmd == 0x03 || (cmd == 0x0B && i >= 5)) {
            rx = flash_image[addr & (FLASH_SIZE - 1)];
            addr++;
        } else if (cmd == 0x02 && wel) {                        // programming clears bits, within one page
            uint32_t a = addr & (FLASH_SIZE - 1);
            flash_image[a] &= tx;
            flash_dirty[a / FLASH_BLOCK] = 1;
            flash_writes++;
            addr = (addr & ~0xFFu) | ((addr + 1) & 0xFFu);
        }
        break;
    default: break;
    }
    return rx;
}

void flash_init(void)
{
    force_ss = 0; level_ss = 1; selected = 0; wel = 0;
    Xil_Out32(MGMT + FLASH_ACK, 0xFF);  // ends an access that is left from before, if there is one
}

int flash_poll(void)
{
    uint32_t r = Xil_In32(MGMT + FLASH_REQ);
    if (!(r & 0x80000000u)) return 0;
    uint8_t wr = (r >> 30) & 1, reg = (r >> 10) & 3, data = (uint8_t)r, out = 0;
    switch (reg) {
    case 0:                             // data: a write sends the byte, a read sends 0xFF and returns what came
        if (force_ss) {
            out = selected ? transfer(wr ? data : 0xFF) : 0xFF;
        } else {                        // without the forced level the block frames every byte itself
            select();
            out = transfer(wr ? data : 0xFF);
            deselect();
        }
        break;
    case 1: out = 1; break;             // rate, fixed
    case 2:
        if (wr) {
            force_ss = data & 1; level_ss = (data >> 1) & 1;
            if (force_ss && !level_ss) select(); else deselect();
        } else
            out = (uint8_t)((level_ss << 1) | force_ss);
        break;
    default: break;
    }
    Xil_Out32(MGMT + FLASH_ACK, out);
    return 1;
}
