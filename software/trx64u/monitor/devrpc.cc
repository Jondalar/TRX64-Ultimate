// The device's own methods of the TRX64 runtime contract (devrpc.h; docs/specs/U46-c64re-native-rpc.md D10): they read and drive the board through the
// base's tables (g_mon_api) and call the registry's operations by name; the device registers no operation of its own. Built so far: ping's "device"
// and "limits" (U46 P2), stream/start and stream/stop (P3), upload/begin, upload/chunk, upload/end and upload/abort (P4), media/mount, media/unmount,
// runtime/run_prg and session/load_prg (P5), session/drive_status, session/drive_power, session/drive_reset, session/reset and session/power (P6).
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
// The longest upload path a held medium is still named by: the base passes a slot's spec in Settings::MOUNT_VAL_LEN (200) bytes with its NUL
// (MultiCore coreapp/src/hookhost.cc), and a drive's spec puts "unlinked " (9 characters) before the path (coreapp/cores/cbm1541.cc drive_spec). A
// longer path is named by no role (plat_media answers 0), so the next upload/begin would remove the file while it is mounted.
#define HELD_PATH_MAX 190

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

// ---- media and programs (U46 §3.3) -------------------------------------------------------------------------------------------------------------
// media/mount hashes the file in pieces of HASH_PIECE from api->mem, freed before it returns. It is smaller than lib_monitor.cc's listing of 64
// SvcFsEntry, which with the holder, the open upload and an open file sets the monitor's heap_peak (app/toml_b.toml): 40036 + 236 + 24 + 4096 = 44392.
#define HASH_PIECE 4096u
static_assert(HASH_PIECE <= 64 * sizeof(SvcFsEntry), "media/mount's piece of the hash outgrew plat_dir's listing: app/toml_b.toml's heap_peak of the monitor follows it");
#define DRIVE_SLOT "drive_a"              // drive A, the one drive of trx64u (the drive library's slot, MultiCore cbm1541.cc slot_ok)

// The results of the media, program, drive and machine methods end with where the machine stands, read after the operation returned (§3)
void where_end(jw_t *w, bool cycles = false)
{
    rpc_where(w, cycles);
    jw_end_obj(w);
    rpc_result_end();
}

// A string param into buf: its length; 0 when it is absent or empty; -1 when it is no string or does not fit
int str_param(const devrpc_req_t *r, const char *k, char *buf, int cap)
{
    int i = param(r, k);
    buf[0] = 0;
    if (i < 0 || json_is(r->t, i, JT_NULL)) {
        return 0;
    }
    return json_str(r->q, r->t, i, buf, cap);
}

bool present(const devrpc_req_t *r, const char *k)
{
    int i = param(r, k);
    return i >= 0 && !json_is(r->t, i, JT_NULL);
}

// A path param (a file on the device, at most FS_PATH_MAX - 1 characters, the operations' ArgSpec path): false with -32602 for `m` when there is none.
// bytes_b64 is refused first: the device runs files on its media, C64RE uploads them (§3.10).
bool path_param(const devrpc_req_t *r, const char *m, const char *k, char *path)
{
    if (present(r, "bytes_b64")) {
        refuse(-32602, m, "bytes_b64 is not taken: upload it first (upload/begin, upload/chunk, upload/end) and give the path upload/end answers");
        return false;
    }
    if (str_param(r, k, path, FS_PATH_MAX) <= 0) {
        refuse(-32602, m, k, " is needed: a file on the device (what upload/end answered), at most 519 characters");
        return false;
    }
    return true;
}

// The extension of a path (after the last '.' of its last part), "" for none
const char *path_ext(const char *path)
{
    const char *p = last_part(path), *dot = strrchr(p, '.');
    return dot && dot != p ? dot + 1 : "";
}

// A state value of the base by name (null: none, or a base without the ops table)
const char *state(const char *name) { return g_mon_api->ops && g_mon_api->ops->state ? g_mon_api->ops->state(name, 0) : 0; }

// Drive A's bus ID: the value of its setting "Drive Bus ID" ("8" .. "11", the state set.<key>), 8 (the setting's default) when the base does not tell
uint64_t bus_id()
{
    const char *id = state("set.Drive_Bus_ID");
    uint64_t v = 0;
    int n = 0;
    for (; id && id[n] >= '0' && id[n] <= '9' && n < 3; n++) {
        v = v * 10 + (uint64_t)(id[n] - '0');
    }
    return n ? v : 8;
}

