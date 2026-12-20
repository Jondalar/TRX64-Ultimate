// The device's own methods of the TRX64 runtime contract (devrpc.h; docs/specs/U46-c64re-native-rpc.md D10): they read and drive the board through the
// base's tables (g_mon_api) and call the registry's operations by name; the device registers no operation of its own. Built so far: ping's "device"
// and "limits" (U46 P2), stream/start and stream/stop (P3), upload/begin, upload/chunk, upload/end and upload/abort (P4).
#include "libapi.h"
#include "monlib.h"
#include "devrpc.h"
#include "corever.h"                     // TRX64U_CORE_VERSION: the .cor's version, which pack_cor.sh writes into build/app/ (its --version)
#include "../ring/trx_sha256.h"          // the ring library's SHA-256 (C linkage; linked once into the app, app/toml_b.toml)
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

// ---- uploads (U46 §3.10) -----------------------------------------------------------------------------------------------------------------------
#define UPLOAD_SUB  "c64re"                // the core folder's sub folder the uploads go to (D13)
#define UPLOAD_NAME_MAX 48                 // characters of the given name kept (§3.10)
#define PATH_CAP    256                    // the folder and a file in it; a longer path is refused (core_folder answers false when it does not fit)
#define LIST_N      16                     // entries of one listing of the folder (a heap block while upload/begin cleans it)

// The open upload, from api->mem between upload/begin and its end (app/toml_b.toml counts it in the monitor's heap_peak): the file, its number, the
// bytes promised and received, the hash so far and the one promised, the first bytes (the content's type at upload/end) and the file's name in the
// folder, "<n>-<name>" (10 digits, '-', 48 characters, an extension of 4 the end may add, the NUL).
struct Upload {
    SvcFile *f;
    uint32_t n, size, received;
    TrxSha256 sha;
    uint8_t want[32];
    uint8_t head[16];
    char name[64];
};
static_assert(sizeof(Upload) == 232 + sizeof(SvcFile *), "the open upload's size changed: app/toml_b.toml's heap_peak of the monitor follows it");
Upload *s_up;                             // the one open upload, null: none
uint32_t s_uploads;                       // the highest <n> given since the start (n counts the uploads; the folder's own names are counted in)

int hexval(char ch)
{
    return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
}

void hex32(const uint8_t *h, char *out)
{
    for (int i = 0; i < 32; i++) {
        out[2 * i] = "0123456789abcdef"[h[i] >> 4];
        out[2 * i + 1] = "0123456789abcdef"[h[i] & 15];
    }
    out[64] = 0;
}

bool same_path(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a, y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) {
            return false;
        }
        if (!x) {
            return true;
        }
    }
}

// The folder's path into out (PATH_CAP): false when the core was not started from a .cor (no folder) or the base has no core_folder
bool upload_folder(char *out)
{
    const SvcCtx *c = g_mon_api->ctx;
    out[0] = 0;
    return SVC_HAS(c, core_folder) && c->core_folder(UPLOAD_SUB, out, PATH_CAP) && out[0];
}

bool join(char *out, const char *folder, const char *name)
{
    sbuf_t b;
    sb_init(&b, out, PATH_CAP);
    sb_put(&b, folder);
    sb_putc(&b, '/');
    sb_put(&b, name);
    sb_str(&b);
    return !b.full && b.len < PATH_CAP - 1;
}

// <n> of a name "<n>-...", 0 for another name
uint32_t name_number(const char *s)
{
    uint64_t n = 0;
    int i = 0;
    for (; s[i] >= '0' && s[i] <= '9' && i < 10; i++) {
        n = n * 10 + (uint64_t)(s[i] - '0');
    }
    return i && s[i] == '-' && n <= 0xFFFFFFFFu ? (uint32_t)n : 0;
}

