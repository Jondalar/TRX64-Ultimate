// The device's own methods of the TRX64 runtime contract (devrpc.h; docs/specs/U46-c64re-native-rpc.md D10): they read and drive the board through the
// base's tables (g_mon_api) and call the registry's operations by name; the device registers no operation of its own. Built so far: ping's "device"
// and "limits" (U46 P2).
#include "libapi.h"
#include "monlib.h"
#include "devrpc.h"
#include "corever.h"                     // TRX64U_CORE_VERSION: the .cor's version, which pack_cor.sh writes into build/app/ (its --version)

extern "C" {
#include "../trxmon/rpc.h"
}

namespace {

void kstr_or_null(jw_t *w, const char *k, const char *v)
{
    if (v) {
        jw_kstr(w, k, v);
    } else {
        jw_knull(w, k);
    }
}

}   // namespace

// The board's product name is the base's state diag.board (MultiCore coreapp/src/diag.cc, getProductString()); the core's name what the base was
// handed (sys.core_name); the base's version and commit sys.app_version and sys.app_git (base 3.3, appended to SvcSys: SVC_HAS). What the base does
// not tell is null. The video is trxmon's identity (rpc_identity), the limits are devrpc.h's.
extern "C" void devrpc_ping(jw_t *w)
{
    const LibApi *a = g_mon_api;
    const SvcSys *s = a->sys;
    jw_key(w, "device");
    jw_obj(w);
    kstr_or_null(w, "product", a->ops && a->ops->state ? a->ops->state("diag.board", 0) : 0);
    kstr_or_null(w, "core", s && s->core_name ? s->core_name() : 0);
    jw_kstr(w, "core_version", TRX64U_CORE_VERSION);
    kstr_or_null(w, "firmware_version", SVC_HAS(s, app_version) ? s->app_version() : 0);
    kstr_or_null(w, "firmware_git", SVC_HAS(s, app_git) ? s->app_git() : 0);
    jw_key(w, "video");
    jw_obj(w);
    rpc_identity(w);
    jw_end_obj(w);
    jw_end_obj(w);
    jw_key(w, "limits");
    jw_obj(w);
    jw_ku64(w, "max_upload", DEVRPC_MAX_UPLOAD);
    jw_ku64(w, "max_chunk", DEVRPC_MAX_CHUNK);
    jw_end_obj(w);
}

// No method of this file starts anything on the device yet: the streams (P3), the open upload (P4) and the keys and joystick lines (P7) are what the
// holder's end lets go here once they are built.
extern "C" void devrpc_holder_gone(void) { }
