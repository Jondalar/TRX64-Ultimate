// SPDX-License-Identifier: GPL-3.0-or-later
// Ethernet for the application: the board's PHY and the MAC in front of it
// (GEM0) belong to the PS. Frames pass between the application's MAC in the
// FPGA (pynq_eth.v) and GEM0 unchanged; GEM0 takes every frame, the
// application's MAC filters. The link bit of the PHY that the application
// sees follows the real PHY, so its network comes up when a cable with a
// partner is there and goes down when it leaves.
// GEM0 is used directly and polled: two descriptor rings, no interrupts.
#include <string.h>
#include "xil_io.h"
#include "xil_mmu.h"
#include "xtime_l.h"
#include "xil_printf.h"
#include "flash.h"

#define ETH_TX_STAT (MGMT + 0x80)
#define ETH_TX_DATA (MGMT + 0x84)
#define ETH_RX_CTRL (MGMT + 0x88)
#define ETH_RX_DATA (MGMT + 0x8C)
#define ETH_PHY     (MGMT + 0x90)

#define GEM         0xE000B000u
#define NWCTRL      (GEM + 0x00)
#define NWCFG       (GEM + 0x04)
#define NWSR        (GEM + 0x08)
#define DMACR       (GEM + 0x10)
#define TXSR        (GEM + 0x14)
#define RXQBASE     (GEM + 0x18)
#define TXQBASE     (GEM + 0x1C)
#define RXSR        (GEM + 0x20)
#define ISR         (GEM + 0x24)
#define IDR         (GEM + 0x2C)
#define PHYMNTNC    (GEM + 0x34)
#define SLCR_UNLOCK 0xF8000008u
#define SLCR_LOCK   0xF8000004u
#define GEM0_CLK    0xF8000140u

#define PHY_ADDR    1                   // the board's RTL8211E
#define RX_N        32
#define BUF_SIZE    1536
// One megabyte of the DDR without the data cache, for what GEM0 reads and writes by itself
#define DMA_MEM     0x0FF00000u

struct bd { volatile uint32_t addr, stat; };     // the GEM writes them too
static struct bd *const rx_ring = (struct bd *)DMA_MEM;
static struct bd *const tx_ring = (struct bd *)(DMA_MEM + 0x1000);
static uint8_t *const tx_buf = (uint8_t *)(DMA_MEM + 0x2000);
static uint8_t *const rx_bufs = (uint8_t *)(DMA_MEM + 0x10000);
static uint32_t rx_at, clk_1000;
// For a look over JTAG (the addresses are in the ELF's symbols): frames sent, frames passed to the application,
// frames the GEM did not send, frames from the wire that were left out.
volatile uint32_t eth_count[4];
// Set to 1 over JTAG: no PHY is asked; the GEM loops its transmitter back to its receiver and the link is up.
volatile uint32_t eth_selftest;
static uint32_t selftest_on;
static int link;
static XTime next_look;

static int mdio_wait(void)
{
    for (int i = 0; i < 100000; i++)
        if (Xil_In32(NWSR) & 4) return 1;
    return 0;
}
static uint16_t phy_read(uint32_t reg)
{
    if (!mdio_wait()) return 0xFFFF;
    Xil_Out32(PHYMNTNC, 0x60020000u | (PHY_ADDR << 23) | (reg << 18));
    if (!mdio_wait()) return 0xFFFF;
    return (uint16_t)Xil_In32(PHYMNTNC);
}

// the GEM's transmit clock for a speed: 125 MHz as ps7_init left it, a fifth of it, a fiftieth
static void set_speed(int mbps, int full)
{
    uint32_t div1 = (clk_1000 >> 20) & 0x3F, cfg;
    div1 *= mbps == 1000 ? 1 : mbps == 100 ? 5 : 50;
    Xil_Out32(SLCR_UNLOCK, 0xDF0D);
    Xil_Out32(GEM0_CLK, (clk_1000 & ~0x03F00000u) | (div1 << 20));
    Xil_Out32(SLCR_LOCK, 0x767B);
    cfg = Xil_In32(NWCFG) & ~0x403u;
    if (mbps == 1000) cfg |= 0x400;
    if (mbps == 100) cfg |= 0x001;
    if (full) cfg |= 0x002;
    Xil_Out32(NWCFG, cfg);
}