// §3.10 Cleanup: every file of the folder that no medium holds (plat_media roles 0, the cartridge, and 1, drive A) is removed; the highest <n> of the
// names left goes to *top. Listed LIST_N at a time (whole names with SvcFs::list_long, base 3.3; else SvcFs::list) until a pass removes nothing.
// 0: done; RPC_NO_MEMORY: no block for the listing; RPC_REFUSED: the folder cannot be listed.
int clean_folder(const char *folder, uint32_t *top)
{
    const SvcFs *fs = g_mon_api->fs;
    char held[2][PATH_CAP], path[PATH_CAP];
    for (int r = 0; r < 2; r++) {
        if (plat_media(r, held[r], PATH_CAP) <= 0) {
            held[r][0] = 0;
        }
    }
    bool whole = SVC_HAS(fs, list_long);
    void *buf = g_mon_api->mem->malloc(LIST_N * (uint32_t)(whole ? sizeof(SvcFsEntryLong) : sizeof(SvcFsEntry)));
    if (!buf) {
        return RPC_NO_MEMORY;
    }
    int rc = 0;
    for (;;) {
        int n = whole ? fs->list_long(folder, (SvcFsEntryLong *)buf, LIST_N) : fs->list(folder, (SvcFsEntry *)buf, LIST_N);
        if (n < 0) {
            rc = RPC_REFUSED;
            break;
        }
        int removed = 0;
        uint32_t hi = 0;
        for (int i = 0; i < n; i++) {
            const char *nm = whole ? ((SvcFsEntryLong *)buf)[i].name : ((SvcFsEntry *)buf)[i].name;
            if (whole ? ((SvcFsEntryLong *)buf)[i].dir : ((SvcFsEntry *)buf)[i].dir) {
                continue;
            }
            bool keep = !join(path, folder, nm) || (held[0][0] && same_path(path, held[0])) || (held[1][0] && same_path(path, held[1]));
            if (!keep && fs->remove(path)) {
                removed++;
            } else if (name_number(nm) > hi) {
                hi = name_number(nm);
            }
        }
        if (!removed || n < LIST_N) {
            *top = hi;
            break;
        }
    }
    g_mon_api->mem->free(buf);
    return rc;
}

// The last part of a given name: after its last '/' or '\\'
const char *last_part(const char *given)
{
    const char *p = given;
    for (const char *q = given; *q; q++) {
        if (*q == '/' || *q == '\\') {
            p = q + 1;
        }
    }
    return p;
}

// The upload's name in the folder: "<n>-" and the last part of the given name, every character outside A-Za-z0-9._- made '_', at most
// UPLOAD_NAME_MAX characters (a longer one keeps its extension of up to 4 characters behind the cut). out holds 64 bytes.
void upload_name(uint32_t n, const char *given, char *out)
{
    const char *p = last_part(given);
    int len = (int)strlen(p);
    const char *dot = strrchr(p, '.');
    int ext = dot && dot != p && (int)strlen(dot) <= 5 ? (int)strlen(dot) : 0;
    int stem = len > UPLOAD_NAME_MAX ? UPLOAD_NAME_MAX - ext : len;     // a longer name: the stem's end goes, the extension stays
    sbuf_t b;
    sb_init(&b, out, 64);
    sb_dec(&b, n);
    sb_putc(&b, '-');
    for (int i = 0; i < len; i++) {
        if (i == stem) {
            i = len - ext;
            if (i >= len) {
                break;
            }
        }
        char ch = p[i];
        bool safe = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
        sb_putc(&b, safe ? ch : '_');
    }
    sb_str(&b);
}

// §3.3: the type of a file by its content: "g64", "g71", "crt" by the signature at its start, "d64", "d71", "d81" by its size; null for anything else
// (a PRG). The extension upload/end gives it, so the path mounts (the drive library mounts by extension).
const char *media_ext(const uint8_t *head, uint32_t size)
{
    if (size >= 8 && !memcmp(head, "GCR-1541", 8)) {
        return "g64";
    }
    if (size >= 8 && !memcmp(head, "GCR-1571", 8)) {
        return "g71";
    }
    if (size >= 16 && !memcmp(head, "C64 CARTRIDGE   ", 16)) {
        return "crt";
    }
    switch (size) {
    case 174848: case 175531: case 196608: case 197376: return "d64";
    case 349696: case 351062: return "d71";
    case 819200: case 822400: return "d81";
    default: return 0;
    }
}

