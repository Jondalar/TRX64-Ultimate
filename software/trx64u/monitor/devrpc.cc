// The device's own methods of the TRX64 runtime contract (devrpc.h; docs/specs/U46-c64re-native-rpc.md D10): they read and drive the board through the
// base's tables (g_mon_api) and call the registry's operations by name; the device registers no operation of its own. Built so far: ping's "device"
// and "limits" (U46 P2), stream/start and stream/stop (P3), upload/begin, upload/chunk, upload/end and upload/abort (P4), media/mount, media/unmount,
// runtime/run_prg and session/load_prg (P5), session/drive_status, session/drive_power, session/drive_reset, session/reset and session/power (P6),
// session/type, session/key_down, session/key_up, session/release_keys, session/joystick_set and session/joystick_clear (P7, through SvcIo's members of
// base 4.4); U52 (docs/specs/U52-like-the-emulator.md): binary frames, uploads in RAM, the saved games, session/cart_status, the streams to the caller.
#include "libapi.h"
#include "monlib.h"
#include "devrpc.h"
#include "monsrv.h"
#include "devboard.h"
#include "../ring/ringmachine.h"         // g_cart_changes, g_disk_changes
#include "corever.h"                     // TRX64U_CORE_VERSION: the .cor's version, which pack_cor.sh writes into build/app/ (its --version)
#include "../ring/trx_sha256.h"          // the ring library's SHA-256 (C linkage; linked once into the app, app/toml_b.toml)
#include <string.h>