// The unit of a drive method or a disk (as the TRX64 daemon reads it, main.rs unit_param): `unit`, else `slot` 8-11, else `role` "driveN", else 8.
// Then the drive: trx64u has drive A only, on the bus ID its setting "Drive Bus ID" names (8-11, base/menu.toml). False with -32602 for `m`.
bool drive_unit(const devrpc_req_t *r, const char *m, uint64_t *unit)
{
    uint64_t u = 8, s = 0;
    char role[16];
    if (json_u64(r->q, r->t, param(r, "unit"), &u)) {
    } else if (json_u64(r->q, r->t, param(r, "slot"), &s) && s >= 8 && s <= 11) {
        u = s;
    } else if (str_param(r, "role", role, sizeof(role)) > 0) {
        const char *d = !strncmp(role, "drive", 5) ? role + 5 : role;
        uint64_t v = 0;
        int n = 0;
        for (; d[n] >= '0' && d[n] <= '9' && n < 4; n++) {
            v = v * 10 + (uint64_t)(d[n] - '0');
        }
        u = n && !d[n] ? v : 8;
    }
    char t[64];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_put(&b, "unit ");
    sb_dec(&b, u);
    if (u < 8 || u > 11) {
        refuse(-32602, m, sb_str(&b), ": a drive answers to 8-11");
        return false;
    }
    uint64_t bus = bus_id();
    if (u != bus) {
        sb_put(&b, ": no drive there; drive A answers to ");
        sb_dec(&b, bus);
        refuse(-32602, m, sb_str(&b), " (its setting Drive Bus ID)");
        return false;
    }
    *unit = u;
    return true;
}

// The load address of a program file (behind the 26 bytes of a .P00 header, as c64core.cc read_prg) and its bytes after it. 0, or -32602 sent for `m`.
int prg_head(const char *m, const char *path, uint32_t *load, uint32_t *bytes)
{
    const SvcFs *fs = g_mon_api->fs;
    SvcFile *f = fs ? fs->open(path, false) : 0;
    if (!f) {
        refuse(-32602, m, "cannot open ", path);
        return -1;
    }
    uint64_t size = fs->fsize(f);
    uint32_t skip = same_path(path_ext(path), "p00") ? 0x1A : 0;
    uint8_t h[2] = { 0, 0 };
    bool ok = size >= skip + 2 && size <= skip + 2 + 0x10000 && fs->read(f, skip, h, 2);
    fs->close(f);
    if (!ok) {
        refuse(-32602, m, "the file is no program (shorter than its 2-byte load address, or longer than 64 KB): ", path);
        return -1;
    }
    *load = (uint32_t)(h[0] | h[1] << 8);
    *bytes = (uint32_t)(size - skip - 2);
    return 0;
}

// `run` of runtime/run_prg (as the daemon reads it, main.rs parse_run_param): a number 0-65535, or hex text with $, 0x or nothing in front. 1: given,
// 0: absent or null, -1: refused (-32602 sent).
int run_param(const devrpc_req_t *r, const char *m, uint32_t *run)
{
    int i = param(r, "run");
    uint64_t v;
    char t[16];
    if (i < 0 || json_is(r->t, i, JT_NULL)) {
        return 0;
    }
    if (json_u64(r->q, r->t, i, &v)) {
        if (v <= 0xFFFF) {
            *run = (uint32_t)v;
            return 1;
        }
    } else if (json_str(r->q, r->t, i, t, sizeof(t)) > 0) {
        const char *h = t[0] == '$' ? t + 1 : (t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) ? t + 2 : t;
        uint32_t a = 0;
        int n = (int)strlen(h);
        bool hex = n >= 1 && n <= 4;
        for (int k = 0; hex && k < n; k++) {
            hex = hexval(h[k]) >= 0;
            a = a << 4 | (uint32_t)(hex ? hexval(h[k]) : 0);
        }
        if (hex) {
            *run = a;
            return 1;
        }
    }
    refuse(-32602, m, "run must be an address 0-65535: a number, or hex text such as 0840, $0840 or 0x0840");
    return -1;
}

