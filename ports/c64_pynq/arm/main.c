// SPDX-License-Identifier: GPL-3.0-or-later
// The ARM side of the PYNQ-Z2 port, without an operating system. The boot
// loader has configured the FPGA and put the Ultimate application into the
// RISC-V's memory (128 MB of the DDR at RAM); this program starts the RISC-V
// and then serves it: its console goes out on the PS UART, and its flash is
// here (flash.c) with the SD card behind it (card.c), and its Ethernet frames
// pass through the PS's MAC (eth.c).
#include <stdint.h>
#include "xil_io.h"
#include "xil_cache.h"
#include "xil_printf.h"
#include "flash.h"

#define MGMT_ID     0x00            // reads 0x43363450
#define MGMT_CTRL   0x04            // bit 0: the RISC-V system is held in reset, bit 1: the flash window waits for flash.c
#define MGMT_RAMBASE 0x08           // where the RISC-V's memory starts in the DDR
#define MGMT_STATUS 0x0C
#define MGMT_CONSOLE 0x10           // bit 31: bits 7..0 are a byte of the console; reading takes it
#define RAM         0x10000000u
#define APP_OFFSET  0x00030000u     // where the boot loader put ultimate.bin
#define BOOT_MAGIC  0x1571BABEu

int main(void)
{
    uint32_t id = Xil_In32(MGMT + MGMT_ID);
    xil_printf("\r\nc64_pynq: mgmt ID %08x\r\n", (unsigned)id);
    if (id != 0x43363450u) {
        xil_printf("the FPGA does not answer\r\n");
        for (;;) ;
    }
    Xil_Out32(MGMT + MGMT_CTRL, 3);
    card_init();
    flash_init();
    eth_init();
    Xil_Out32(MGMT + MGMT_RAMBASE, RAM);
    // the application's start: the RISC-V's boot code reads address and magic here
    Xil_Out32(RAM + 0xFFF8, APP_OFFSET);
    Xil_Out32(RAM + 0xFFFC, BOOT_MAGIC);
    Xil_DCacheFlush();              // the RISC-V reads the DDR behind this cache
    xil_printf("application word 0: %08x\r\n", (unsigned)Xil_In32(RAM + APP_OFFSET));
    Xil_Out32(MGMT + MGMT_CTRL, 2);

    for (;;) {
        while (flash_poll()) ;
        uint32_t w = Xil_In32(MGMT + MGMT_CONSOLE);
        if (w & 0x80000000u)
            outbyte((char)(w & 0xFF));
        else {
            card_poll();
            eth_poll();
        }
    }
}
