// SPDX-License-Identifier: GPL-3.0-or-later
// Reads and writes the board's QSPI flash from the ARM side, driven over JTAG
// by scripts/qspi.tcl. The job is in the words at JOB; the data is in the DDR
// at DATA. The result goes to JOB and to the PS UART.
//   JOB+0x00  command: 1 identify, 2 read <length> bytes from <offset> to DATA,
//             3 erase the sectors of <offset>..<offset+length>, write DATA, read back and compare
//   JOB+0x04  offset in the flash      JOB+0x08  length in bytes
//   JOB+0x0C  result: 0x600D0000 done, 0xBAD00000 | step failed; 0 while running
//   JOB+0x10  the chip's JEDEC ID      JOB+0x14  bytes done so far
#include <stdint.h>
#include <string.h>
#include "xparameters.h"
#include "xqspips.h"
#include "xil_io.h"
#include "xil_cache.h"
#include "xil_printf.h"

#define JOB     0x07F00000u
#define DATA    0x08000000u
#define SECTOR  0x10000u
#define PAGE    256u
#define CHUNK   4096u

static XQspiPs qspi;
static uint8_t wbuf[CHUNK + 4], rbuf[CHUNK + 4];

static void result(uint32_t r) { Xil_Out32(JOB + 0x0C, r); Xil_DCacheFlush(); xil_printf("qspi: result %08x\r\n", (unsigned)r); for (;;) ; }
static int xfer(unsigned len) { return XQspiPs_PolledTransfer(&qspi, wbuf, rbuf, len) == XST_SUCCESS; }
// Sends only. With a receive buffer the driver replaces everything behind the first eight bytes by
// dummy data, which is right for a read and loses the data of a page program.
static int xfer_tx(unsigned len) { return XQspiPs_PolledTransfer(&qspi, wbuf, NULL, len) == XST_SUCCESS; }

static uint32_t jedec(void)
{
    memset(wbuf, 0, 4); wbuf[0] = 0x9F;
    if (!xfer(4)) return 0;
    return ((uint32_t)rbuf[1] << 16) | ((uint32_t)rbuf[2] << 8) | rbuf[3];
}
static int wait_ready(void)
{
    for (uint32_t i = 0; i < 20000000u; i++) {
        wbuf[0] = 0x05; wbuf[1] = 0;
        if (!xfer(2)) return 0;
        if (!(rbuf[1] & 1)) return 1;
    }
    return 0;
}
static int write_enable(void) { wbuf[0] = 0x06; return xfer(1); }
static void addr3(uint8_t cmd, uint32_t a) { wbuf[0] = cmd; wbuf[1] = a >> 16; wbuf[2] = a >> 8; wbuf[3] = a; }

static int read_flash(uint32_t off, uint8_t *dst, uint32_t len)
{
    while (len) {
        uint32_t n = len > CHUNK ? CHUNK : len;
        addr3(0x03, off); memset(wbuf + 4, 0, n);
        if (!xfer(n + 4)) return 0;
        memcpy(dst, rbuf + 4, n);
        off += n; dst += n; len -= n;
        Xil_Out32(JOB + 0x14, off);
    }
    return 1;
}

int main(void)
{
    uint32_t cmd = Xil_In32(JOB), off = Xil_In32(JOB + 4), len = Xil_In32(JOB + 8);
    Xil_Out32(JOB + 0x0C, 0);
    xil_printf("\r\nqspi: command %d offset %08x length %08x\r\n", (int)cmd, (unsigned)off, (unsigned)len);

    XQspiPs_Config *cfg = XQspiPs_LookupConfig(XPAR_XQSPIPS_0_DEVICE_ID);
    if (!cfg || XQspiPs_CfgInitialize(&qspi, cfg, cfg->BaseAddress) != XST_SUCCESS) result(0xBAD00001);
    XQspiPs_SetOptions(&qspi, XQSPIPS_MANUAL_START_OPTION | XQSPIPS_FORCE_SSELECT_OPTION | XQSPIPS_HOLD_B_DRIVE_OPTION);
    XQspiPs_SetClkPrescaler(&qspi, XQSPIPS_CLK_PRESCALE_8);
    XQspiPs_SetSlaveSelect(&qspi);

    uint32_t id = jedec();
    Xil_Out32(JOB + 0x10, id);
    xil_printf("qspi: JEDEC ID %06x\r\n", (unsigned)id);
    if (id == 0 || id == 0xFFFFFF) result(0xBAD00002);
    if (cmd == 1) result(0x600D0000);
    if (off + len > 0x1000000u || len == 0) result(0xBAD00003);

    if (cmd == 2) {
        if (!read_flash(off, (uint8_t *)DATA, len)) result(0xBAD00004);
        result(0x600D0000);
    }
    if (cmd == 3) {
        if (off % SECTOR) result(0xBAD00005);
        for (uint32_t a = off; a < off + len; a += SECTOR) {
            if (!write_enable()) result(0xBAD00006);
            addr3(0xD8, a);
            if (!xfer(4) || !wait_ready()) result(0xBAD00007);
            // a chip with 4 KB sectors at its start may erase only the first of them with 0xD8
            for (uint32_t b = a; a < 0x20000u && b < a + SECTOR; b += 0x1000u) {
                if (!write_enable()) result(0xBAD00006);
                addr3(0x20, b);
                if (!xfer(4) || !wait_ready()) result(0xBAD00007);
            }
            Xil_Out32(JOB + 0x14, a - off);
        }
        // every sector must read back erased before anything is written
        uint8_t *blank = (uint8_t *)(DATA + 0x01000000u);
        uint32_t span = (len + SECTOR - 1) / SECTOR * SECTOR;
        if (!read_flash(off, blank, span)) result(0xBAD0000C);
        for (uint32_t i = 0; i < span; i++) if (blank[i] != 0xFF) result(0xBAD0000D);
        const uint8_t *src = (const uint8_t *)DATA;
        for (uint32_t a = 0; a < len; a += PAGE) {
            uint32_t n = len - a > PAGE ? PAGE : len - a;
            if (!write_enable()) result(0xBAD00008);
            addr3(0x02, off + a); memcpy(wbuf + 4, src + a, n);
            if (!xfer_tx(n + 4) || !wait_ready()) result(0xBAD00009);
            if (!(a & 0xFFFF)) Xil_Out32(JOB + 0x14, a);
        }
        // read back behind the data and compare
        uint8_t *back = (uint8_t *)(DATA + 0x01000000u);
        if (!read_flash(off, back, len)) result(0xBAD0000A);
        if (memcmp(back, src, len)) result(0xBAD0000B);
        result(0x600D0000);
    }
    result(0xBAD0000F);
}
