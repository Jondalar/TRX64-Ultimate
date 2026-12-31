// SPDX-License-Identifier: GPL-3.0-or-later
// U56: base/sid_kick.h against a model of the SIDKick pico (github.com/frntc/SIDKick-pico, Source/SKpico.c): what the mode's bytes do to the chip, and when
// they are due after a reset. The model is written from the chip's source; no chip was measured for it.
#include "../../base/sid_kick.h"
#include <stdio.h>

static int g_fail;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); g_fail++; } } while (0)

struct Chip {
    uint8_t flash0 = 1, ram0 = 1, plays = 1;     // configuration byte 0 in flash and in RAM, and what the SID emulation runs with
    bool cfg = false, flashed = false, restarted = false;
    int ix = 0;
    void reset() { ram0 = plays = flash0; cfg = false; }
    void wr(uint32_t r, uint8_t v)
    {
        if (!cfg) {
            cfg = r == 0x1F && v == 0xFF;
            return;
        }
        if (r == 0x1E) {
            ix = v * 64;
        } else if (r == 0x1D && v == 0xFF) {
            flash0 = plays = ram0;
            flashed = true;
        } else if (r == 0x1D && v == 0xFE) {
            plays = ram0;
        } else if (r == 0x1D && v == 0xFB) {
            restarted = true;
        } else if (r == 0x1D && v < 0xFA) {
            if (ix++ == 0) {
                ram0 = v;
            }
        } else if (r == 0x1F && v == 0xFD) {
            cfg = false;
        }
    }
};

static void put(Chip &c, uint8_t mode, uint32_t *waited)
{
    sid_kick_put(mode, [&](uint32_t r, uint8_t v) { c.wr(r, v); }, [] {}, [&](uint32_t ms) { *waited += ms; });
}

int main()
{
    for (uint8_t m = 0; m < 3; m++) {
        Chip c;
        c.flash0 = c.ram0 = c.plays = (uint8_t)((m + 1) % 3);
        const uint8_t flash = c.flash0;
        uint32_t ms = 0;
        put(c, m, &ms);
        CHECK(c.plays == m && !c.cfg && !c.flashed && !c.restarted && c.flash0 == flash && ms >= 20);
        c.reset();
        CHECK(c.plays == flash);                 // the reset brings the flash's mode back: hence the write after each one
        put(c, m, &ms);
        CHECK(c.plays == m);
    }
    {                                            // the bytes before U56: stored, never applied
        Chip c;
        c.wr(0x1F, 0xFF); c.wr(0x1E, 0); c.wr(0x1D, 0); c.wr(0x1F, 0xFD);
        CHECK(c.ram0 == 0 && c.plays == 1);
    }
    {
        Chip c;
        uint32_t ms = 0;
        put(c, 3, &ms);
        put(c, 0xFF, &ms);
        CHECK(c.plays == 1 && !c.cfg && !c.flashed && ms == 0);
    }
    {
        SidKickDue d;
        CHECK(!d.poll(1000, false));             // no reset, nothing to do
        CHECK(!d.poll(1020, true) && !d.poll(1200, true));
        CHECK(!d.poll(1299, false) && d.poll(1300, false));
        d.done(1300, true);
        CHECK(!d.poll(5000, false));             // once per reset
        d.arm(6000);
        CHECK(d.poll(6100, false));
        d.done(6100, false);
        CHECK(!d.poll(6150, false) && d.poll(6200, false));
        d.done(6200, false);
        CHECK(d.poll(6300, false));
        d.done(6300, false);
        CHECK(!d.poll(9000, false));             // three tries, then no more until the next reset
        d.arm(0xFFFFFFF0u);
        CHECK(!d.poll(0xFFFFFFFFu, false) && d.poll(0x54u, false));      // the millisecond counter wraps
    }
    printf("sid_kick.h: %s\n", g_fail ? "FAILED" : "passed");
    return g_fail != 0;
}