extern "C" {
#include "../trxmon/rpc.h"
#include "../trxmon/mach.h"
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
    uint32_t t0, ms_write, ms_hash;       // U52 D8: when it began, the time in the file system and in the hash
    uint32_t ram;                         // its store is the RAM volume
};
static_assert(sizeof(Upload) == 248 + sizeof(SvcFile *), "the open upload's size changed: app/toml_b.toml's heap_peak of the monitor follows it");
Upload *s_up;                             // the one open upload, null: none
// The open download, from api->mem between download/begin and its end: the file, its number, its size at the begin, the bytes answered and their hash
struct Download {
    SvcFile *f;
    uint32_t n, sent;
    uint64_t size;
    TrxSha256 sha;
    char path[PATH_CAP];
    char copy[PATH_CAP];                  // U52 D2: the copy of a mounted medium that is sent, removed at the end; "" for the file itself
    bool frames;                          // U52 D3: devrpc_poll sends it
    uint8_t frame[8 + DEVRPC_DOWN_FRAME];
};
Download *s_down;                         // the one open download, null: none
uint32_t s_downloads;                     // the highest "d<n>" given since the start
// U52 D3: an upload that a frame ended: upload/end of it answers the reason
struct { uint32_t n; char why[80]; } s_failed;
// U52 D4: the last ended upload and its hash, so media/mount does not read the file for it; used once
struct { char path[PATH_CAP], hex[65]; } s_known;
uint32_t s_moved_at;                      // when a transfer last moved bytes (devrpc_poll's "call again at once")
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
bool upload_folder(char *out, bool ram)
{
    if (ram) {
        const char *f = devboard_ram_folder();
        strcpy(out, f ? f : "");
        return f != 0;
    }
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

// A medium holds the file: the cartridge slot (plat_media role 0) or drive A (1)
bool held_file(const char *path)
{
    char held[PATH_CAP];
    for (int r = 0; r < 2; r++) {
        if (plat_media(r, held, PATH_CAP) > 0 && same_path(path, held)) {
            return true;
        }
    }
    return false;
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
    if (remove && upload_folder(folder, s_up->ram) && join(path, folder, s_up->name)) {
        fs->remove(path);
    }
    g_mon_api->mem->free(s_up);
    s_up = 0;
}

void download_drop(void)
{
    if (s_down) {
        g_mon_api->fs->close(s_down->f);
        if (s_down->copy[0]) {
            g_mon_api->fs->remove(s_down->copy);
        }
        g_mon_api->mem->free(s_down);
        s_down = 0;
    }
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
// media/mount hashes the file and media_copy copies it in pieces of these sizes from api->mem, freed before they return; the larger one is in the
// monitor's heap_peak (app/toml_b.toml), as is the open download.
#define HASH_PIECE 4096u
#define COPY_PIECE 16384u
static_assert(sizeof(Download) <= 8900 && HASH_PIECE <= COPY_PIECE, "app/toml_b.toml's heap_peak of the monitor follows these");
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

// ---- what the C64 wrote to its media (U52 D2, D5) ----------------------------------------------------------------------------------------------
// Role 0 the cartridge, 1 the disk of drive A, as plat_media's. id: another number after every mount, 0 without a medium; rev: 0 at the mount, higher
// after every write. The cartridge's writes are the gateware's counter. The disk's: the drive library writes a track to the file by itself; seen as its
// "something to write" going away, and once a second as the file's time. That time has steps of 2 s, so a change of it counts a second time once they
// have passed: a write in the same step after the look is not missed.
struct Medium {
    uint32_t id, changes, rev;
    char path[PATH_CAP];
};
Medium s_med[2];
uint16_t s_cart_writes;                   // the gateware's counter at the last look
uint32_t s_cart_write_at;                 // when it moved (session/cart_status: activity "write"), 0: not since the mount
bool s_disk_pending;
uint32_t s_disk_time, s_disk_again, s_look_at;
#define DISK_TIME_STEP_MS 2500u

uint32_t now_ms() { return g_mon_api->sys->ms(); }

uint32_t next_mount_id()
{
    static uint32_t last;
    if (!last) {
        last = devboard_clock();          // so an id of before a restart does not come again
    }
    return ++last ? last : ++last;
}

void media_look(bool all)
{
    uint32_t now = now_ms();
    bool second = all || now - s_look_at >= 1000;
    if (second) {
        s_look_at = now;
    }
    for (int i = 0; i < 2; i++) {
        Medium &m = s_med[i];
        uint32_t changes = i ? g_disk_changes : g_cart_changes;
        if (!second && changes == m.changes) {
            continue;
        }
        char path[PATH_CAP];
        if (plat_media(i, path, sizeof(path)) <= 0) {
            path[0] = 0;
        }
        if (changes == m.changes && !strcmp(path, m.path)) {
            continue;
        }
        m.changes = changes;
        strcpy(m.path, path);
        m.id = path[0] || (!i && devboard_cart_crt() >= 0) ? next_mount_id() : 0;
        m.rev = 0;
        if (i) {
            s_disk_pending = false;
            s_disk_again = 0;
            s_disk_time = path[0] ? devboard_file_time(path) : 0;
        } else {
            s_cart_writes = devboard_cart_writes();
            s_cart_write_at = 0;
        }
    }
    uint16_t w = s_med[0].id ? devboard_cart_writes() : s_cart_writes;
    if (w != s_cart_writes) {
        s_med[0].rev += (uint16_t)(w - s_cart_writes);
        s_cart_writes = w;
        s_cart_write_at = now | 1;
    }
    Medium &d = s_med[1];
    if (!d.id) {
        return;
    }
    bool p = devboard_disk_pending();
    d.rev += s_disk_pending && !p;
    s_disk_pending = p;
    if (second) {
        uint32_t t = devboard_file_time(d.path);
        if (t && t != s_disk_time) {
            s_disk_time = t;
            s_disk_again = now | 1;
            d.rev++;
        } else if (s_disk_again && now - s_disk_again >= DISK_TIME_STEP_MS) {
            s_disk_again = 0;
            d.rev++;
        }
    }
}

bool make_folder(const char *folder)
{
    const SvcFs *fs = g_mon_api->fs;
    uint64_t size = 0;
    bool dir = false;
    return (fs->stat(folder, &size, &dir) && dir) || (fs->mkdir(folder) && fs->stat(folder, &size, &dir) && dir);
}

// The file's name without the "<n>-" of an upload (a file of a folder named UPLOAD_SUB)
const char *given_name(const char *path)
{
    const char *name = last_part(path);
    int sub = (int)strlen("/" UPLOAD_SUB "/");
    if (name - path >= sub && !strncmp(name - sub, "/" UPLOAD_SUB "/", (size_t)sub) && name_number(name)) {
        name = strchr(name, '-') + 1;
    }
    return name;
}

int file_copy(const char *from, const char *to)
{
    const SvcFs *fs = g_mon_api->fs;
    uint8_t *piece = (uint8_t *)g_mon_api->mem->malloc(COPY_PIECE), none = 0;
    if (!piece) {
        return RPC_NO_MEMORY;
    }
    SvcFile *a = fs->open(from, false), *b = a && fs->save(to, &none, 0) ? fs->open(to, true) : 0;
    uint64_t size = a ? fs->fsize(a) : 0;
    bool ok = a && b;
    for (uint64_t off = 0; ok && off < size; off += COPY_PIECE) {
        uint32_t n = size - off < COPY_PIECE ? (uint32_t)(size - off) : COPY_PIECE;
        ok = fs->read(a, off, piece, n) && fs->write(b, off, piece, n);
    }
    ok = ok && fs->sync(b);
    if (a) {
        fs->close(a);
    }
    if (b) {
        fs->close(b);
    }
    g_mon_api->mem->free(piece);
    return ok ? 0 : RPC_REFUSED;
}

// The medium's content as it is now into a new file, its path in out (PATH_CAP) and the revision it has in *rev: in the RAM volume when it has room,
// else in the core's folder on the medium. The cartridge from its memory: when its counter moved meanwhile it is written again, at most four times. The
// disk from its file once the drive's changes are in it (the drive's service stands still: this runs under the core lock). 0, or -32013 / -32014 sent for `m`.
bool s_copy_on_medium;                    // a copy lies there: the next upload/begin cleans that folder too
int media_copy(const char *m, int role, char *out, uint32_t *rev)
{
    const SvcFs *fs = g_mon_api->fs;
    char folder[PATH_CAP], name[64], why[OP_MSG_MAX];
    uint64_t size = 0;
    bool dir = false;
    fs->stat(s_med[role].path, &size, &dir);
    bool ram = devboard_ram_folder() && devboard_ram_free() >= size + 65536;
    if (!upload_folder(folder, ram) || !make_folder(folder)) {
        refuse(RPC_REFUSED, m, "no folder for the copy of the changed medium");
        return -1;
    }
    do {
        upload_name(++s_uploads, s_med[role].path[0] ? given_name(s_med[role].path) : "cartridge.crt", name);
        if (!join(out, folder, name)) {
            refuse(RPC_REFUSED, m, "the copy's path is too long: ", folder);
            return -1;
        }
    } while (fs->stat(out, &size, &dir));
    s_copy_on_medium = s_copy_on_medium || !ram;
    why[0] = 0;
    int rc = RPC_REFUSED;
    if (role) {
        if (!devboard_disk_flush(why, sizeof(why))) {
            media_look(true);
            *rev = s_med[1].rev;
            rc = file_copy(s_med[1].path, out);
        }
    } else {
        for (int i = 0; i < 4 && rc; i++) {
            media_look(true);
            *rev = s_med[0].rev;
            if (devboard_cart_save(out, why, sizeof(why))) {
                break;
            }
            rc = devboard_cart_writes() == s_cart_writes ? 0 : RPC_REFUSED;
            strcpy(why, "the game is writing");
        }
    }
    if (rc) {
        fs->remove(out);
        refuse(rc, m, "the changed medium could not be copied: ", rc == RPC_NO_MEMORY ? "no memory" : why[0] ? why : "a read or write failed");
    }
    return rc;
}

// "revision" and "mount_id" of a role's medium
void medium_members(jw_t *w, int role)
{
    jw_ku64(w, "revision", s_med[role].rev);
    jw_ku64(w, "mount_id", s_med[role].id);
}

// ---- uploads as binary frames, uploads in RAM (U52 D1, D3) ---------------------------------------------------------------------------------------
// The next bytes of the open upload into its file and its hash; false: the write failed
bool upload_put(const uint8_t *p, uint32_t n)
{
    uint32_t t0 = now_ms();
    if (n && !g_mon_api->fs->write(s_up->f, s_up->received, p, n)) {
        return false;
    }
    uint32_t t1 = now_ms();
    for (uint32_t i = 0; i < n && s_up->received + i < sizeof(s_up->head); i++) {
        s_up->head[s_up->received + i] = p[i];
    }
    trx_sha_add(&s_up->sha, p, n);
    s_up->received += n;
    s_up->ms_write += t1 - t0;
    s_moved_at = now_ms();
    s_up->ms_hash += s_moved_at - t1;
    return true;
}

// The bytes a file takes in the RAM volume with what is made beside it: a cartridge's copy (media_copy) and the .tmp of the base when it saves one, a
// disk's copy
uint32_t ram_need(const char *name, uint32_t size)
{
    static const uint8_t none[16] = { 0 };
    const char *disk = media_ext(none, size);
    return size * (same_path(path_ext(name), "crt") ? 3u : disk || same_path(path_ext(name), "g64") || same_path(path_ext(name), "g71") ? 2u : 1u);
}

// Room in the RAM volume for the upload, the mounted media's copies still to come counted
bool ram_room(const char *name, uint32_t size)
{
    uint64_t need = (uint64_t)ram_need(name, size) + 65536;
    for (int i = 0; i < 2; i++) {
        uint64_t held = 0;
        bool dir = false;
        const char *ram = devboard_ram_folder();
        if (s_med[i].path[0] && !strncmp(s_med[i].path, ram, strlen(ram)) && g_mon_api->fs->stat(s_med[i].path, &held, &dir)) {
            need += held * (i ? 1 : 2);
        }
    }
    return devboard_ram_free() >= need;
}

uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

void note_id(jw_t *w, char kind, uint32_t n)
{
    char id[16];
    sbuf_t b;
    sb_init(&b, id, sizeof(id));
    sb_putc(&b, kind);
    sb_dec(&b, n);
    jw_kstr(w, "id", sb_str(&b));
}

// The open download's next frame
void download_frame()
{
    Download *d = s_down;
    uint64_t left = d->size - d->sent;
    uint32_t n = left < DEVRPC_DOWN_FRAME ? (uint32_t)left : DEVRPC_DOWN_FRAME;
    for (int i = 0; i < 4; i++) {
        d->frame[i] = (uint8_t)(d->n >> (8 * i));
        d->frame[4 + i] = (uint8_t)(d->sent >> (8 * i));
    }
    if (!g_mon_api->fs->read(d->f, d->sent, d->frame + 8, n)) {
        jw_t *w = rpc_note("download/failed");
        note_id(w, 'd', d->n);
        jw_ku64(w, "offset", d->sent);
        jw_kstr(w, "reason", "the read failed");
        rpc_note_end();
        download_drop();
        return;
    }
    trx_sha_add(&d->sha, d->frame + 8, n);
    d->sent += n;
    srv_send_bin(d->frame, (int)(8 + n));
    s_moved_at = now_ms();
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

// ---- input (U46 §3.2) --------------------------------------------------------------------------------------------------------------------------
// The C64's keys and joystick lines through the members of SvcIo that base 4.4 appended (MultiCore T333, api.md 4.15.20-4.15.25): the sources of the
// base's REST machine:input, shared with it. A key matrix m has the layout of SvcIo::keys_read: m[col] bit row, col the line the KERNAL's scan drives
// (CIA 1 port A), row the line it reads (port B). The key ids are the TRX64 daemon's (trx64-core keyboard.rs key_matrix), at col * 8 + row, the index of
// the KERNAL 901227-03's decode tables ($EB81 unshifted, $EBC2 shifted); tests/devrpc checks the matrices, tools/emu_ops.py what the KERNAL types.
const char *const k_key[64] = {
    "DEL", "RETURN", "CRSR_RT", "F7", "F1", "F3", "F5", "CRSR_DN",
    "3", "W", "A", "4", "Z", "S", "E", "L_SHIFT",
    "5", "R", "D", "6", "C", "F", "T", "X",
    "7", "Y", "G", "8", "B", "H", "U", "V",
    "9", "I", "J", "0", "M", "K", "O", "N",
    "+", "P", "L", "-", ".", ":", "@", ",",
    "POUND", "*", ";", "HOME", "R_SHIFT", "=", "UP_ARROW", "/",
    "1", "LARROW", "CTRL", "2", "SPACE", "C_EQ", "Q", "RUN_STOP",
};
#define KEY_RETURN   1
#define KEY_L_SHIFT  15
#define KEY_POUND    48
#define KEY_UP_ARROW 54
#define KEY_LARROW   57
#define KEY_SPACE    60
#define KEY_RESTORE  64                   // not in the matrix: the RESTORE line, a tap only (api.md 4.15.20.4, 4.15.21.2)

#define TYPE_MAX    1024u                 // characters of one session/type (C64RE splits a longer text), and the taps that wait at once
#define TAP_SHIFT   0x40u                 // a tap's key with the left SHIFT (a shifted character of session/type)
#define TAP_RESTORE 0x80u                 // a tap of the RESTORE line (session/key_down "RESTORE")

// The taps that wait for room in the base's queue (127 taps, REST's and the libraries' together; keys_tap answers false when it is full and does not
// wait: api.md 4.15.20.5). session/type and session/key_down "RESTORE" put them here in their order and hand on what the queue takes; devrpc_poll hands
// on the rest as the base's 20 ms timer frees room. 3 bytes each, static (no heap): the key (its index | TAP_SHIFT, or TAP_RESTORE), its hold and gap
// in ticks of the timer.
struct Tap {
    uint8_t key, hold, gap;
};
Tap s_tap[TYPE_MAX];
uint32_t s_tap_at, s_tap_n;               // the next tap to hand on, the taps kept
uint8_t s_held[64];                       // the keys this connection holds down (session/key_down), in the order they went down
uint32_t s_held_n;
bool s_keys_used;                         // a key pressed or a tap queued by this connection since the base last let go of all keys (D9: its end does)
uint8_t s_joy[2];                         // the lines this connection set on ports 1 and 2 (bits 0-4: up, down, left, right, fire)

const SvcIo *io() { return g_mon_api->io; }

// The members there and the sources behind them, else -32013 for `m`: a base before 4.4 has none of the members (SVC_HAS; input_held is the last of
// them), and a host without the sources ignores them, input_held answering false (svc_io.h), so a tap would wait in s_tap for good
bool input_ok(const char *m)
{
    const SvcIo *i = io();
    if (!SVC_HAS(i, input_held) || !SVC_HAS(i, keys_tap) || !SVC_HAS(i, keys_press) || !SVC_HAS(i, keys_release) || !SVC_HAS(i, keys_release_all)
        || !SVC_HAS(i, joy_set) || !SVC_HAS(i, joy_release_all)) {
        refuse(RPC_REFUSED, m, "this base has no key and joystick input (SvcIo::keys_tap and its members, base 4.4)");
        return false;
    }
    if (!i->input_held(0, 0, 0)) {
        refuse(RPC_REFUSED, m, "this host has no key and joystick sources (SvcIo::input_held answers false)");
        return false;
    }
    return true;
}

// The matrix of one key (an index of k_key) into m, the left SHIFT with it for `shift`
void key_matrix(int key, bool shift, uint8_t m[8])
{
    memset(m, 0, 8);
    m[key >> 3] |= (uint8_t)(1u << (key & 7));
    if (shift) {
        m[KEY_L_SHIFT >> 3] |= (uint8_t)(1u << (KEY_L_SHIFT & 7));
    }
}

// The taps that wait go to the base's queue until it is full
void taps_feed()
{
    const SvcIo *i = io();
    while (s_tap_at < s_tap_n && SVC_HAS(i, keys_tap)) {
        const Tap &t = s_tap[s_tap_at];
        uint8_t m[8];
        bool restore = t.key == TAP_RESTORE;
        key_matrix(t.key & 63, (t.key & TAP_SHIFT) != 0, m);
        if (!i->keys_tap(restore ? 0 : m, restore, t.hold, t.gap)) {
            break;
        }
        s_tap_at++;
    }
    if (s_tap_at == s_tap_n) {
        s_tap_at = s_tap_n = 0;
    }
}

// Room for n more taps (the ones handed on are dropped from the front first); false with -32015 for `m` when n and the ones waiting pass TYPE_MAX
bool taps_room(const char *m, uint32_t n)
{
    if (s_tap_at) {
        memmove(s_tap, s_tap + s_tap_at, (s_tap_n - s_tap_at) * sizeof(Tap));
        s_tap_n -= s_tap_at;
        s_tap_at = 0;
    }
    if (s_tap_n + n <= TYPE_MAX) {
        return true;
    }
    char t[24];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_dec(&b, s_tap_n);
    refuse(RPC_NOT_NOW, m, sb_str(&b), " taps of earlier calls wait for room in the base's queue (at most 1,024 wait at once): send it again later");
    return false;
}

void tap_add(uint8_t key, uint8_t hold, uint8_t gap)
{
    s_tap[s_tap_n].key = key;
    s_tap[s_tap_n].hold = hold;
    s_tap[s_tap_n].gap = gap;
    s_tap_n++;
    s_keys_used = true;
}

// Every key and joystick line of this connection let go (a reset, its end): the base lets go of every key, queued tap and RESTORE (keys_release_all)
// when this connection pressed or queued one, and of both ports (joy_release_all) when it holds a line; the taps that wait go too
void input_let_go()
{
    const SvcIo *i = io();
    s_tap_at = s_tap_n = 0;
    s_held_n = 0;
    if (s_keys_used && SVC_HAS(i, keys_release_all)) {
        i->keys_release_all();
    }
    s_keys_used = false;
    if ((s_joy[0] | s_joy[1]) && SVC_HAS(i, joy_release_all)) {
        i->joy_release_all();
    }
    s_joy[0] = s_joy[1] = 0;
}

// The key of a character of session/type: the daemon's lookup_char (keyboard.rs: RETURN for '\n' and '\r', SPACE, a key named by the character or its
// upper case, the shifted characters on their keys with the left SHIFT) and C64RE's rest-map.ts ('^' UP_ARROW, '_' LARROW, '£' POUND). Its index of
// k_key | TAP_SHIFT, -1 for a character no key types.
int char_key(uint32_t c)
{
    static const char shifted[] = "\"()?<>[]!#$%&'", on[] = "289/,.:;134567";
    if (c == '\n' || c == '\r') {
        return KEY_RETURN;
    }
    if (c == ' ') {
        return KEY_SPACE;
    }
    if (c == '^') {
        return KEY_UP_ARROW;
    }
    if (c == '_') {
        return KEY_LARROW;
    }
    if (c == 0xA3) {
        return KEY_POUND;
    }
    if (c <= ' ' || c >= 0x7F) {
        return -1;
    }
    char up = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
    int shift = 0;
    const char *s = strchr(shifted, up);
    if (s) {
        up = on[s - shifted];
        shift = TAP_SHIFT;
    }
    for (int k = 0; k < 64; k++) {
        if (k_key[k][0] == up && !k_key[k][1]) {
            return k | shift;
        }
    }
    return -1;
}

// The next character of a JSON string's text (between its quotes, as the request holds it): its code point, the escapes undone (\uXXXX with a
// surrogate pair as one), UTF-8 decoded (a byte that starts no sequence U+FFFD). *p moves past it.
uint32_t next_char(const char *s, int *p, int end)
{
    int i = *p;
    uint32_t c = (uint8_t)s[i++];
    if (c == '\\' && i < end) {
        char e = s[i++];
        c = e == 'n' ? 10 : e == 'r' ? 13 : e == 't' ? 9 : e == 'b' ? 8 : e == 'f' ? 12 : (uint8_t)e;
        if (e == 'u') {
            c = 0;
            for (int k = 0; k < 4 && i < end; k++) {
                c = c << 4 | (uint32_t)(hexval(s[i]) < 0 ? 0 : hexval(s[i]));
                i++;
            }
            if (c >= 0xD800 && c < 0xDC00 && i + 6 <= end && s[i] == '\\' && s[i + 1] == 'u') {
                uint32_t lo = 0;
                for (int k = 2; k < 6; k++) {
                    lo = lo << 4 | (uint32_t)(hexval(s[i + k]) < 0 ? 0 : hexval(s[i + k]));
                }
                if (lo >= 0xDC00 && lo < 0xE000) {
                    c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                    i += 6;
                }
            }
        }
    } else if (c >= 0x80) {
        int more = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
        c = more < 0 ? 0xFFFD : c & (0x3F >> more);
        for (int k = 0; k < more; k++) {
            if (i >= end || ((uint8_t)s[i] & 0xC0) != 0x80) {
                c = 0xFFFD;
                break;
            }
            c = c << 6 | ((uint8_t)s[i++] & 0x3F);
        }
    }
    *p = i;
    return c;
}

// hold_cycles or gap_cycles of session/type (default 80,000, as the daemon) as ticks of the base's 20 ms REST timer, rounded up, from the machine's
// cpu_hz (monlib.h); at least 1 (0 is the base's own default). False with -32602 for `m` when it is no number or more than 255 ticks.
bool ticks_param(const devrpc_req_t *r, const char *m, const char *k, uint64_t hz, uint8_t *ticks)
{
    uint64_t c = 80000, max = 255 * hz / 50;
    int i = param(r, k);
    char t[96];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_put(&b, k);
    if (i >= 0 && !json_is(r->t, i, JT_NULL) && !json_u64(r->q, r->t, i, &c)) {
        refuse(-32602, m, sb_str(&b), " must be a number of the machine's cycles");
        return false;
    }
    if (c > max) {
        sb_put(&b, ": at most ");
        sb_dec(&b, max);
        refuse(-32602, m, sb_str(&b), " cycles (255 ticks of the base's 20 ms timer)");
        return false;
    }
    uint64_t n = (c * 50 + hz - 1) / hz;
    *ticks = (uint8_t)(n ? n : 1);
    return true;
}

// The key id of session/key_down and session/key_up: its index of k_key, KEY_RESTORE; -1 with -32602 sent for `m`. at_cycle is refused first.
int key_param(const devrpc_req_t *r, const char *m)
{
    char k[16];
    if (present(r, "at_cycle")) {
        refuse(-32602, m, "at_cycle is not taken: the device has no cycle-timed input (the key goes when the call comes)");
        return -1;
    }
    int n = str_param(r, "key", k, sizeof(k));
    for (int i = 0; n > 0 && i < 64; i++) {
        if (!strcmp(k, k_key[i])) {
            return i;
        }
    }
    if (n > 0 && !strcmp(k, "RESTORE")) {
        return KEY_RESTORE;
    }
    if (n == 0 || !json_is(r->t, param(r, "key"), JT_STR)) {
        refuse(-32602, m, "key is needed: a key id of the TRX64 daemon (A, RETURN, L_SHIFT, RESTORE, ...)");
        return -1;
    }
    char t[64];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_put(&b, "no key \"");
    sb_put(&b, n > 0 ? k : "(longer than any id)");
    sb_putc(&b, '"');
    refuse(-32602, m, sb_str(&b), ": the ids are the TRX64 daemon's (A-Z, 0-9, RETURN, SPACE, L_SHIFT, RUN_STOP, CRSR_DN, RESTORE, ...)");
    return -1;
}

// {ok: true, pressed: [the keys this connection holds, in their order]}
void pressed_answer()
{
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kbool(w, "ok", 1);
    jw_key(w, "pressed");
    jw_arr(w);
    for (uint32_t i = 0; i < s_held_n; i++) {
        jw_str(w, k_key[s_held[i]]);
    }
    jw_end_arr(w);
    jw_end_obj(w);
    rpc_result_end();
}

void ok_answer()
{
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kbool(w, "ok", 1);
    jw_end_obj(w);
    rpc_result_end();
}

// The joystick port of session/joystick_set and _clear: 1 or 2; 0 for none when `none_ok`; -1 with -32602 sent for `m`. at_cycle is refused first.
int port_param(const devrpc_req_t *r, const char *m, bool none_ok)
{
    uint64_t p = 0;
    if (present(r, "at_cycle")) {
        refuse(-32602, m, "at_cycle is not taken: the device has no cycle-timed input (the lines change when the call comes)");
        return -1;
    }
    if (!present(r, "port") && none_ok) {
        return 0;
    }
    if (!json_u64(r->q, r->t, param(r, "port"), &p) || p < 1 || p > 2) {
        refuse(-32602, m, none_ok ? "port must be 1 or 2 (none: both)" : "port must be 1 or 2");
        return -1;
    }
    return (int)p;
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
    jw_ku64(w, "max_frame", DEVRPC_MAX_FRAME);
    jw_key(w, "stores");
    jw_arr(w);
    if (devboard_ram_folder()) {
        jw_str(w, "ram");
    }
    jw_str(w, "medium");
    jw_end_arr(w);
    jw_kbool(w, "stream_to_caller", 1);
    jw_end_obj(w);
}

// stream/start: to the computer at the other end of this connection, whatever `ip` says (an older client sends its own). devboard_stream writes the
// packets' header and switches the stream on; it sends nothing itself and does not wait.
extern "C" void devrpc_stream_start(const devrpc_req_t *r)
{
    int id = stream_id(r);
    if (id < 0) {
        rpc_error(-32602, "stream/start: kind must be \"video\" or \"audio\"");
        return;
    }
    uint64_t port = 11000u + (unsigned)id;
    int pi = param(r, "port");
    if (pi >= 0 && (!json_u64(r->q, r->t, pi, &port) || port < 1 || port > 65535)) {
        rpc_error(-32602, "stream/start: port must be a number 1-65535");
        return;
    }
    const char *ip = monsrv_peer_ip(), *why = devboard_stream(id, ip, (uint16_t)port);
    if (why) {
        refuse(RPC_REFUSED, "stream/start", why);
        return;
    }
    s_streams |= 1u << id;
    char text[64];
    sbuf_t b;
    sb_init(&b, text, sizeof(text));
    sb_put(&b, "Streaming to ");
    sb_put(&b, ip);
    sb_putc(&b, ':');
    sb_dec(&b, port);
    sb_str(&b);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "kind", k_stream_kind[id]);
    jw_kstr(w, "dest", text + strlen("Streaming to "));
    jw_kstr(w, "message", text);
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
    char folder[PATH_CAP], path[PATH_CAP], store[8];
    int sl = str_param(r, "store", store, sizeof(store));
    bool ram = sl > 0 && !strcmp(store, "ram");
    if (sl < 0 || (sl > 0 && !ram && strcmp(store, "medium"))) {
        refuse(-32602, M, "store must be \"ram\" or \"medium\"");
        return;
    }
    if (ram && !devboard_ram_folder()) {
        refuse(RPC_REFUSED, M, "this device has no store \"ram\" (ping's limits.stores)");
        return;
    }
    if (!fs || !upload_folder(folder, ram)) {
        refuse(RPC_REFUSED, M, "no core folder: the core was not started from a .cor, so it has no folder on a medium");
        return;
    }
    if (!make_folder(folder)) {
        refuse(RPC_REFUSED, M, "the folder cannot be made: ", folder);
        return;
    }
    uint32_t top = 0;
    int rc = clean_folder(folder, &top);
    if (rc) {
        refuse(rc, M, rc == RPC_NO_MEMORY ? "no memory to list the folder " : "the folder cannot be listed: ", folder);
        return;
    }
    char other[PATH_CAP];
    uint32_t left = 0;
    if ((ram ? s_copy_on_medium : devboard_ram_folder() != 0) && upload_folder(other, !ram) && !clean_folder(other, &left) && ram) {
        s_copy_on_medium = false;
    }
    media_look(true);
    if (ram && !ram_room(given, (uint32_t)size)) {
        refuse(RPC_REFUSED, M, "no room in the store \"ram\" (a cartridge counts three times, a disk twice, the mounted ones too): use store \"medium\"");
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
    u->ram = ram;
    u->t0 = s_moved_at = now_ms();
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
    jw_ku64(w, "frame_id", n);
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
    if (!upload_put(p, (uint32_t)n)) {
        char t[16];
        sbuf_t b;
        sb_init(&b, t, sizeof(t));
        sb_dec(&b, s_up->received);
        upload_drop(true);
        refuse(RPC_REFUSED, M, "the write failed (the medium may be full): the file is removed and the upload ended, at byte ", sb_str(&b));
        return;
    }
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
    char id[16];
    if (!s_up && s_failed.n && json_str(r->q, r->t, param(r, "id"), id, sizeof(id)) > 1 && id[0] == 'u') {
        char want[16];
        sbuf_t b;
        sb_init(&b, want, sizeof(want));
        sb_dec(&b, s_failed.n);
        if (!strcmp(id + 1, sb_str(&b))) {
            refuse(RPC_REFUSED, M, s_failed.why);
            return;
        }
    }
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
    if (!upload_folder(folder, s_up->ram) || !join(path, folder, s_up->name)) {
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
    uint32_t size = s_up->size, write = s_up->ms_write, hash = s_up->ms_hash, whole = now_ms() - s_up->t0;
    strcpy(s_known.path, path);
    strcpy(s_known.hex, hex);
    upload_drop(false);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "path", path);
    jw_ku64(w, "size", size);
    jw_kstr(w, "sha256", hex);
    jw_key(w, "ms");
    jw_obj(w);
    jw_ku64(w, "receive", whole > write + hash ? whole - write - hash : 0);
    jw_ku64(w, "write", write);
    jw_ku64(w, "hash", hash);
    jw_end_obj(w);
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

// A binary frame (U52 D3): the open upload's next bytes. One that does not fit ends the upload; a frame of no open upload is dropped.
extern "C" void devrpc_frame(const uint8_t *p, int len)
{
    if (len < 8 || !s_up || le32(p) != s_up->n) {
        return;
    }
    uint32_t n = (uint32_t)len - 8, was = s_up->received, id = s_up->n;
    const char *why = n > DEVRPC_MAX_FRAME ? "a frame has at most 16384 bytes of the file (ping's limits.max_frame)"
                      : le32(p + 4) != was ? "a frame's offset is not the next byte"
                      : was + (uint64_t)n > s_up->size ? "a frame goes past the size upload/begin gave"
                      : !upload_put(p + 8, n) ? "the write failed (the store may be full)" : 0;
    if (why) {
        s_failed.n = id;
        strcpy(s_failed.why, why);
        upload_drop(true);
    } else if (was / 32768 == s_up->received / 32768 && s_up->received < s_up->size) {
        return;
    }
    jw_t *w = rpc_note(why ? "upload/failed" : "upload/progress");
    note_id(w, 'u', id);
    jw_ku64(w, why ? "offset" : "received", why ? was : s_up->received);
    if (why) {
        jw_kstr(w, "reason", why);
    }
    rpc_note_end();
}

// The id of a download/chunk or end: true when it is the open download's "d<n>"; else -32602 for `m` and false
static bool download_is(const devrpc_req_t *r, const char *m)
{
    char id[16], want[16];
    sbuf_t b;
    sb_init(&b, want, sizeof(want));
    if (!s_down) {
        refuse(-32602, m, "no download is open");
        return false;
    }
    sb_putc(&b, 'd');
    sb_dec(&b, s_down->n);
    if (json_str(r->q, r->t, param(r, "id"), id, sizeof(id)) > 0 && !strcmp(id, sb_str(&b))) {
        return true;
    }
    refuse(-32602, m, "id must be the open download's, ", sb_str(&b));
    return false;
}

// download/begin (U51): a file of the device to the client, by its path; one at a time. The file is only read.
extern "C" void devrpc_download_begin(const devrpc_req_t *r)
{
    static const char *const M = "download/begin";
    char t[16];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_putc(&b, 'd');
    if (s_down) {
        sb_dec(&b, s_down->n);
        refuse(RPC_REFUSED, M, "a download is open: end it first, ", sb_str(&b));
        return;
    }
    char path[PATH_CAP];
    if (str_param(r, "path", path, sizeof(path)) <= 0) {
        refuse(-32602, M, "path is needed (a file on the device, at most 255 characters)");
        return;
    }
    const SvcFs *fs = g_mon_api->fs;
    uint64_t size = 0;
    bool dir = false;
    if (!fs || !fs->stat(path, &size, &dir) || dir) {
        refuse(RPC_REFUSED, M, dir ? "that is a folder: " : "no such file: ", path);
        return;
    }
    if (size > 0xFFFFFFFFu) {
        refuse(RPC_REFUSED, M, "the file is larger than 4 GB: ", path);
        return;
    }
    Download *d = (Download *)g_mon_api->mem->malloc(sizeof(Download));
    if (!d) {
        refuse(RPC_NO_MEMORY, M, "no memory for the download");
        return;
    }
    memset(d, 0, sizeof(*d));
    int role = -1;
    media_look(true);
    for (int i = 0; i < 2; i++) {
        role = s_med[i].id && same_path(path, s_med[i].path) ? i : role;
    }
    uint32_t rev = 0;
    if (role >= 0 && media_copy(M, role, d->copy, &rev)) {
        g_mon_api->mem->free(d);
        return;
    }
    if (!(d->f = fs->open(d->copy[0] ? d->copy : path, false))) {
        if (d->copy[0]) {
            fs->remove(d->copy);
        }
        g_mon_api->mem->free(d);
        refuse(RPC_REFUSED, M, "the file cannot be opened: ", path);
        return;
    }
    d->size = fs->fsize(d->f);
    d->n = ++s_downloads;
    strcpy(d->path, path);
    trx_sha_init(&d->sha);
    d->frames = json_is(r->t, param(r, "frames"), JT_TRUE);
    s_moved_at = now_ms();
    s_down = d;
    sb_dec(&b, d->n);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "id", sb_str(&b));
    jw_ku64(w, "frame_id", d->n);
    jw_ku64(w, "size", d->size);
    jw_ku64(w, "max_chunk", DEVRPC_MAX_CHUNK);
    if (role >= 0) {
        jw_ku64(w, "revision", rev);
        jw_ku64(w, "mount_id", s_med[role].id);
    } else {
        jw_knull(w, "revision");
        jw_knull(w, "mount_id");
    }
    jw_end_obj(w);
    rpc_result_end();
}

// download/chunk: the next bytes, at most DEVRPC_MAX_CHUNK, from `offset`, which is what was answered so far (the hash runs over them as they go). The
// bytes are read to the end of one block and encoded from its start, so the block of the base64 is enough. A failed read ends the download.
extern "C" void devrpc_download_chunk(const devrpc_req_t *r)
{
    static const char *const M = "download/chunk";
    if (!download_is(r, M)) {
        return;
    }
    uint64_t off = 0;
    char t[16];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_dec(&b, s_down->sent);
    if (!json_u64(r->q, r->t, param(r, "offset"), &off) || off != s_down->sent) {
        refuse(-32602, M, "offset must be the bytes answered so far (chunks go in order): ", sb_str(&b));
        return;
    }
    uint64_t left = s_down->size - s_down->sent;
    uint32_t n = left < DEVRPC_MAX_CHUNK ? (uint32_t)left : DEVRPC_MAX_CHUNK;
    uint32_t cap = (n + 2) / 3 * 4;
    char *text = (char *)g_mon_api->mem->malloc(cap + 1);
    if (!text) {
        refuse(RPC_NO_MEMORY, M, "no memory for the chunk");
        return;
    }
    uint8_t *p = (uint8_t *)text + cap - n;
    if (n && !g_mon_api->fs->read(s_down->f, s_down->sent, p, n)) {
        g_mon_api->mem->free(text);
        download_drop();
        refuse(RPC_REFUSED, M, "the read failed and the download ended, at byte ", sb_str(&b));
        return;
    }
    trx_sha_add(&s_down->sha, p, n);
    static const char k64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; i += 3) {
        uint32_t have = n - i < 3 ? n - i : 3;
        uint32_t v = (uint32_t)p[i] << 16 | (have > 1 ? (uint32_t)p[i + 1] << 8 : 0) | (have > 2 ? p[i + 2] : 0);
        text[o++] = k64[v >> 18];
        text[o++] = k64[v >> 12 & 63];
        text[o++] = have > 1 ? k64[v >> 6 & 63] : '=';
        text[o++] = have > 2 ? k64[v & 63] : '=';
    }
    s_down->sent += n;
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "offset", off);
    jw_ku64(w, "bytes", n);
    jw_key(w, "data_b64");
    jw_strn(w, text, (int)o);
    jw_kbool(w, "last", s_down->sent == s_down->size);
    jw_end_obj(w);
    rpc_result_end();
    g_mon_api->mem->free(text);
}

// download/end: the hash of the bytes answered, and with `remove` the file goes (a dump the client asked for and has now). It may come before the last
// chunk: the client gave up, and then nothing is removed. A file a medium holds is not removed.
extern "C" void devrpc_download_end(const devrpc_req_t *r)
{
    static const char *const M = "download/end";
    if (!download_is(r, M)) {
        return;
    }
    bool remove = json_is(r->t, param(r, "remove"), JT_TRUE);
    bool whole = s_down->sent == s_down->size;
    uint32_t sent = s_down->sent;
    uint8_t h[32];
    char hex[65], path[PATH_CAP];
    trx_sha_final(&s_down->sha, h);
    hex32(h, hex);
    strcpy(path, s_down->path);
    download_drop();
    bool removed = remove && whole && !held_file(path) && g_mon_api->fs->remove(path);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kstr(w, "path", path);
    jw_ku64(w, "bytes", sent);
    jw_kbool(w, "complete", whole);
    jw_kstr(w, "sha256", hex);
    jw_kbool(w, "removed", removed);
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
    uint32_t t0 = now_ms();
    int rc = 0;
    if (s_known.path[0] && !strcmp(path, s_known.path)) {
        strcpy(sha, s_known.hex);                                  // U52 D4: upload/end hashed it, and nothing has had it since
    } else {
        rc = file_sha(path, sha);
    }
    s_known.path[0] = 0;
    uint32_t t1 = now_ms();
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
    g_disk_changes += !cart;                                       // the base's own drive.mount does not count (ringmachine.h); crt.run does
    uint32_t t2 = now_ms();
    media_look(true);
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
    medium_members(w, !cart);
    jw_key(w, "ms");
    jw_obj(w);
    jw_ku64(w, "hash", t1 - t0);
    jw_ku64(w, "start", t2 - t1);
    jw_end_obj(w);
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
    bool autor = !strcmp(role, "auto");
    bool cart = !strcmp(role, "cartridge") || slot == 0 || (autor && plat_media(0, held, sizeof(held)) > 0);
    if (!cart && !autor && !drive_unit(r, M, &unit)) {                  // "auto" without a cartridge: drive A, whatever bus ID it answers to
        return;
    }
    OpResult res;
    OpIn in = in_str("slot", DRIVE_SLOT);
    const char *op = cart ? "c64.remove_cart" : "drive.eject";
    media_look(true);
    Medium was = s_med[!cart];
    char copy[PATH_CAP];
    copy[0] = 0;
    // U52 D2: what the C64 wrote is copied before the medium goes
    bool changed = was.id && (was.rev || (!cart && devboard_disk_pending()));
    if (changed && !json_is(r->t, param(r, "discard"), JT_TRUE) && media_copy(M, !cart, copy, &was.rev)) {
        return;
    }
    if (op_call(op, &in, cart ? 0 : 1, &res) != OPE_OK) {
        if (copy[0]) {
            g_mon_api->fs->remove(copy);
        }
        op_refused(op, &res);
        return;
    }
    media_look(true);
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_kbool(w, "ok", 1);
    kstr_or_null(w, "path", copy[0] ? copy : 0);
    jw_ku64(w, "revision", was.rev);
    jw_ku64(w, "mount_id", was.id);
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

// session/cart_status (U52 D5): the members of the TRX64 daemon's (main.rs cart_status_json; the types verbs.rs mapper_type_str), without the ones the
// device has no function for (buttons, freezer, ef3Mode). null without a cartridge of the core.
extern "C" void devrpc_cart_status(const devrpc_req_t *)
{
    // the CRT type, its name, the bank's bits in the cartridge's first register
    static const struct { uint8_t crt, bank; const char *name; } k_type[] = {
        { 1, 0x18, "action-replay" }, { 5, 0x3F, "ocean" },        { 19, 0x7F, "magicdesk" },   { 32, 0x3F, "easyflash" },
        { 60, 0x3F, "gmod2" },        { 85, 0x7F, "magicdesk16" }, { 86, 0x7F, "megabyter" },   { 88, 0x7F, "c64megacart" },
        { 89, 0x7F, "twomegabyter" }, { 90, 0x3F, "easyflash3" },  { 232, 0x7F, "easyflash_xl" },
    };
    media_look(true);
    jw_t *w = rpc_result();
    int crt = devboard_cart_crt();
    if (crt < 0) {
        jw_null(w);
        rpc_result_end();
        return;
    }
    const char *type = 0;
    int bank = 0;
    char other[16];
    for (const auto &k : k_type) {
        if (k.crt == crt) {
            type = k.name;
            bank = mach_cart_bank() & k.bank;
            bank = crt == 1 ? bank >> 3 : bank;                   // Action Replay: bits 3 and 4 of $DE00
        }
    }
    if (crt == 0) {
        uint8_t hw = devboard_cart_hw();
        type = hw == 0x41 ? "normal_8k" : hw == 0xA1 ? "ultimax" : "normal_16k";
    } else if (!type) {
        sbuf_t b;
        sb_init(&b, other, sizeof(other));
        sb_put(&b, "crt_");
        sb_dec(&b, (uint64_t)crt);
        type = sb_str(&b);
    }
    bool wrote = s_cart_write_at && now_ms() - s_cart_write_at < 1200;
    jw_obj(w);
    jw_kstr(w, "type", type);
    jw_ku64(w, "bank", (uint64_t)bank);
    jw_kstr(w, "activity", wrote ? "write" : !mach_exrom() || !mach_game() ? "read" : "idle");
    jw_kbool(w, "booted", 0);
    kstr_or_null(w, "sourceName", s_med[0].path[0] ? given_name(s_med[0].path) : 0);
    medium_members(w, 0);
    kstr_or_null(w, "path", s_med[0].path[0] ? s_med[0].path : 0);
    jw_end_obj(w);
    rpc_result_end();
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
    media_look(true);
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
        medium_members(w, 1);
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

// session/reset: "soft" machine.warm_reset (the reset line: RAM and media stay), "cold" (the default, as the daemon) machine.cold_reset, the
// menu's Reset. Then the keys and joystick lines this connection holds are let go, and its taps that wait (§3.5).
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
    input_let_go();                         // this connection's own list of what it holds and its taps that wait; the base's sources the reset let go of (api.md 4.15.20.1)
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

// session/type: the whole text is checked first (a character without a key, or more than TYPE_MAX characters, types nothing), then each character
// becomes a tap of its key (with the left SHIFT for a shifted one) of hold_cycles down and gap_cycles up, in ticks of the base's timer. The answer comes
// when the taps are kept: the base's queue takes what it has room for, devrpc_poll the rest. A tap runs on the base's 20 ms timer, not on the CPU's
// cycles: one whose ticks run out while the machine stands is not seen by it (api.md 4.15.20.3).
extern "C" void devrpc_type(const devrpc_req_t *r)
{
    static const char *const M = "session/type";
    if (!input_ok(M)) {
        return;
    }
    int ti = param(r, "text");
    if (!json_is(r->t, ti, JT_STR)) {
        refuse(-32602, M, "text is needed: the characters to type");
        return;
    }
    MonVideo v;
    uint64_t hz = monlib_trx_video(&v) == 0 && v.cpu_hz ? v.cpu_hz : 985248;      // a core not handed over yet: PAL's
    uint8_t hold, gap;
    if (!ticks_param(r, M, "hold_cycles", hz, &hold) || !ticks_param(r, M, "gap_cycles", hz, &gap)) {
        return;
    }
    uint32_t n = 0, bad = 0, bad_at = 0;                  // the characters; the first without a key (+ 1: 0 is none) and its place
    for (int p = r->t[ti].start; p < r->t[ti].end;) {
        uint32_t c = next_char(r->q, &p, r->t[ti].end);
        n++;
        if (!bad && char_key(c) < 0) {
            bad = c + 1;
            bad_at = n;
        }
    }
    char t[96];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    if (n > TYPE_MAX) {
        sb_dec(&b, n);
        refuse(-32602, M, sb_str(&b), " characters: at most 1,024 (split the text)");
        return;
    }
    if (bad--) {
        sb_put(&b, "character ");
        sb_dec(&b, bad_at);
        sb_put(&b, " (U+");
        sb_HEX(&b, bad, bad > 0xFFFF ? 6 : 4);
        if (bad > ' ' && bad < 0x7F) {
            sb_put(&b, " '");
            sb_putc(&b, (char)bad);
            sb_putc(&b, '\'');
        }
        refuse(-32602, M, sb_str(&b), ") has no key of the C64; nothing was typed");
        return;
    }
    if (!taps_room(M, n)) {
        return;
    }
    for (int p = r->t[ti].start; p < r->t[ti].end;) {
        int k = char_key(next_char(r->q, &p, r->t[ti].end));
        tap_add((uint8_t)k, hold, gap);
    }
    taps_feed();
    jw_t *w = rpc_result();
    jw_obj(w);
    jw_ku64(w, "c64Cycles", rpc_cycles());
    jw_ku64(w, "queued", n);
    jw_end_obj(w);
    rpc_result_end();
}

// session/key_down: the key held down (keys_press) until session/key_up or session/release_keys lets go; "RESTORE" is a tap of the RESTORE line (as the
// daemon's single press on the NMI line), kept in order with the taps of session/type
extern "C" void devrpc_key_down(const devrpc_req_t *r)
{
    static const char *const M = "session/key_down";
    int k = input_ok(M) ? key_param(r, M) : -1;
    if (k < 0) {
        return;
    }
    if (k == KEY_RESTORE) {
        if (!taps_room(M, 1)) {
            return;
        }
        tap_add(TAP_RESTORE, 0, 0);                     // 0: the base's own hold and gap, REST's 2 and 1 ticks
        taps_feed();
        pressed_answer();
        return;
    }
    uint8_t m[8];
    key_matrix(k, false, m);
    io()->keys_press(m);
    s_keys_used = true;
    bool held = false;
    for (uint32_t i = 0; i < s_held_n; i++) {
        held = held || s_held[i] == k;
    }
    if (!held) {
        s_held[s_held_n++] = (uint8_t)k;
    }
    pressed_answer();
}

// session/key_up: the key let go (keys_release; the base's sources are REST's too, so a press of REST on the same key goes as well); "RESTORE" does
// nothing (a tap)
extern "C" void devrpc_key_up(const devrpc_req_t *r)
{
    static const char *const M = "session/key_up";
    int k = input_ok(M) ? key_param(r, M) : -1;
    if (k < 0) {
        return;
    }
    if (k != KEY_RESTORE) {
        uint8_t m[8];
        key_matrix(k, false, m);
        io()->keys_release(m);
        uint32_t o = 0;
        for (uint32_t i = 0; i < s_held_n; i++) {
            if (s_held[i] != k) {
                s_held[o++] = s_held[i];
            }
        }
        s_held_n = o;
    }
    pressed_answer();
}

// session/release_keys: every key this connection holds let go; the joysticks stay, and so do the taps of session/type (as the daemon's)
extern "C" void devrpc_release_keys(const devrpc_req_t *r)
{
    (void)r;
    if (!input_ok("session/release_keys")) {
        return;
    }
    if (s_held_n) {
        uint8_t m[8] = { 0 };
        for (uint32_t i = 0; i < s_held_n; i++) {
            m[s_held[i] >> 3] |= (uint8_t)(1u << (s_held[i] & 7));
        }
        io()->keys_release(m);
        s_held_n = 0;
    }
    ok_answer();
}

// session/joystick_set: the port's five lines become exactly these (joy_set) and stay until set again or let go
extern "C" void devrpc_joystick_set(const devrpc_req_t *r)
{
    static const char *const M = "session/joystick_set";
    static const char *const line[5] = { "up", "down", "left", "right", "fire" };
    int port = input_ok(M) ? port_param(r, M, false) : -1;
    if (port < 0) {
        return;
    }
    uint8_t bits = 0;
    for (int i = 0; i < 5; i++) {
        int t = param(r, line[i]);
        if (t >= 0 && !json_is(r->t, t, JT_NULL) && !json_is(r->t, t, JT_TRUE) && !json_is(r->t, t, JT_FALSE)) {
            refuse(-32602, M, line[i], " must be true or false");
            return;
        }
        bits |= (uint8_t)(json_is(r->t, t, JT_TRUE) ? 1u << i : 0);
    }
    io()->joy_set(port, bits);
    s_joy[port - 1] = bits;
    ok_answer();
}

// session/joystick_clear: the port's lines let go, without a port both
extern "C" void devrpc_joystick_clear(const devrpc_req_t *r)
{
    static const char *const M = "session/joystick_clear";
    int port = input_ok(M) ? port_param(r, M, true) : -1;
    if (port < 0) {
        return;
    }
    for (int p = 1; p <= 2; p++) {
        if (!port || port == p) {
            io()->joy_set(p, 0);
            s_joy[p - 1] = 0;
        }
    }
    ok_answer();
}

// Each pass of the monitor's poll (monitor.cc mon_serve): the taps that wait for room in the base's queue; a power off that session/power answered, once
// POWER_OFF_MS have passed, its outcome logged; the media's write counts and a download's next frame (U52).
extern "C" int devrpc_poll(void)
{
    taps_feed();
    media_look(false);
    if (s_down && s_down->frames && s_down->sent < s_down->size) {
        download_frame();
    }
    // a transfer that moved bytes within the last 20 ms: at once again
    bool more = (s_up || (s_down && s_down->frames && s_down->sent < s_down->size)) && now_ms() - s_moved_at < 20;
    if (!s_power_off_at || g_mon_api->sys->ms() - s_power_off_at < POWER_OFF_MS) {
        return more;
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
    return more;
}

// The holder's end (D9): the keys and joystick lines it pressed are let go (and its taps that wait dropped), the streams it started and did not stop
// are stopped, an upload it did not end is removed, a download it did not end is closed.
extern "C" void devrpc_holder_gone(void)
{
    input_let_go();
    download_drop();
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
