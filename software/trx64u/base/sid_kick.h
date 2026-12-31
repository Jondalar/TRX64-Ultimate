// SPDX-License-Identifier: GPL-3.0-or-later
// PROVENANCE: TRX64-Ultimate. The byte protocol is the SIDKick's own (github.com/frntc/SIDKick-pico, Source/SKpico.c, and
// github.com/frntc/SIDKick, Source/SIDKick/SIDKick.ino, the Teensy version).
// U56: the emulation mode of a SIDKick in a SID socket. The two parts a host test can run (tests/sidkick): the bytes, and when they are due.
#pragma once
#include <stdint.h>

// The mode goes into the chip's configuration in RAM and is applied. `mode`: 0 6581, 1 8580, 2 8580 DigiBoost.
// $1D takes a value below $FA as the next configuration byte; $FE applies the configuration and leaves the configuration mode, $FF would also write the chip's
// flash and is never sent. No $FD to $1F: it switches the Teensy version to its write-only mode, in which it takes no configuration.
// The machine stands meanwhile and with it the socket's clock: the dummy cycles let the chip finish the write of $FE.
// `teensy`: ten profiles of 64 bytes, then the number of the active one, which is the one the chip applies. The pico has one.
template <class WR, class RD, class DUMMY, class WAIT>
static inline void sid_kick_put(bool teensy, uint8_t mode, WR wr, RD rd, DUMMY dummy, WAIT wait)
{
    if (mode > 2) {
        return;
    }
    wr(0x1F, 0xFF);                                                    // the configuration mode
    uint8_t profile = 0;
    if (teensy) {
        wr(0x1E, 10);
        profile = rd(0x1D);
        if (profile > 9) {
            profile = 0;
        }
    }
    wr(0x1E, profile);                                                 // its byte 0: the type of the first SID
    wr(0x1D, mode);
    wr(0x1D, 0xFE);                                                    // apply
    dummy();
    dummy();
    wait(20);
}

// A RESET of more than 2500 clocks restarts the pico with the mode of its flash, so the mode is written again after every reset of the machine, ours or
// a button's, once the line has been high for SID_KICK_DELAY. A write that failed (the machine did not stop) is tried twice more.
#define SID_KICK_DELAY 100u
struct SidKickDue {
    uint32_t at = 0;
    int tries = 0;
    void arm(uint32_t now, uint32_t ms = SID_KICK_DELAY)
    {
        at = now + ms;
        tries = 3;
    }
    // each poll: is it time to write?
    bool poll(uint32_t now, bool in_reset)
    {
        if (in_reset) {
            arm(now);
        }
        return !in_reset && tries > 0 && (int32_t)(now - at) >= 0;
    }
    void done(uint32_t now, bool ok)
    {
        tries = ok ? 0 : tries - 1;
        at = now + SID_KICK_DELAY;
    }
};