// The open upload ends: its file closed, removed when `remove` (an abort, a failed write, a hash mismatch, the holder's end), its state freed
void upload_drop(bool remove)
{
    if (!s_up) {
        return;
    }
    const SvcFs *fs = g_mon_api->fs;
    if (s_up->f) {
        fs->close(s_up->f);
    }
    char folder[PATH_CAP], path[PATH_CAP];
    if (remove && upload_folder(folder) && join(path, folder, s_up->name)) {
        fs->remove(path);
    }
    g_mon_api->mem->free(s_up);
    s_up = 0;
}

// The id of an upload/chunk, end or abort: true when it is the open upload's "u<n>"; else -32602 for `m` and false
bool upload_is(const devrpc_req_t *r, const char *m)
{
    char id[16], want[16];
    sbuf_t b;
    sb_init(&b, want, sizeof(want));
    if (s_up) {
        sb_putc(&b, 'u');
        sb_dec(&b, s_up->n);
    }
    sb_str(&b);
    if (s_up && json_str(r->q, r->t, param(r, "id"), id, sizeof(id)) > 0 && !strcmp(id, want)) {
        return true;
    }
    char t[96];
    sb_init(&b, t, sizeof(t));
    sb_put(&b, m);
    sb_put(&b, s_up ? ": id must be the open upload's, " : ": no upload is open");
    if (s_up) {
        sb_put(&b, want);
    }
    rpc_error(-32602, sb_str(&b));
    return false;
}

void refuse(int code, const char *m, const char *what, const char *arg = 0)
{
    char t[PATH_CAP + 160];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_put(&b, m);
    sb_put(&b, ": ");
    sb_put(&b, what);
    if (arg) {
        sb_put(&b, arg);
    }
    rpc_error(code, sb_str(&b));
}