// The image's SHA-256 as 64 hex digits into hex: the file read in HASH_PIECE pieces. 0; RPC_NO_MEMORY: no piece; RPC_REFUSED: a read failed.
int file_sha(const char *path, char *hex)
{
    const SvcFs *fs = g_mon_api->fs;
    uint8_t *piece = (uint8_t *)g_mon_api->mem->malloc(HASH_PIECE);
    if (!piece) {
        return RPC_NO_MEMORY;
    }
    SvcFile *f = fs->open(path, false);
    uint64_t size = f ? fs->fsize(f) : 0;
    TrxSha256 s;
    trx_sha_init(&s);
    bool ok = f != 0;
    for (uint64_t off = 0; ok && off < size; off += HASH_PIECE) {
        uint32_t n = size - off < HASH_PIECE ? (uint32_t)(size - off) : HASH_PIECE;
        ok = fs->read(f, off, piece, n);
        trx_sha_add(&s, piece, n);
    }
    if (f) {
        fs->close(f);
    }
    g_mon_api->mem->free(piece);
    uint8_t h[32];
    trx_sha_final(&s, h);
    hex32(h, hex);
    return ok ? 0 : RPC_REFUSED;
}

// A program operation (prg.run, prg.load, prg.load_reset): its refusal sent as -32013; true when it queued the program
bool prg_op(const char *op, const char *path, int start)
{
    OpIn in[2] = { in_str("path", path), in_int("start", start) };
    OpResult res;
    if (op_call(op, in, start >= 0 ? 2 : 1, &res) != OPE_OK) {
        op_refused(op, &res);
        return false;
    }
    return true;
}

// ---- drives and machine (U46 §3.4, §3.5) -------------------------------------------------------------------------------------------------------
// Drive A runs when its setting "Drive" is "Enabled" (base/menu.toml, apply drive.set_power) and the drive has a type: CbmDrive::set_power (MultiCore
// app/lib/cbm1541/d1541_drive.cc) keeps it off without one, and the state hw.drive_a names the type once a ROM made the drive a 1541, 1571 or 1581.
bool drive_powered()
{
    const char *on = state("set.Drive");
    return on && !strcmp(on, "Enabled") && state("hw.drive_a");
}

// The setting "Drive" by settings.set, so the menu and the .cfg say what the drive does: the base applies it at once (drive.set_power). Its refusal
// sent as -32013.
bool drive_setting(bool on)
{
    OpIn in[2] = { in_str("key", "Drive"), in_str("value", on ? "Enabled" : "Disabled") };
    OpResult res;
    if (op_call("settings.set", in, 2, &res) != OPE_OK) {
        op_refused("settings.set", &res);
        return false;
    }
    return true;
}

// The image types a drive type mounts as it is (CbmDrive::mount: .d71 and .g71 in a 1571, .d81 in a 1581). A mount of another type makes the drive
// that type when its gateware and ROMs allow, which no state tells.
void drive_kinds(jw_t *w, const char *type)
{
    static const char *const k1541[] = { "d64", "g64", 0 }, *const k1571[] = { "d64", "g64", "d71", "g71", 0 }, *const k1581[] = { "d81", 0 };
    const char *const *k = !type ? 0 : !strcmp(type, "1541") ? k1541 : !strcmp(type, "1571") ? k1571 : !strcmp(type, "1581") ? k1581 : 0;
    jw_key(w, "kinds");
    jw_arr(w);
    for (; k && *k; k++) {
        jw_str(w, *k);
    }
    jw_end_arr(w);
}