void eth_init(void)
{
    Xil_SetTlbAttributes(DMA_MEM, NORM_NONCACHE);
    clk_1000 = Xil_In32(GEM0_CLK);
    Xil_Out32(NWCTRL, 0);
    Xil_Out32(IDR, 0xFFFFFFFFu);
    Xil_Out32(TXSR, 0xFF);
    Xil_Out32(RXSR, 0x0F);
    (void)Xil_In32(ISR);
    for (uint32_t i = 0; i < RX_N; i++) {
        rx_ring[i].addr = (uint32_t)(rx_bufs + i * BUF_SIZE) | (i == RX_N - 1 ? 2 : 0);
        rx_ring[i].stat = 0;
    }
    // One frame at a time in descriptor 0. Descriptor 1 is always used and ends the ring: the GEM reads the next
    // descriptor before it has marked the sent one as used, and with a ring of one it sends the frame again.
    tx_ring[0].addr = (uint32_t)tx_buf;
    tx_ring[0].stat = 0x80000000u;
    tx_ring[1].addr = 0;
    tx_ring[1].stat = 0xC0000000u;
    Xil_Out32(RXQBASE, (uint32_t)rx_ring);
    Xil_Out32(TXQBASE, (uint32_t)tx_ring);
    // every frame, FCS kept, 1536 byte frames, MDC = cpu_1x / 224
    Xil_Out32(NWCFG, 0x00000010u | 0x00000100u | (7u << 18) | 0x00000002u | 0x00000400u);
    Xil_Out32(DMACR, ((BUF_SIZE / 64) << 16) | 0x00000400u | 0x00000300u | 0x00000010u);
    Xil_Out32(NWCTRL, 0x10 | 0x08 | 0x04);  // management port, transmit, receive
    Xil_Out32(ETH_PHY, 0);
    link = 0;
    rx_at = 0;
    xil_printf("eth: PHY %04x %04x\r\n", phy_read(2), phy_read(3));
}

static void look_at_link(void)
{
    if (eth_selftest != selftest_on) {
        selftest_on = eth_selftest;
        Xil_Out32(NWCTRL, Xil_In32(NWCTRL) & ~0x0Eu);
        if (selftest_on) set_speed(1000, 1);
        Xil_Out32(NWCTRL, Xil_In32(NWCTRL) | 0x0C | (selftest_on ? 0x02 : 0));
        xil_printf("eth: self-test %s\r\n", selftest_on ? "on, the GEM loops back" : "off");
        link = selftest_on ? 1 : 0;
        Xil_Out32(ETH_PHY, (uint32_t)link);
    }
    if (selftest_on) return;
    (void)phy_read(1);                  // the link bit latches a loss until it is read
    int up = (phy_read(1) >> 2) & 1;
    if (up == link) return;
    if (up) {
        uint16_t sr = phy_read(0x11);   // RTL8211E: resolved speed 15:14, duplex 13
        int mbps = (sr >> 14) == 2 ? 1000 : (sr >> 14) == 1 ? 100 : 10;
        set_speed(mbps, (sr >> 13) & 1);
        xil_printf("eth: link up, %d Mbit/s %s duplex\r\n", mbps, (sr >> 13) & 1 ? "full" : "half");
    } else
        xil_printf("eth: link down\r\n");
    link = up;
    Xil_Out32(ETH_PHY, (uint32_t)up);
}

void eth_poll(void)
{
    XTime now;
    XTime_GetTime(&now);
    if (now >= next_look) {
        next_look = now + COUNTS_PER_SECOND / 4;
        look_at_link();
    }

    // a frame of the application
    uint32_t st = Xil_In32(ETH_TX_STAT);
    if (st & 0x80000000u) {
        uint32_t len = st & 0x7FF;
        if (link && len >= 14 && len <= 1514) {
            uint32_t *p = (uint32_t *)tx_buf;
            for (uint32_t i = 0; i < len; i += 4) *p++ = Xil_In32(ETH_TX_DATA);
            Xil_Out32(TXSR, 0xFF);
            tx_ring[0].stat = 0x00008000u | len;                    // last buffer; the GEM appends pad and FCS
            Xil_Out32(TXQBASE, (uint32_t)tx_ring);                  // it stands at descriptor 1 after a frame
            Xil_Out32(NWCTRL, Xil_In32(NWCTRL) | 0x200);
            for (int i = 0; i < 2000000 && !(tx_ring[0].stat & 0x80000000u); i++) ;
            if (tx_ring[0].stat & 0x80000000u) eth_count[0]++;
            else {                                                  // never sent: take the descriptor back
                eth_count[2]++;
                Xil_Out32(NWCTRL, Xil_In32(NWCTRL) & ~0x08u);
                tx_ring[0].stat = 0x80000000u;
                Xil_Out32(TXQBASE, (uint32_t)tx_ring);
                Xil_Out32(NWCTRL, Xil_In32(NWCTRL) | 0x08);
            }
        }
        Xil_Out32(ETH_TX_STAT, 0);
    }

    // a frame from the wire, once the last one has been played to the application
    struct bd *d = &rx_ring[rx_at];
    if ((d->addr & 1) && !(Xil_In32(ETH_RX_CTRL) & 0x80000000u)) {
        uint32_t len = d->stat & 0x1FFF;
        if ((d->stat & 0xC000) == 0xC000 && len >= 18 && len <= 1518) {
            const uint32_t *p = (const uint32_t *)(rx_bufs + rx_at * BUF_SIZE);
            for (uint32_t i = 0; i < len; i += 4) Xil_Out32(ETH_RX_DATA, *p++);
            Xil_Out32(ETH_RX_CTRL, len);
            eth_count[1]++;
        } else
            eth_count[3]++;
        d->stat = 0;
        d->addr &= ~1u;
        rx_at = (rx_at + 1) % RX_N;
    }
    if (Xil_In32(RXSR) & 1) Xil_Out32(RXSR, 1);         // it had run out of buffers
}