// Base64 (RFC 4648, padded) decoded in place: the bytes overwrite the text from its start, never ahead of the characters still to be read. Their
// count, or -1 for a text that is no base64 (a length that is no multiple of 4, a character outside the alphabet, padding before the end).
int b64_decode(char *s, int n)
{
    if (n % 4) {
        return -1;
    }
    int o = 0;
    for (int i = 0; i < n; i += 4) {
        int v[4], pad = 0;
        for (int k = 0; k < 4; k++) {
            char ch = s[i + k];
            v[k] = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52 : ch == '+' ? 62
                 : ch == '/' ? 63 : -1;
            if (ch == '=' && k >= 2 && i + 4 == n) {
                v[k] = 0;
                pad++;
            } else if (v[k] < 0 || pad) {
                return -1;
            }
        }
        uint32_t w = (uint32_t)(v[0] << 18 | v[1] << 12 | v[2] << 6 | v[3]);
        s[o++] = (char)(w >> 16);
        if (pad < 2) {
            s[o++] = (char)(w >> 8);
        }
        if (pad < 1) {
            s[o++] = (char)w;
        }
    }
    return o;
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

// upload/begin: one upload at a time; the folder is the core's own (D13), made at the first upload, cleaned at each (§3.10). The file is made empty and
// opened for writing (SvcFs: save(path, "", 0), then open(path, true)).
extern "C" void devrpc_upload_begin(const devrpc_req_t *r)
{
    static const char *const M = "upload/begin";
    if (s_up) {
        char t[16];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_putc(&b, 'u');
        sb_dec(&b, s_up->n);
        refuse(RPC_REFUSED, M, "an upload is open: end or abort ", sb_str(&b));
        return;
    }
    char given[PATH_CAP], sha[72];
    uint64_t size = 0;
    if (json_str(r->q, r->t, param(r, "name"), given, sizeof(given)) <= 0) {
        refuse(-32602, M, "name is needed (a file name of at most 255 characters)");
        return;
    }
    if (!last_part(given)[0]) {
        refuse(-32602, M, "name has no file name after its last slash: ", given);
        return;
    }
    bool hex = json_str(r->q, r->t, param(r, "sha256"), sha, sizeof(sha)) == 64;
    for (int i = 0; hex && i < 64; i++) {
        hex = hexval(sha[i]) >= 0;
    }
    if (!hex) {
        refuse(-32602, M, "sha256 must be the file's SHA-256 as 64 hex digits");
        return;
    }
    if (!json_u64(r->q, r->t, param(r, "size"), &size)) {
        refuse(-32602, M, "size must be the file's length in bytes");
        return;
    }
    if (size == 0 || size > DEVRPC_MAX_UPLOAD) {
        refuse(RPC_REFUSED, M, "size must be 1 to 8454144 bytes (the largest file the device runs, an EasyFlash 3 CRT)");
        return;
    }
    const SvcFs *fs = g_mon_api->fs;
    char folder[PATH_CAP], path[PATH_CAP];
    if (!fs || !upload_folder(folder)) {
        refuse(RPC_REFUSED, M, "no core folder: the core was not started from a .cor, so it has no folder on a medium");
        return;
    }
    uint64_t fsz = 0;
    bool dir = false;
    if (!(fs->stat(folder, &fsz, &dir) && dir) && !(fs->mkdir(folder) && fs->stat(folder, &fsz, &dir) && dir)) {
        refuse(RPC_REFUSED, M, "the folder cannot be made: ", folder);
        return;
    }
    uint32_t top = 0;
    int rc = clean_folder(folder, &top);
    if (rc) {
        refuse(rc, M, rc == RPC_NO_MEMORY ? "no memory to list the folder " : "the folder cannot be listed: ", folder);
        return;
    }
    uint32_t n = (top > s_uploads ? top : s_uploads) + 1;
    Upload *u = (Upload *)g_mon_api->mem->malloc(sizeof(Upload));
    if (!u) {
        refuse(RPC_NO_MEMORY, M, "no memory for the upload");
        return;
    }
    memset(u, 0, sizeof(*u));
    uint8_t none = 0;
    upload_name(n, given, u->name);
    if (!join(path, folder, u->name)) {
        g_mon_api->mem->free(u);
        refuse(RPC_REFUSED, M, "the core folder's path and the name are too long: ", folder);
        return;
    }
    if (!fs->save(path, &none, 0) || !(u->f = fs->open(path, true)) || !fs->writable(u->f)) {
        if (u->f) {
            fs->close(u->f);
        }
        fs->remove(path);
        g_mon_api->mem->free(u);
        refuse(RPC_REFUSED, M, "the file cannot be written: ", path);
        return;
    }
    u->n = s_uploads = n;
    u->size = (uint32_t)size;
    for (int i = 0; i < 32; i++) {
        u->want[i] = (uint8_t)(hexval(sha[2 * i]) << 4 | hexval(sha[2 * i + 1]));
    }
    trx_sha_init(&u->sha);
    s_up = u;
    char id[16];
    sbuf_t b;
    sb_init(&b, id, sizeof(id));
    sb_putc(&b, 'u');
    sb_dec(&b, n);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "id", sb_str(&b));
    jw_ku64(w, "max_chunk", DEVRPC_MAX_CHUNK);
    jw_end_obj(w);
    rpc_result_end();
}

// upload/chunk: the chunks in order (the hash runs over them as they come), each at most DEVRPC_MAX_CHUNK bytes, none past `size`. data_b64 is
// decoded in place in the request's text (devrpc_req_t) and written with SvcFs::write; a failed write ends the upload and removes its file.
extern "C" void devrpc_upload_chunk(const devrpc_req_t *r)
{
    static const char *const M = "upload/chunk";
    if (!upload_is(r, M)) {
        return;
    }
    uint64_t off = 0;
    if (!json_u64(r->q, r->t, param(r, "offset"), &off) || off != s_up->received) {
        char t[16];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_dec(&b, s_up->received);
        refuse(-32602, M, "offset must be the bytes received so far (chunks come in order): ", sb_str(&b));
        return;
    }
    int di = param(r, "data_b64");
    if (!json_is(r->t, di, JT_STR)) {
        refuse(-32602, M, "data_b64 is needed (the chunk's bytes in base64)");
        return;
    }
    int len = r->t[di].end - r->t[di].start;
    int pads = len >= 1 && r->q[r->t[di].end - 1] == '=' ? (len >= 2 && r->q[r->t[di].end - 2] == '=' ? 2 : 1) : 0;
    uint64_t bytes = (uint64_t)len / 4 * 3 - (uint64_t)pads;
    if (len % 4 == 0 && bytes > DEVRPC_MAX_CHUNK) {
        refuse(-32602, M, "a chunk is at most 11904 bytes (ping's limits.max_chunk)");
        return;
    }
    if (len % 4 == 0 && s_up->received + bytes > s_up->size) {
        refuse(-32602, M, "the chunk goes past the size upload/begin gave");
        return;
    }
    uint8_t *p = (uint8_t *)r->q + r->t[di].start;
    int n = b64_decode((char *)p, len);
    if (n < 0) {
        refuse(-32602, M, "data_b64 is no base64 (RFC 4648, padded)");
        return;
    }
    if (n && !g_mon_api->fs->write(s_up->f, s_up->received, p, (uint32_t)n)) {
        char t[16];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_dec(&b, s_up->received);
        upload_drop(true);
        refuse(RPC_REFUSED, M, "the write failed (the medium may be full): the file is removed and the upload ended, at byte ", sb_str(&b));
        return;
    }
    for (int i = 0; i < n && s_up->received + (uint32_t)i < sizeof(s_up->head); i++) {
        s_up->head[s_up->received + (uint32_t)i] = p[i];
    }
    trx_sha_add(&s_up->sha, p, (uint32_t)n);
    s_up->received += (uint32_t)n;
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "received", s_up->received);
    jw_end_obj(w);
    rpc_result_end();
}

