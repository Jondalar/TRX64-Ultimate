// The ring library's entry (U18 D5): its operations and state values (ringops.cc), its poll (ring.poll every TRX_RING_POLL_MS, not while the
// machine is frozen) and the three tables it exports: "ring", the firmware's ring table, and "ringsteps", the dumps in steps (ring_api.cc), and
// "ringstill", the picture under the Timewarp page (twstill.cc, U18 T-3). The engine
// does not start here: the api's groups (sync, io, ctx, ...) are null while ring_register runs, so the core's start hook starts it through the operation
// ring.init; the log starts from the poll.
#include "ringsys.h"
#include "ringops.h"
#include "ring_steps.h"
#include "ring_still.h"
#include "trx_ring.h"
#include "libfmt.h"

const LibApi *g_ring_api;

const void *ring_table(uint32_t *size);
const void *ring_steps_table(uint32_t *size);

// The named exports (LibRecord::export_list); the TOML B's `exports` of [[library]] ring lists the same names and majors, and the base refuses the start
// when ring_register does not return each of them. Filled in ring_register: the tables and their sizes are ring_api.cc's and twstill.cc's.
static LibExportDecl s_exports[3];

// The library's entry: the TOML B's [[library]] ring names it (`register`); the base calls it at the start, after the libraries it needs (base 4.0,
// MultiCore T239.3 D58: the library is linked into the app).
extern "C" int ring_register(const LibApi *api, LibRecord *out)
{
    if (api->abi_major != U2A_ABI_MAJOR || !api->sys || !api->mem) {
        return 1;
    }
    g_ring_api = api;
    ringops_record(out);
    out->poll.op = "ring.poll";
    out->poll.period_ms = TRX_RING_POLL_MS;
    out->poll.when_frozen = false;
    s_exports[0].name = "ring";
    s_exports[0].major = 1;
    s_exports[0].table = ring_table(&s_exports[0].size);
    s_exports[1].name = RING_STEPS_EXPORT;
    s_exports[1].major = RING_STEPS_MAJOR;
    s_exports[1].table = ring_steps_table(&s_exports[1].size);
    s_exports[2].name = RING_STILL_EXPORT;
    s_exports[2].major = RING_STILL_MAJOR;
    s_exports[2].table = ring_still_table(&s_exports[2].size);
    out->export_list = s_exports;
    out->nexport_list = 3;
    return 0;
}
