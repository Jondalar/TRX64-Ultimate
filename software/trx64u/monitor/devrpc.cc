// The device's own methods of the TRX64 runtime contract (devrpc.h; docs/specs/U46-c64re-native-rpc.md D10): they read and drive the board through the
// base's tables (g_mon_api) and call the registry's operations by name; the device registers no operation of its own. Built so far: ping's "device"
// and "limits" (U46 P2), stream/start and stream/stop (P3).
#include "libapi.h"
#include "monlib.h"
#include "devrpc.h"
#include "corever.h"                     // TRX64U_CORE_VERSION: the .cor's version, which pack_cor.sh writes into build/app/ (its --version)
#include <string.h>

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

int param(const devrpc_req_t *r, const char *k) { return json_get(r->q, r->t, r->params, k); }

// An operation of the registry by name, called directly (SvcOps::call; U46 §3: on the poll's task, not through the executor): its OpErr, the reason in
// res->msg. A base without the ops table refuses it here.
int op_call(const char *name, const OpIn *in, int nin, OpResult *res)
{
    const SvcOps *o = g_mon_api->ops;
    memset(res, 0, sizeof(*res));
    if (!o || !o->call) {
        res->code = OPE_UNSUPPORTED;
        strcpy(res->msg, "this base has no operations table");
        return res->code;
    }
    return o->call(name, in, nin, res);
}

// An operation's refusal: RPC_REFUSED with its own message (a refusal without one names the operation and its OpErr)
void op_refused(const char *name, const OpResult *res)
{
    char m[OP_MSG_MAX + 48];
    sbuf_t b;
    sb_init(&b, m, sizeof(m));
    if (res->msg[0]) {
        sb_put(&b, res->msg);
    } else {
        sb_put(&b, name);
        sb_put(&b, " refused it (OpErr ");
        sb_sdec(&b, res->code);
        sb_putc(&b, ')');
    }
    rpc_error(RPC_REFUSED, sb_str(&b));
}

// ---- streams (U46 §3.7) ------------------------------------------------------------------------------------------------------------------------
// The base's stream ids (MultiCore coreapp/src/netops.cc g_stream, the FPGA's ETHSTREAM_ENA bits): 0 the VIC's picture, 1 the audio. 2, the debug
// stream, is not served (§8).
const char *const k_stream_kind[2] = { "video", "audio" };
#define DEST_MAX 36                       // the operation's argument dest (stream.start_to's ArgSpec, base/ops_trx64u.txt): the registry refuses more
unsigned s_streams;                       // bit id: a stream the holder started and has not stopped (D9: its end stops them)

// The stream `kind` names, -1 for anything else
int stream_id(const devrpc_req_t *r)
{
    int k = param(r, "kind");
    for (int id = 0; id < 2; id++) {
        if (json_streq(r->q, r->t, k, k_stream_kind[id])) {
            return id;
        }
    }
    return -1;
}

bool stream_stop(int id, OpResult *res)
{
    OpIn in = in_int("id", id);
    if (op_call("stream.stop", &in, 1, res) != OPE_OK) {
        return false;
    }
    s_streams &= ~(1u << id);
    return true;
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

// stream/start: the address and the port become the operation's dest "<ip>:<port>" (the operation splits it at the first ':' and resolves the host,
// netops.cc stream_start), so `ip` is an address or a name without a port. Without `ip` the operation would stream to the host its setting names
// ("Stream VIC to"): refused. The operation asks ARP for the address up to 25 times 100 ms (§3.7): the poll waits that long.
extern "C" void devrpc_stream_start(const devrpc_req_t *r)
{
    int id = stream_id(r);
    if (id < 0) {
        rpc_error(-32602, "stream/start: kind must be \"video\" or \"audio\"");
        return;
    }
    int ii = param(r, "ip");
    char ip[DEST_MAX + 1];
    int n = json_str(r->q, r->t, ii, ip, sizeof(ip));
    if (!json_is(r->t, ii, JT_STR) || n == 0) {
        rpc_error(-32602, "stream/start: ip is needed: the address the stream goes to (without it the base streams to the host its setting names)");
        return;
    }
    bool name = true;
    for (int i = 0; i < n; i++) {
        char ch = ip[i];
        name = name && ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-');
    }
    if (!name) {
        rpc_error(-32602, "stream/start: ip must be an address or a host name (A-Za-z0-9 . -), its port is `port`");
        return;
    }
    uint64_t port = 11000u + (unsigned)id;
    int pi = param(r, "port");
    if (pi >= 0 && (!json_u64(r->q, r->t, pi, &port) || port < 1 || port > 65535)) {
        rpc_error(-32602, "stream/start: port must be a number 1-65535");
        return;
    }
    char dest[DEST_MAX + 8];
    sbuf_t b;
    sb_init(&b, dest, sizeof(dest));
    if (n > 0) {
        sb_put(&b, ip);
    }
    sb_putc(&b, ':');
    sb_dec(&b, port);
    if (n < 0 || b.full || b.len > DEST_MAX) {
        rpc_error(-32602, "stream/start: ip:port is longer than the 36 characters the base's stream.start_to takes");
        return;
    }
    OpIn in[3] = { in_int("id", id), in_str("dest", sb_str(&b)), in_int("stop_after", 0) };
    OpResult res;
    if (op_call("stream.start_to", in, 3, &res) != OPE_OK) {
        op_refused("stream.start_to", &res);
        return;
    }
    s_streams |= 1u << id;
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "kind", k_stream_kind[id]);
    jw_kstr(w, "dest", dest);
    jw_kstr(w, "message", res.msg);
    jw_end_obj(w);
    rpc_result_end();
}

extern "C" void devrpc_stream_stop(const devrpc_req_t *r)
{
    int id = stream_id(r);
    if (id < 0) {
        rpc_error(-32602, "stream/stop: kind must be \"video\" or \"audio\"");
        return;
    }
    OpResult res;
    if (!stream_stop(id, &res)) {
        op_refused("stream.stop", &res);
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "kind", k_stream_kind[id]);
    jw_kbool(w, "stopped", 1);
    jw_end_obj(w);
    rpc_result_end();
}

// The holder's end (D9): the streams it started and did not stop are stopped. The open upload (P4) and the keys and joystick lines (P7) are let go here
// once they are built.
extern "C" void devrpc_holder_gone(void)
{
    for (int id = 0; id < 2; id++) {
        OpResult res;
        if ((s_streams & (1u << id)) && !stream_stop(id, &res)) {
            char t[OP_MSG_MAX + 80];
            sbuf_t b;
            sb_init(&b, t, sizeof(t));
            sb_put(&b, "the RPC holder is gone; its ");
            sb_put(&b, k_stream_kind[id]);
            sb_put(&b, " stream did not stop: ");
            sb_put(&b, res.msg);
            monlib_log(sb_str(&b));
        }
    }
    s_streams = 0;
}