// upload/end: every byte there and the hash the one promised, else refused (a hash that differs removes the file). A disk or a cartridge gets the
// extension of its content (§3.3), so the path mounts; a PRG and anything else keeps its name.
extern "C" void devrpc_upload_end(const devrpc_req_t *r)
{
    static const char *const M = "upload/end";
    if (!upload_is(r, M)) {
        return;
    }
    if (s_up->received < s_up->size) {
        char t[40];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_dec(&b, s_up->received);
        sb_put(&b, " of ");
        sb_dec(&b, s_up->size);
        refuse(-32602, M, "not every byte is there: received ", sb_str(&b));
        return;
    }
    uint8_t got[32];
    char hex[65];
    trx_sha_final(&s_up->sha, got);
    hex32(got, hex);
    if (memcmp(got, s_up->want, 32)) {
        upload_drop(true);
        refuse(RPC_REFUSED, M, "the file's SHA-256 is not the sha256 upload/begin gave, the file is removed: ", hex);
        return;
    }
    const SvcFs *fs = g_mon_api->fs;
    fs->sync(s_up->f);
    fs->close(s_up->f);
    s_up->f = 0;
    char folder[PATH_CAP], path[PATH_CAP], to[PATH_CAP];
    if (!upload_folder(folder) || !join(path, folder, s_up->name)) {
        upload_drop(true);
        refuse(RPC_REFUSED, M, "the core folder is gone");
        return;
    }
    const char *ext = media_ext(s_up->head, s_up->size);
    char *dot = strrchr(s_up->name, '.');
    if (ext && !(dot && same_path(dot + 1, ext))) {
        char *cut = dot && dot != strchr(s_up->name, '-') + 1 ? dot : s_up->name + strlen(s_up->name);
        *cut = '.';
        strcpy(cut + 1, ext);
        if (!join(to, folder, s_up->name) || !fs->rename(path, to)) {
            fs->remove(path);
            upload_drop(false);
            refuse(RPC_REFUSED, M, "the file could not take the extension of its content, it is removed: ", path);
            return;
        }
        strcpy(path, to);
    }
    uint32_t size = s_up->size;
    upload_drop(false);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "path", path);
    jw_ku64(w, "size", size);
    jw_kstr(w, "sha256", hex);
    jw_end_obj(w);
    rpc_result_end();
}

extern "C" void devrpc_upload_abort(const devrpc_req_t *r)
{
    if (!upload_is(r, "upload/abort")) {
        return;
    }
    upload_drop(true);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kbool(w, "ok", 1);
    jw_end_obj(w);
    rpc_result_end();
}

// The holder's end (D9): the streams it started and did not stop are stopped, an upload it did not end is removed. The keys and joystick lines (P7)
// are let go here once they are built.
extern "C" void devrpc_holder_gone(void)
{
    if (s_up) {
        char t[96];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_put(&b, "the RPC holder is gone; its upload ");
        sb_put(&b, s_up->name);
        sb_put(&b, " did not end and is removed");
        monlib_log(sb_str(&b));
        upload_drop(true);
    }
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
