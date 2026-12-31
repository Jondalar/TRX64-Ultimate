// SPDX-License-Identifier: GPL-3.0-or-later
// U56: base/sid_kick.h against a model of the two SIDKicks (github.com/frntc/SIDKick-pico, Source/SKpico.c; github.com/frntc/SIDKick,
// Source/SIDKick/SIDKick.ino, the Teensy version): what the mode's bytes do to the chip, and when they are due after a reset. The model is written from
// the chips' sources; no chip was measured for it.
#include "../../base/sid_kick.h"
#include <stdio.h>

static int g_fail;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); g_fail++; } } while (0)

struct Chip {
    bool teensy;
    uint8_t flash[704] = {}, ram[704] = {};      // the Teensy version: ten profiles of 64 bytes, then the number of the active one; the pico: one of 64
    int plays;                                   // what the SID emulation runs with
    bool cfg = false, flashed = false, write_only = false;
    int ix = 0;
    Chip(bool t, uint8_t mode, int profile) : teensy(t), plays(mode)
    {
        flash[profile * 64] = mode;
        if (teensy) {
            flash[640] = (uint8_t)profile;
        }
        load();
    }
    void load() { for (int i = 0; i < 704; i++) ram[i] = flash[i]; }
    int active() const { return teensy ? ram[640] * 64 : 0; }
    uint8_t &at(int i) { return ram[teensy ? i : i & 63]; }
    void restart() { load(); plays = ram[active()]; cfg = write_only = false; }
    void wr(uint32_t r, uint8_t v)
    {
        if (write_only) {
            return;
        }
        if (r == 0x1F) {
            cfg = v == 0xFF || (cfg && teensy);
            write_only = teensy && v == 0xFD;
        } else if (cfg && r == 0x1E) {
            ix = v * 64;
        } else if (cfg && r == 0x1D && v >= 0xFE) {
            plays = ram[active()];
            flashed = flashed || v == 0xFF;
            cfg = false;
        } else if (cfg && r == 0x1D) {
            at(ix++) = v;
        }
    }
    uint8_t rd(uint32_t r) { return cfg && !write_only && r == 0x1D ? at(ix++) : 0; }
};

static void put(Chip &c, uint8_t mode, uint32_t *waited)
{
    sid_kick_put(c.teensy, mode, [&](uint32_t r, uint8_t v) { c.wr(r, v); }, [&](uint32_t r) { return c.rd(r); }, [] {}, [&](uint32_t ms) { *waited += ms; });
}

int main()
{
    static const struct { bool teensy; int profile; } chips[] = { { false, 0 }, { true, 0 }, { true, 4 } };
    for (const auto &k : chips) {
        for (uint8_t m = 0; m < 3; m++) {
            const uint8_t flash = (uint8_t)((m + 1) % 3);
            Chip c(k.teensy, flash, k.profile);
            uint32_t ms = 0;
            put(c, m, &ms);
            CHECK(c.plays == m && !c.cfg && !c.flashed && !c.write_only && ms >= 20);
            CHECK(k.profile == 0 || c.ram[0] == 0);          // only the active profile
            put(c, flash, &ms);                              // a second change without a reset
            CHECK(c.plays == flash);
            c.restart();
            put(c, m, &ms);
            CHECK(c.plays == m);
        }
        Chip c(k.teensy, 1, k.profile);
        uint32_t ms = 0;
        put(c, 3, &ms);
        put(c, 0xFF, &ms);
        CHECK(c.plays == 1 && !c.cfg && !c.flashed && ms == 0);
    }
    {                                            // the bytes before U56: stored, never applied
        Chip c(false, 1, 0);
        c.wr(0x1F, 0xFF); c.wr(0x1E, 0); c.wr(0x1D, 0); c.wr(0x1F, 0xFD);
        CHECK(c.ram[0] == 0 && c.plays == 1);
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