// session/power "off": the plat ms of its answer (| 1), 0 when none is due. devrpc_poll calls machine.power_off POWER_OFF_MS after it.
#define POWER_OFF_MS 200u
uint32_t s_power_off_at;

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
    if (strlen(path) + 4 > HELD_PATH_MAX) {                              // upload/end may give the name an extension of 4
        g_mon_api->mem->free(u);
        refuse(RPC_REFUSED, M, "the core folder's path is too long to keep a mounted upload (190 characters with the file's name): ", folder);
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

// media/mount: the type by content (the extension upload/end gave it must agree: the drive library mounts by extension, MultiCore d1541_drive.cc
// CbmDrive::mount). A disk goes into drive A by drive.mount("drive_a", path, rw | ro); a cartridge runs by crt.run(path), its cold start. The hash is
// taken before the operation, so a file that cannot be read leaves the machine as it is.
extern "C" void devrpc_media_mount(const devrpc_req_t *r)
{
    static const char *const M = "media/mount";
    char path[FS_PATH_MAX];
    if (!path_param(r, M, "path", path)) {
        return;
    }
    if (present(r, "cart_type")) {
        refuse(-32602, M, "cart_type is not taken: the device runs .crt files, whose header names the type");
        return;
    }
    const SvcFs *fs = g_mon_api->fs;
    SvcFile *f = fs ? fs->open(path, false) : 0;
    if (!f) {
        refuse(-32602, M, "cannot open ", path);
        return;
    }
    uint64_t size = fs->fsize(f);
    uint8_t head[16];
    memset(head, 0, sizeof(head));
    bool got = fs->read(f, 0, head, size < sizeof(head) ? (uint32_t)size : (uint32_t)sizeof(head));
    fs->close(f);
    const char *type = got && size <= 0xFFFFFFFFu ? media_ext(head, (uint32_t)size) : 0;
    if (!type) {
        refuse(-32602, M, "not a disk or cartridge image by its content (a PRG goes to runtime/run_prg): ", path);
        return;
    }
    const char *ext = path_ext(path);
    if (!same_path(ext, type)) {
        char t[64];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_put(&b, "its content is a ");
        sb_put(&b, type);
        sb_put(&b, ", its extension .");
        sb_put(&b, ext);
        refuse(-32602, M, sb_str(&b), " (the drive mounts by extension; upload/end names a file by its content)");
        return;
    }
    bool cart = !strcmp(type, "crt");
    uint64_t unit = 0;
    if (!cart && !drive_unit(r, M, &unit)) {
        return;
    }
    int wp = param(r, "write_protected");
    if (!cart && wp >= 0 && !json_is(r->t, wp, JT_TRUE) && !json_is(r->t, wp, JT_FALSE) && !json_is(r->t, wp, JT_NULL)) {
        refuse(-32602, M, "write_protected must be true or false");
        return;
    }
    char sha[65];
    int rc = file_sha(path, sha);
    if (rc) {
        refuse(rc, M, rc == RPC_NO_MEMORY ? "no memory to hash " : "the file cannot be read (the medium is gone?): ", path);
        return;
    }
    OpResult res;
    const char *op = cart ? "crt.run" : "drive.mount";
    OpIn in[3] = { in_str("slot", DRIVE_SLOT), in_str("path", path), in_str("mode", json_is(r->t, wp, JT_TRUE) ? "ro" : "rw") };
    if ((cart ? op_call(op, &in[1], 1, &res) : op_call(op, in, 3, &res)) != OPE_OK) {
        op_refused(op, &res);
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "mountedPath", path);
    jw_kstr(w, "type", type);
    if (cart) {
        jw_kstr(w, "slot", "cartridge");
    } else {
        jw_ku64(w, "slot", unit);
    }
    jw_kstr(w, "sha256", sha);
    where_end(w);
}

// media/unmount: role "cartridge" or slot 0 takes the cartridge out (c64.remove_cart: the machine is cold reset); role "auto" the cartridge when one is
// in (plat_media role 0), else the disk; else the disk of the unit's drive (drive.eject("drive_a")).
extern "C" void devrpc_media_unmount(const devrpc_req_t *r)
{
    static const char *const M = "media/unmount";
    char role[16], held[8];
    uint64_t slot = 1, unit = 0;
    str_param(r, "role", role, sizeof(role));
    json_u64(r->q, r->t, param(r, "slot"), &slot);
    bool cart = !strcmp(role, "cartridge") || slot == 0 || (!strcmp(role, "auto") && plat_media(0, held, sizeof(held)) > 0);
    if (!cart && !drive_unit(r, M, &unit)) {
        return;
    }
    OpResult res;
    OpIn in = in_str("slot", DRIVE_SLOT);
    const char *op = cart ? "c64.remove_cart" : "drive.eject";
    if (op_call(op, &in, cart ? 0 : 1, &res) != OPE_OK) {
        op_refused(op, &res);
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kbool(w, "ok", 1);
    where_end(w);
}

// runtime/run_prg: without `run` prg.run(path) (reset, the file placed, RUN for a program at $0801, else SYS at its load address: c64core.cc's run
// machine); with `run` prg.load(path, run) (the CPU's address set, or SYS typed). The operations answer when the job is queued, the machine runs it
// once it is at READY; the file is read before they answer.
extern "C" void devrpc_run_prg(const devrpc_req_t *r)
{
    static const char *const M = "runtime/run_prg";
    char path[FS_PATH_MAX];
    uint32_t load, bytes, run = 0;
    if (!path_param(r, M, "prg_path", path)) {
        return;
    }
    int given = run_param(r, M, &run);
    if (given < 0 || prg_head(M, path, &load, &bytes) || !prg_op(given ? "prg.load" : "prg.run", path, given ? (int)run : -1)) {
        return;
    }
    char action[48];
    sbuf_t b;
    sb_init(&b, action, sizeof(action));
    if (given || load != 0x0801) {
        sb_put(&b, "g $");
        sb_hex(&b, given ? run : load, 4);
        sb_put(&b, given ? "" : " (default = load address)");
    } else {
        sb_put(&b, "BASIC RUN");
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "loadAddress", load);
    jw_kstr(w, "action", sb_str(&b));
    where_end(w);
}

// session/load_prg: prg.load_reset(path): the machine reset, the file placed where its header says with the BASIC pointers set, READY, nothing typed.
// The daemon pokes without a reset; the device cannot place a file in a running machine, so the answer says reset: true.
extern "C" void devrpc_load_prg(const devrpc_req_t *r)
{
    static const char *const M = "session/load_prg";
    char path[FS_PATH_MAX];
    uint32_t load, bytes;
    if (!path_param(r, M, "prg_path", path)) {
        return;
    }
    if (present(r, "run")) {
        refuse(-32602, M, "run is not taken: runtime/run_prg does it");
        return;
    }
    if (prg_head(M, path, &load, &bytes)) {
        return;
    }
    uint64_t want = load;
    if (present(r, "load_address") && (!json_u64(r->q, r->t, param(r, "load_address"), &want) || want != load)) {
        char t[16];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_putc(&b, '$');
        sb_HEX(&b, load, 4);
        refuse(-32602, M, "load_address must be the file's own (the device loads a file where its header says; rewrite the header before the upload): ",
               sb_str(&b));
        return;
    }
    if (!prg_op("prg.load_reset", path, -1)) {
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "loadAddress", load);
    jw_ku64(w, "endAddress", (load + bytes - 1) & 0xFFFF);
    jw_ku64(w, "bytesLoaded", bytes);
    jw_kbool(w, "reset", 1);
    where_end(w);
}

// session/drive_status: drive A as the base's states tell it (its type, its setting, the image in it); reads only. ledOn, motorOn and track are not
// given: the drive's status word holds its PC and two state bits (trxmon/hw_trx.c hw_drv_stat).
extern "C" void devrpc_drive_status(const devrpc_req_t *r)
{
    static const char *const M = "session/drive_status";
    uint64_t unit;
    if (!drive_unit(r, M, &unit)) {
        return;
    }
    const char *type = state("hw.drive_a"), *image = state("drive.drive_a.image");
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "device", unit);
    jw_kbool(w, "powered", drive_powered());
    kstr_or_null(w, "type", type);
    jw_ku64(w, "busId", unit);
    if (image) {
        char fmt[8];
        const char *e = path_ext(image);
        int n = 0;
        for (; e[n] && n < (int)sizeof(fmt) - 1; n++) {
            fmt[n] = (char)(e[n] >= 'A' && e[n] <= 'Z' ? e[n] + 32 : e[n]);
        }
        fmt[n] = 0;
        jw_key(w, "disk");
        jw_obj(w);
        kstr_or_null(w, "path", state("drive.drive_a.path"));
        jw_kstr(w, "format", fmt);
        jw_end_obj(w);
    } else {
        jw_knull(w, "disk");
    }
    drive_kinds(w, type);
    where_end(w);
}

// session/drive_power: with `on` the setting "Drive" to Enabled or Disabled; without it the drive's power switch pressed off and on (the disk stays
// in it: CbmDrive::set_power keeps the image). A drive that stays off when switched on has no type (no ROM): refused, the setting stays Enabled.
extern "C" void devrpc_drive_power(const devrpc_req_t *r)
{
    static const char *const M = "session/drive_power";
    uint64_t unit;
    if (!drive_unit(r, M, &unit)) {
        return;
    }
    int i = param(r, "on");
    bool bare = i < 0 || json_is(r->t, i, JT_NULL), on = !bare && json_is(r->t, i, JT_TRUE);
    if (!bare && !on && !json_is(r->t, i, JT_FALSE)) {
        refuse(-32602, M, "on must be true or false (none: the power switch pressed off and on)");
        return;
    }
    if ((bare && !drive_setting(false)) || !drive_setting(bare || on)) {
        return;
    }
    if ((bare || on) && !drive_powered()) {
        refuse(RPC_REFUSED, M, "the setting Drive is Enabled but the drive stays off: it has no type yet (no drive ROM; the state hw.drive_a names none)");
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "device", unit);
    if (bare) {
        jw_kbool(w, "reinitialized", 1);
    } else {
        jw_kbool(w, "powered", drive_powered());
    }
    where_end(w);
}

// session/drive_reset: one pulse of the drive's reset (drive.reset("drive_a"): CbmDrive::reset sets its bus ID again and switches it as its setting
// says). The line cannot be held: the drive library has no call for it.
extern "C" void devrpc_drive_reset(const devrpc_req_t *r)
{
    static const char *const M = "session/drive_reset";
    uint64_t unit;
    if (!drive_unit(r, M, &unit)) {
        return;
    }
    if (present(r, "held")) {
        refuse(-32602, M, "held is not taken: the device pulses the drive's reset, it cannot hold the line");
        return;
    }
    OpIn in = in_str("slot", DRIVE_SLOT);
    OpResult res;
    if (op_call("drive.reset", &in, 1, &res) != OPE_OK) {
        op_refused("drive.reset", &res);
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "device", unit);
    where_end(w);
}

// session/reset: "soft" machine.warm_reset (the reset line: RAM and media stay), "cold" (the default, as the daemon) machine.cold_reset, the op the
// base's machine:reboot names. The keys and joystick lines this connection holds are let go here once input is built (P7).
extern "C" void devrpc_reset(const devrpc_req_t *r)
{
    static const char *const M = "session/reset";
    char mode[8];
    int n = str_param(r, "mode", mode, sizeof(mode));
    bool soft = n > 0 && !strcmp(mode, "soft");
    if (present(r, "mode") && !soft && (n <= 0 || strcmp(mode, "cold"))) {
        refuse(-32602, M, "mode must be \"soft\" or \"cold\" (none: cold)");
        return;
    }
    const char *op = soft ? "machine.warm_reset" : "machine.cold_reset";
    OpResult res;
    if (op_call(op, 0, 0, &res) != OPE_OK) {
        op_refused(op, &res);
        return;
    }
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "mode", soft ? "soft" : "cold");
    where_end(w, true);
}

