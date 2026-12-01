// What lib_monitor.cc gives the other files of the monitor library (U18). monsrv.cc reads the base's tables itself (g_mon_api, libapi.h); monitor.cc builds
// trxmon's trx table from the firmware's application ABI (app_api.h) and reads no header of the SDK. The calls below carry the core's debug block (the
// driver table, drvtab.h) and the ring library's tables (libslot.h) across in types both sides read.
#ifndef TRX64U_MONLIB_H
#define TRX64U_MONLIB_H

#include <stdint.h>

struct LibApi;
extern const LibApi *g_mon_api;             // what monitor_register was given: the one pointer to the base's tables

// The members of trxmon's trx table (app_api.h u2p_trx_api_t) that lib_monitor.cc makes of the core's debug block.
struct MonTrxBase {
    volatile uint8_t *regs;
    uint32_t caps;
    int (*acquire)(uint32_t flags);
    void (*release)(void);
    void (*announce)(uint16_t rpc_port);
};
// False: no debug block (the core is not handed over yet, or its ID block does not read "TRX2").
bool monlib_trx(MonTrxBase *t);
// The machine's video timing, laid out as app_api.h's u2p_video_t (monitor.cc asserts it).
struct MonVideo {
    uint16_t lines;
    uint16_t cycles_per_line;
    uint32_t frame_cycles;
    uint32_t cpu_hz;
    uint32_t fps_x100;
    uint8_t hz60;
    uint8_t reserved[3];
};
// The video timing of the format the core runs (its c64_video_format register). < 0: the core is not handed over yet.
int monlib_trx_video(MonVideo *v);
// The ring library's exports at the slots the app is linked with (libslot.h): "ring", the firmware's u2p_ring_api_t (app_api.h), and "ringsteps", the
// dumps in steps (ring/ring_steps.h). *size is the bytes of the table. Null: the ring library's table function answered none.
const void *monlib_ring(uint32_t *size);
const void *monlib_ring_steps(uint32_t *size);
// One line into the base's log, without a newline (the base prints "[lib] " before it and a newline after it).
void monlib_log(const char *text);

#endif
