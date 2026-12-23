// SPDX-License-Identifier: GPL-3.0-or-later
// The SD card keeps the application's flash. The card holds nothing else and
// has no file system of ours: block 0 names it (CARD_MAGIC), the 16 MB image
// starts at block CARD_IMAGE. A card without the name is never written.
// scripts/sdimage.py makes the content for a new card.
#include <string.h>
#include "xparameters.h"
#include "xsdps.h"
#include "xtime_l.h"
#include "xil_printf.h"
#include "flash.h"

#define CARD_MAGIC  "TRX64 PYNQ-Z2 FLASH 1"
#define CARD_IMAGE  2048u               // first block of the image (1 MiB)
#define BLOCKS(n)   ((n) / 512u)

static XSdPs sd;
static int present;
static uint8_t sector[512] __attribute__((aligned(64)));
static uint32_t seen_writes, scan;
static XTime last_change;

static uint32_t arg(uint32_t block) { return sd.HCS ? block : block * 512u; }

int card_init(void)
{
    XSdPs_Config *cfg = XSdPs_LookupConfig(XPAR_XSDPS_0_DEVICE_ID);
    present = 0;
    memset(flash_image, 0xFF, FLASH_SIZE);
    if (!cfg || XSdPs_CfgInitialize(&sd, cfg, cfg->BaseAddress) != XST_SUCCESS || XSdPs_CardInitialize(&sd) != XST_SUCCESS) {
        xil_printf("card: none; the flash is empty and forgets at power-off\r\n");
        return 0;
    }
    if (XSdPs_ReadPolled(&sd, arg(0), 1, sector) != XST_SUCCESS || memcmp(sector, CARD_MAGIC, sizeof CARD_MAGIC)) {
        xil_printf("card: not a flash card of this port, left alone; the flash is empty and forgets at power-off\r\n");
        return 0;
    }
    // the image, 1 MiB per command
    for (uint32_t off = 0; off < FLASH_SIZE; off += 0x100000u)
        if (XSdPs_ReadPolled(&sd, arg(CARD_IMAGE + BLOCKS(off)), BLOCKS(0x100000u), flash_image + off) != XST_SUCCESS) {
            xil_printf("card: read error at %08x; the flash is empty and forgets at power-off\r\n", (unsigned)off);
            memset(flash_image, 0xFF, FLASH_SIZE);
            return 0;
        }
    present = 1;
    xil_printf("card: flash image read\r\n");
    return 1;
}

// Once the application has left the flash alone for a quarter of a second, one changed block per call goes to the card.
void card_poll(void)
{
    XTime now;
    if (!present) return;
    XTime_GetTime(&now);
    if (flash_writes != seen_writes) { seen_writes = flash_writes; last_change = now; return; }
    if (now - last_change < COUNTS_PER_SECOND / 4) return;
    for (uint32_t n = 0; n < 64; n++) {
        uint32_t b = scan;
        scan = (scan + 1) % (FLASH_SIZE / FLASH_BLOCK);
        if (!flash_dirty[b]) continue;
        flash_dirty[b] = 0;
        if (XSdPs_WritePolled(&sd, arg(CARD_IMAGE + BLOCKS(b * FLASH_BLOCK)), BLOCKS(FLASH_BLOCK), flash_image + b * FLASH_BLOCK) != XST_SUCCESS) {
            xil_printf("card: write error at %08x\r\n", (unsigned)(b * FLASH_BLOCK));
            flash_dirty[b] = 1;
        }
        return;
    }
}