// session/power: "off" is answered first; devrpc_poll calls machine.power_off POWER_OFF_MS later, so the answer is on its way before the board and its
// network go. The board cannot switch itself on.
extern "C" void devrpc_power(const devrpc_req_t *r)
{
    static const char *const M = "session/power";
    char op[8];
    int n = str_param(r, "op", op, sizeof(op));
    if (n > 0 && !strcmp(op, "on")) {
        refuse(RPC_REFUSED, M, "the board cannot switch itself on");
        return;
    }
    if (n <= 0 || strcmp(op, "off")) {
        refuse(-32602, M, "op must be \"off\" (\"on\": the board cannot switch itself on)");
        return;
    }
    s_power_off_at = g_mon_api->sys->ms() | 1;
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "op", "off");
    jw_kbool(w, "powered", 0);
    where_end(w, true);
}

// Each pass of the monitor's poll (monitor.cc mon_serve): a power off that session/power answered, once POWER_OFF_MS have passed; its outcome logged.
extern "C" void devrpc_poll(void)
{
    if (!s_power_off_at || g_mon_api->sys->ms() - s_power_off_at < POWER_OFF_MS) {
        return;
    }
    s_power_off_at = 0;
    OpResult res;
    int rc = op_call("machine.power_off", 0, 0, &res);
    char t[OP_MSG_MAX + 64];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_put(&b, rc == OPE_OK ? "session/power off: " : "session/power off refused: ");
    sb_put(&b, res.msg[0] ? res.msg : "machine.power_off gave no message");
    monlib_log(sb_str(&b));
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
