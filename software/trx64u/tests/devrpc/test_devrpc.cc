// U46 P2-P7: devrpc.cc on the host against fake tables of the base (sys, ops with a recording call, fs over a map of files, ctx with core_folder, mem
// that counts what it holds, io with the key and joystick members of base 4.4 recording their calls and a tap queue of a given room), with trxmon's
// mjson.c and mlib.c and the ring library's trx_sha256.c as the app has them, and fakes of what trxmon_rpc.c and lib_monitor.cc give it (rpc_identity,
// rpc_where, rpc_cycles, the answer: rpc_result, rpc_result_end, rpc_error; plat_media, monlib_log, monlib_trx_video; the emulator run checks those).
// run.sh writes the corever.h pack_cor.sh would, with the version TEST_CORE_VERSION.
#include "libapi.h"
#include "../../monitor/monlib.h"
#include "../../monitor/devrpc.h"
#include "../../monitor/devboard.h"
#include "../../monitor/monsrv.h"
#include "../../ring/ringmachine.h"
#include <stdio.h>
#include <string.h>
#include <map>
#include <set>
#include <string>
#include <vector>

extern "C" {
#include "../../ring/trx_sha256.h"
}

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fails++; } } while (0)

// ---- the base's tables -------------------------------------------------------------------------------------------------------------------------
static const char *g_board = "C64 Ultimate";
static const char *f_core_name(void) { return "TRX64U"; }
static const char *f_app_version(void) { return "3.14.1"; }
static const char *f_app_git(void) { return "abc1234"; }
static std::map<std::string, std::string> g_state;                // the other state values the base answers (U46 P5, P6: set.*, hw.drive_a, drive.*)
static const char *f_state(const char *name, uint32_t *)
{
    if (!strcmp(name, "diag.board")) {
        return g_board;
    }
    auto it = g_state.find(name);
    return it == g_state.end() ? 0 : it->second.c_str();
}

// The registry's call: each call recorded as "name(arg=value,...)", answered with g_op_code and g_op_msg
static std::vector<std::string> g_calls;
static int g_op_code;
static const char *g_op_msg = "";
static int f_call(const char *name, const OpIn *in, int nin, OpResult *r)
{
    std::string c = std::string(name) + "(";
    for (int i = 0; i < nin; i++) {
        c += std::string(i ? "," : "") + in[i].name + "=" + (in[i].is_int ? std::to_string(in[i].i) : std::string("\"") + (in[i].s ? in[i].s : "") + "\"");
    }
    g_calls.push_back(c + ")");
    r->code = g_op_code;
    snprintf(r->msg, sizeof(r->msg), "%s", g_op_msg);
    if (g_op_code == OPE_OK && !strcmp(name, "settings.set") && nin == 2) {        // the base keeps the value: its state set.<key> follows
        std::string k = in[0].s;
        for (auto &ch : k) {
            ch = ch == ' ' ? '_' : ch;
        }
        g_state["set." + k] = in[1].s;
    }
    return g_op_code;
}

static uint32_t g_ms = 1000;                                     // the base's milliseconds (sys.ms)
static uint32_t f_ms(void) { return g_ms; }

static SvcSys s_sys;
static SvcOps s_ops;
static LibApi s_api;
const LibApi *g_mon_api = &s_api;

extern "C" void rpc_identity(jw_t *w) { jw_kstr(w, "model", "c64-pal"); }
// where the machine stands (trxmon_rpc.c reads the hardware): fixed numbers here, so an answer shows that and where they were written
extern "C" void rpc_where(jw_t *w, int cycles)
{
    if (cycles) {
        jw_ku64(w, "c64Cycles", 987654);
    }
    jw_kbool(w, "paused", 0);
    jw_ku64(w, "pc", 4660);
}
extern "C" uint64_t rpc_cycles(void) { return 987654; }
// the machine's video timing (lib_monitor.cc reads the core's format register): PAL's, or NTSC's cpu_hz with g_ntsc
static bool g_ntsc;
int monlib_trx_video(MonVideo *v)
{
    memset(v, 0, sizeof(*v));
    v->cpu_hz = g_ntsc ? 1022727 : 985248;
    return 0;
}

// The answer, as trxmon_rpc.c would send it: the result's value, or the error as "error <code> <message>"
static std::string g_answer;
static char s_res[32768];                  // a download chunk is 15,872 characters of base64
static sbuf_t s_rb;
static jw_t s_rw;
extern "C" jw_t *rpc_result(void)
{
    sb_init(&s_rb, s_res, sizeof(s_res));
    jw_init(&s_rw, &s_rb);
    return &s_rw;
}
extern "C" void rpc_result_end(void) { g_answer = std::string(s_rb.p, (size_t)s_rb.len); }
extern "C" void rpc_error(int code, const char *msg) { g_answer = "error " + std::to_string(code) + " " + msg; }

// U52: the notifications and the binary frames the device sent, in their order
static std::vector<std::string> g_notes, g_frames;
static char s_note[1024];
static sbuf_t s_nb;
static jw_t s_nw;
static std::string g_note;
extern "C" jw_t *rpc_note(const char *method)
{
    sb_init(&s_nb, s_note, sizeof(s_note));
    jw_init(&s_nw, &s_nb);
    jw_obj(&s_nw);
    g_note = method;
    return &s_nw;
}
extern "C" void rpc_note_end(void)
{
    jw_end_obj(&s_nw);
    g_notes.push_back(g_note + " " + std::string(s_nb.p, (size_t)s_nb.len));
}
extern "C" void srv_send_bin(const void *p, int len) { g_frames.push_back(std::string((const char *)p, (size_t)len)); }
extern "C" int mach_cart_bank(void) { return 0x45; }
static int g_exrom = 1;
extern "C" int mach_exrom(void) { return g_exrom; }
extern "C" int mach_game(void) { return 1; }

static std::vector<std::string> g_log;
void monlib_log(const char *text) { g_log.push_back(text); }

// One request {"jsonrpc":"2.0","id":1,"method":m,"params":params} to fn: its answer; *calls the registry calls it made
static std::string req(void (*fn)(const devrpc_req_t *), const char *m, const std::string &params, std::vector<std::string> *calls = 0)
{
    static char text[16384];
    static jtok_t tok[512];
    snprintf(text, sizeof(text), "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"%s\",\"params\":%s}", m, params.c_str());
    int n = json_parse(text, (int)strlen(text), tok, 512);
    if (n < 0) {
        return "bad test JSON";
    }
    devrpc_req_t r = { text, tok, json_get(text, tok, 0, "params") };
    g_answer = "no answer";
    g_calls.clear();
    fn(&r);
    if (calls) {
        *calls = g_calls;
    }
    return g_answer;
}

static void tables(bool appended, bool with_ops)
{
    memset(&s_sys, 0, sizeof(s_sys));
    s_sys.size = appended ? sizeof(SvcSys) : (uint32_t)offsetof(SvcSys, ms_timer);   // a base before 3.3 has SvcSys without its appended members
    s_sys.core_name = f_core_name;
    s_sys.ms = f_ms;
    s_sys.app_version = appended ? f_app_version : 0;
    s_sys.app_git = appended ? f_app_git : 0;
    s_ops.size = sizeof(s_ops);
    s_ops.state = f_state;
    s_ops.call = f_call;
    memset(&s_api, 0, sizeof(s_api));
    s_api.struct_size = sizeof(s_api);
    s_api.sys = &s_sys;
    s_api.ops = with_ops ? &s_ops : 0;
}

// devrpc_ping into an object, as m_ping writes it into its result
static std::string ping_members(void)
{
    static char buf[2048];
    sbuf_t b;
    sb_init(&b, buf, sizeof(buf));
    jw_t w;
    jw_init(&w, &b);
    jw_obj(&w);
    jw_kstr(&w, "backend", "c64u");
    devrpc_ping(&w);
    jw_end_obj(&w);
    return std::string(b.p, (size_t)b.len);
}

// ---- U46 P4: the base's files, its core folder, its memory, the media (fakes) ----------------------------------------------------------------------
static std::map<std::string, std::string> g_files;              // path -> bytes
static std::set<std::string> g_dirs;
static std::string g_media[2];                                  // plat_media's roles 0 (cartridge) and 1 (drive A)
static bool g_has_folder = true, g_fail_write, g_fail_rename, g_fail_mem;
static uint64_t g_fail_read_from = UINT64_MAX;                   // a read at or past this offset fails (U46 P5: the hash's second piece)
static uint32_t g_write_calls;
struct SvcFile { std::string path; };
static SvcFile *fs_open(const char *path, bool) { return g_files.count(path) ? new SvcFile{ path } : 0; }
static bool fs_write(SvcFile *f, uint64_t off, const void *buf, uint32_t len)
{
    g_write_calls++;
    if (g_fail_write) {
        return false;
    }
    std::string &d = g_files[f->path];
    if (off > d.size()) {
        return false;
    }
    d.replace((size_t)off, len, (const char *)buf, len);
    return true;
}
static bool fs_read(SvcFile *f, uint64_t off, void *buf, uint32_t len)
{
    const std::string &d = g_files[f->path];
    if (off >= g_fail_read_from || off + len > d.size()) {
        return false;
    }
    memcpy(buf, d.data() + off, len);
    return true;
}
static uint64_t fs_fsize(SvcFile *f) { return g_files[f->path].size(); }
static bool fs_writable(SvcFile *) { return true; }
static bool fs_sync(SvcFile *) { return true; }
static void fs_close(SvcFile *f) { delete f; }
static std::string parent(const std::string &p) { return p.substr(0, p.rfind('/')); }
static std::string base(const std::string &p) { return p.substr(p.rfind('/') + 1); }
static int fs_list(const char *dir, SvcFsEntry *out, int max)
{
    if (!g_dirs.count(dir)) {
        return -1;
    }
    int n = 0;
    for (auto &d : g_dirs) {
        if (parent(d) == dir && n < max) {
            memset(&out[n], 0, sizeof(out[n]));
            snprintf(out[n].name, sizeof(out[n].name), "%s", base(d).c_str());
            out[n++].dir = true;
        }
    }
    for (auto &f : g_files) {
        if (parent(f.first) == dir && n < max) {
            memset(&out[n], 0, sizeof(out[n]));
            snprintf(out[n].name, sizeof(out[n].name), "%s", base(f.first).c_str());
            out[n++].size = f.second.size();
        }
    }
    return n;
}
static int fs_list_long(const char *dir, SvcFsEntryLong *out, int max)
{
    std::vector<SvcFsEntry> e((size_t)(max > 0 ? max : 1));
    int n = fs_list(dir, e.data(), max);
    for (int i = 0; i < n; i++) {
        memset(&out[i], 0, sizeof(out[i]));
        strcpy(out[i].name, e[(size_t)i].name);                 // the fake's names fit both
        out[i].dir = e[(size_t)i].dir;
        out[i].size = e[(size_t)i].size;
    }
    return n;
}
static bool fs_stat(const char *path, uint64_t *size, bool *dir)
{
    *dir = g_dirs.count(path) > 0;
    *size = g_files.count(path) ? g_files[path].size() : 0;
    return *dir || g_files.count(path);
}
static bool fs_save(const char *path, const void *buf, uint32_t len)
{
    if (!g_dirs.count(parent(path))) {
        return false;
    }
    g_files[path] = std::string((const char *)buf, len);
    return true;
}
static bool fs_remove(const char *path) { return g_files.erase(path) > 0; }
static bool fs_mkdir(const char *path) { return g_dirs.count(parent(path)) && g_dirs.insert(path).second; }
static bool fs_rename(const char *from, const char *to)
{
    if (g_fail_rename || !g_files.count(from) || g_files.count(to)) {
        return false;
    }
    g_files[to] = g_files[from];
    g_files.erase(from);
    return true;
}
static std::string g_core = "/Usb0/cores/trx64u/";
static bool ctx_core_folder(const char *sub, char *out, int n)
{
    snprintf(out, (size_t)n, "%s", g_has_folder ? (g_core + sub).c_str() : "");
    return g_has_folder;
}
extern "C" int plat_media(int role, char *buf, int len)
{
    snprintf(buf, (size_t)len, "%s", g_media[role].c_str());
    return (int)g_media[role].size();
}
// the memory: what is held, the most held at once, every block's size
static std::map<void *, uint32_t> g_blocks;
static uint32_t g_held, g_peak;
static std::vector<uint32_t> g_allocs;
static void *mem_malloc(uint32_t n)
{
    if (g_fail_mem) {
        return 0;
    }
    void *p = malloc(n);
    g_blocks[p] = n;
    g_held += n;
    g_peak = g_held > g_peak ? g_held : g_peak;
    g_allocs.push_back(n);
    return p;
}
static void mem_free(void *p)
{
    g_held -= g_blocks[p];
    g_blocks.erase(p);
    free(p);
}
// U52: devboard.cc's calls
uint32_t g_cart_changes, g_disk_changes;
static bool g_ram;
static uint32_t g_ram_free = 16u << 20;
static const char *g_stream_why;
static uint16_t g_wr;
static int g_crt = -1;
static bool g_wr_during_save, g_disk_pend, g_flush_fails;
static uint32_t g_file_time = 77;
static std::string g_cart_now;                                  // what the cartridge's memory holds
const char *devboard_stream(int id, const char *ip, uint16_t port)
{
    g_calls.push_back("stream(" + std::to_string(id) + "," + ip + "," + std::to_string(port) + ")");
    return g_stream_why;
}
const char *monsrv_peer_ip(void) { return "192.0.2.7"; }
const char *devboard_ram_folder(void) { return g_ram ? "/C64RE-RAM/c64re" : 0; }
uint32_t devboard_ram_free(void) { return g_ram ? g_ram_free : 0; }
uint16_t devboard_cart_writes(void) { return g_wr; }
int devboard_cart_crt(void) { return g_crt; }
uint8_t devboard_cart_hw(void) { return 0x41; }
int devboard_cart_save(const char *path, char *msg, int msglen)
{
    if (g_fail_write) {
        snprintf(msg, (size_t)msglen, "medium full");
        return 1;
    }
    g_files[path] = g_cart_now;
    g_wr = (uint16_t)(g_wr + g_wr_during_save);
    return 0;
}
bool devboard_disk_pending(void) { return g_disk_pend; }
int devboard_disk_flush(char *msg, int msglen)
{
    snprintf(msg, (size_t)msglen, "%s", g_flush_fails ? "The drive is still writing the disk." : "");
    return g_flush_fails;
}
uint32_t devboard_clock(void) { return 5000; }
uint32_t devboard_file_time(const char *path) { return g_files.count(path) ? g_file_time : 0; }

static SvcFs s_fs;
static SvcCtx s_ctx;
static SvcMem s_mem;
static void file_tables(bool whole)
{
    tables(true, true);
    memset(&s_fs, 0, sizeof(s_fs));
    s_fs.size = whole ? sizeof(s_fs) : (uint32_t)offsetof(SvcFs, list_long);       // a base before 3.3 has no list_long
    s_fs.open = fs_open;
    s_fs.read = fs_read;
    s_fs.fsize = fs_fsize;
    s_fs.write = fs_write;
    s_fs.writable = fs_writable;
    s_fs.sync = fs_sync;
    s_fs.close = fs_close;
    s_fs.list = fs_list;
    s_fs.list_long = whole ? fs_list_long : 0;
    s_fs.stat = fs_stat;
    s_fs.save = fs_save;
    s_fs.remove = fs_remove;
    s_fs.mkdir = fs_mkdir;
    s_fs.rename = fs_rename;
    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.size = sizeof(s_ctx);
    s_ctx.core_folder = ctx_core_folder;
    s_mem.size = sizeof(s_mem);
    s_mem.malloc = mem_malloc;
    s_mem.free = mem_free;
    s_api.fs = &s_fs;
    s_api.ctx = &s_ctx;
    s_api.mem = &s_mem;
}

static std::string b64(const std::string &d)
{
    static const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (size_t i = 0; i < d.size(); i += 3) {
        uint32_t w = (uint8_t)d[i] << 16 | (i + 1 < d.size() ? (uint8_t)d[i + 1] << 8 : 0) | (i + 2 < d.size() ? (uint8_t)d[i + 2] : 0);
        o += a[w >> 18 & 63];
        o += a[w >> 12 & 63];
        o += i + 1 < d.size() ? a[w >> 6 & 63] : '=';
        o += i + 2 < d.size() ? a[w & 63] : '=';
    }
    return o;
}
static std::string sha_hex(const std::string &d)
{
    TrxSha256 s;
    uint8_t h[32];
    trx_sha_init(&s);
    trx_sha_add(&s, (const uint8_t *)d.data(), (uint32_t)d.size());
    trx_sha_final(&s, h);
    char t[65];
    for (int i = 0; i < 32; i++) {
        snprintf(t + 2 * i, 3, "%02x", h[i]);
    }
    return t;
}
static std::string field(const std::string &a, const char *k)    // a string member's value of a flat answer
{
    std::string key = std::string("\"") + k + "\":\"";
    size_t p = a.find(key);
    return p == std::string::npos ? "" : a.substr(p + key.size(), a.find('"', p + key.size()) - p - key.size());
}
static std::string begin(const std::string &name, size_t size, const std::string &sha)
{
    return req(devrpc_upload_begin, "upload/begin", "{\"name\":\"" + name + "\",\"size\":" + std::to_string(size) + ",\"sha256\":\"" + sha + "\"}");
}
static std::string chunk(const std::string &id, size_t off, const std::string &bytes)
{
    return req(devrpc_upload_chunk, "upload/chunk", "{\"id\":\"" + id + "\",\"offset\":" + std::to_string(off) + ",\"data_b64\":\"" + b64(bytes) + "\"}");
}
static std::string end_(const std::string &id) { return req(devrpc_upload_end, "upload/end", "{\"id\":\"" + id + "\"}"); }
// A whole upload of `data` as `name` in chunks of max_chunk: upload/end's answer
static std::string upload(const std::string &name, const std::string &data)
{
    std::string id = field(begin(name, data.size(), sha_hex(data)), "id");
    for (size_t o = 0; o < data.size(); o += DEVRPC_MAX_CHUNK) {
        chunk(id, o, data.substr(o, DEVRPC_MAX_CHUNK));
    }
    return end_(id);
}
static const std::string F = "/Usb0/cores/trx64u/c64re";

// U46 P4, §3.10: upload/begin, chunk, end, abort in the core's folder; the cleanup, the names, the type by content, the refusals, the holder's end, the heap
static void uploads(void)
{
    file_tables(true);
    g_dirs = { "/Usb0", "/Usb0/cores", "/Usb0/cores/trx64u" };
    std::string prg = std::string("\x01\x08", 2) + std::string(20000, 'p');
    std::string sha = sha_hex(prg);

    // begin's refusals: nothing made, no memory held
    struct { std::string params; const char *answer; } bad[] = {
        { "{\"size\":5,\"sha256\":\"" + sha + "\"}", "error -32602 upload/begin: name is needed (a file name of at most 255 characters)" },
        { "{\"name\":\"\",\"size\":5,\"sha256\":\"" + sha + "\"}", "error -32602 upload/begin: name is needed (a file name of at most 255 characters)" },
        { "{\"name\":\"a.prg\",\"size\":5,\"sha256\":\"" + sha.substr(1) + "\"}", "error -32602 upload/begin: sha256 must be the file's SHA-256 as 64 hex digits" },
        { "{\"name\":\"a.prg\",\"size\":5,\"sha256\":\"" + sha.substr(1) + "g\"}", "error -32602 upload/begin: sha256 must be the file's SHA-256 as 64 hex digits" },
        { "{\"name\":\"a.prg\",\"sha256\":\"" + sha + "\"}", "error -32602 upload/begin: size must be the file's length in bytes" },
        { "{\"name\":\"a.prg\",\"size\":0,\"sha256\":\"" + sha + "\"}", "error -32013 upload/begin: size must be 1 to 8454144 bytes (the largest file the device runs, an EasyFlash 3 CRT)" },
        { "{\"name\":\"a.prg\",\"size\":8454145,\"sha256\":\"" + sha + "\"}", "error -32013 upload/begin: size must be 1 to 8454144 bytes (the largest file the device runs, an EasyFlash 3 CRT)" },
        { "{\"name\":\"dir/\",\"size\":5,\"sha256\":\"" + sha + "\"}", "error -32602 upload/begin: name has no file name after its last slash: dir/" },
    };
    for (auto &b : bad) {
        std::string a = req(devrpc_upload_begin, "upload/begin", b.params);
        CHECK(a == b.answer);
        if (a != b.answer) {
            printf("  %s -> %s\n", b.params.c_str(), a.c_str());
        }
    }
    CHECK(!g_dirs.count(F) && g_files.empty() && g_held == 0);
    g_has_folder = false;
    CHECK(begin("a.prg", 5, sha) == "error -32013 upload/begin: no core folder: the core was not started from a .cor, so it has no folder on a medium");
    g_has_folder = true;

    // begin: the folder made, the file opened empty, the answer; one upload at a time
    g_peak = 0;
    CHECK(begin("games/Hello World!.prg", prg.size(), sha) == "{\"id\":\"u1\",\"frame_id\":1,\"max_chunk\":11904}");
    CHECK(g_dirs.count(F) && g_files.count(F + "/1-Hello_World_.prg") && g_files[F + "/1-Hello_World_.prg"].empty());
    CHECK(g_allocs.size() >= 2 && g_allocs[g_allocs.size() - 2] == 16 * sizeof(SvcFsEntryLong) && g_allocs.back() == 248 + sizeof(void *));
    CHECK(g_peak == 16 * sizeof(SvcFsEntryLong) && g_held == 248 + sizeof(void *));      // the listing is freed before the upload's block is taken
    CHECK(begin("b.prg", 5, sha) == "error -32013 upload/begin: an upload is open: end or abort u1");

    // chunk's refusals: nothing written
    g_write_calls = 0;
    CHECK(chunk("u2", 0, "ab") == "error -32602 upload/chunk: id must be the open upload's, u1");
    CHECK(chunk("u1", 3, "ab") == "error -32602 upload/chunk: offset must be the bytes received so far (chunks come in order): 0");
    CHECK(chunk("u1", 0, std::string(DEVRPC_MAX_CHUNK + 1, 'x')) == "error -32602 upload/chunk: a chunk is at most 11904 bytes (ping's limits.max_chunk)");
    CHECK(req(devrpc_upload_chunk, "upload/chunk", "{\"id\":\"u1\",\"offset\":0,\"data_b64\":\"YW=j\"}") == "error -32602 upload/chunk: data_b64 is no base64 (RFC 4648, padded)");
    CHECK(req(devrpc_upload_chunk, "upload/chunk", "{\"id\":\"u1\",\"offset\":0,\"data_b64\":\"YWJ\"}") == "error -32602 upload/chunk: data_b64 is no base64 (RFC 4648, padded)");
    CHECK(req(devrpc_upload_chunk, "upload/chunk", "{\"id\":\"u1\",\"offset\":0,\"data_b64\":\"YW\\/j\"}") == "error -32602 upload/chunk: data_b64 is no base64 (RFC 4648, padded)");
    CHECK(req(devrpc_upload_chunk, "upload/chunk", "{\"id\":\"u1\",\"offset\":0}") == "error -32602 upload/chunk: data_b64 is needed (the chunk's bytes in base64)");
    CHECK(g_write_calls == 0);
    // in order; end before the last byte is refused and the upload stays; then the rest, end
    CHECK(chunk("u1", 0, prg.substr(0, DEVRPC_MAX_CHUNK)) == "{\"received\":11904}");
    CHECK(chunk("u1", DEVRPC_MAX_CHUNK, prg.substr(DEVRPC_MAX_CHUNK) + "x") == "error -32602 upload/chunk: the chunk goes past the size upload/begin gave");
    CHECK(end_("u1") == "error -32602 upload/end: not every byte is there: received 11904 of 20002");
    CHECK(chunk("u1", DEVRPC_MAX_CHUNK, prg.substr(DEVRPC_MAX_CHUNK)) == "{\"received\":20002}");
    CHECK(end_("u1") == "{\"path\":\"" + F + "/1-Hello_World_.prg\",\"size\":20002,\"sha256\":\"" + sha + "\",\"ms\":{\"receive\":0,\"write\":0,\"hash\":0}}");
    CHECK(g_files[F + "/1-Hello_World_.prg"] == prg && g_held == 0);
    CHECK(end_("u1") == "error -32602 upload/end: no upload is open");

    // the cleanup at the next begin: every file no medium holds goes; a held one (either role, the path's case aside), a folder stay; n counts on past the
    // highest of the folder's names
    g_files[F + "/7-held.d64"] = "d";
    g_files[F + "/3-cart.crt"] = "c";
    g_files[F + "/notes.txt"] = "t";
    g_dirs.insert(F + "/sub");
    g_media[1] = "/USB0/cores/trx64u/c64re/7-held.d64";
    g_media[0] = F + "/3-cart.crt";
    CHECK(field(begin("x.prg", 1, sha_hex("x")), "id") == "u8");
    CHECK(g_files.count(F + "/7-held.d64") && g_files.count(F + "/3-cart.crt") && !g_files.count(F + "/1-Hello_World_.prg") && !g_files.count(F + "/notes.txt")
          && g_dirs.count(F + "/sub") && g_files.count(F + "/8-x.prg"));
    CHECK(req(devrpc_upload_abort, "upload/abort", "{\"id\":\"u7\"}") == "error -32602 upload/abort: id must be the open upload's, u8");
    CHECK(req(devrpc_upload_abort, "upload/abort", "{\"id\":\"u8\"}") == "{\"ok\":true}");
    CHECK(!g_files.count(F + "/8-x.prg") && g_held == 0);
    CHECK(req(devrpc_upload_abort, "upload/abort", "{\"id\":\"u8\"}") == "error -32602 upload/abort: no upload is open");
    g_media[0] = g_media[1] = "";

    // the type by content (§3.3): signatures, then sizes; the extension follows, a PRG and a file of another size keep their names
    std::string g64 = "GCR-1541" + std::string(100, '\0'), g71 = "GCR-1571" + std::string(100, '\0'), crt = "C64 CARTRIDGE   " + std::string(100, '\0');
    CHECK(field(upload("track.bin", g64), "path") == F + "/9-track.g64");
    CHECK(field(upload("side2", g71), "path") == F + "/10-side2.g71");
    CHECK(field(upload("game.CRT", crt), "path") == F + "/11-game.CRT");
    CHECK(field(upload("game.prg", crt), "path") == F + "/12-game.crt");
    struct { size_t size; const char *ext; } sizes[] = { { 174848, "d64" }, { 175531, "d64" }, { 196608, "d64" }, { 197376, "d64" }, { 349696, "d71" },
                                                         { 351062, "d71" }, { 819200, "d81" }, { 822400, "d81" } };
    uint32_t n = 13;
    for (auto &z : sizes) {
        std::string a = upload("disk.prg", std::string(z.size, 'd'));
        CHECK(field(a, "path") == F + "/" + std::to_string(n++) + "-disk." + z.ext);
    }
    CHECK(field(upload("disk.d64", std::string(174849, 'd')), "path") == F + "/21-disk.d64");                // no disk's size: the name as given
    CHECK(field(upload("prog", prg), "path") == F + "/22-prog");
    CHECK(g_files.size() == 1 && g_files.count(F + "/22-prog"));                                              // each begin cleaned the one before

    // names: the last part (either slash), A-Za-z0-9._- else '_', 48 characters with the extension kept
    CHECK(field(upload("a\\\\b c.prg", "x"), "path") == F + "/23-b_c.prg");
    CHECK(field(upload(std::string(60, 'n') + ".prg", "x"), "path") == F + "/24-" + std::string(44, 'n') + ".prg");
    CHECK(field(upload(std::string(60, 'n'), "x"), "path") == F + "/25-" + std::string(48, 'n'));

    // a hash that differs: refused, the file removed, the upload ended
    std::string id = field(begin("bad.prg", 3, sha_hex("abd")), "id");
    chunk(id, 0, "abc");
    CHECK(end_(id) == "error -32013 upload/end: the file's SHA-256 is not the sha256 upload/begin gave, the file is removed: " + sha_hex("abc"));
    CHECK(!g_files.count(F + "/26-bad.prg") && g_held == 0);
    // a failed write: refused, the file removed, the upload ended
    id = field(begin("w.prg", 3, sha_hex("abc")), "id");
    g_fail_write = true;
    CHECK(chunk(id, 0, "abc") == "error -32013 upload/chunk: the write failed (the medium may be full): the file is removed and the upload ended, at byte 0");
    g_fail_write = false;
    CHECK(!g_files.count(F + "/27-w.prg") && g_held == 0 && chunk(id, 0, "abc") == "error -32602 upload/chunk: no upload is open");
    // a rename that fails: refused, the file removed
    g_fail_rename = true;
    CHECK(upload("r.bin", g64) == "error -32013 upload/end: the file could not take the extension of its content, it is removed: " + F + "/28-r.bin");
    g_fail_rename = false;
    CHECK(!g_files.count(F + "/28-r.bin") && g_held == 0);
    // the holder's end removes an upload it did not end (D9), says so, holds nothing after
    id = field(begin("gone.prg", 6, sha_hex("abcdef")), "id");
    chunk(id, 0, "abc");
    g_log.clear();
    devrpc_holder_gone();
    CHECK(!g_files.count(F + "/29-gone.prg") && g_held == 0 && g_log == std::vector<std::string>{ "the RPC holder is gone; its upload 29-gone.prg did not end and is removed" });
    CHECK(chunk(id, 3, "def") == "error -32602 upload/chunk: no upload is open");
    // an ended upload stays at the holder's end
    upload("kept.prg", "k");
    devrpc_holder_gone();
    CHECK(g_files.count(F + "/30-kept.prg"));
    // a base without list_long lists with list (72-byte entries)
    file_tables(false);
    g_allocs.clear();
    CHECK(field(upload("old.prg", "o"), "path") == F + "/31-old.prg" && !g_files.count(F + "/30-kept.prg"));
    CHECK(g_allocs.size() == 2 && g_allocs[0] == 16 * sizeof(SvcFsEntry));
    tables(true, true);
}

// U51: download/begin, chunk, end: a file in order, its hash, the refusals, `remove`, the holder's end, the heap
static void downloads(void)
{
    file_tables(true);
    g_media[0] = g_media[1] = "";
    std::string big;
    for (int i = 0; i < 30000; i++) {
        big += (char)(i * 7 + i / 256);
    }
    auto beg = [](const std::string &p) { return req(devrpc_download_begin, "download/begin", "{\"path\":\"" + p + "\"}"); };
    auto get = [](const std::string &id, size_t off) {
        return req(devrpc_download_chunk, "download/chunk", "{\"id\":\"" + id + "\",\"offset\":" + std::to_string(off) + "}");
    };
    auto fin = [](const std::string &id, const char *more) { return req(devrpc_download_end, "download/end", "{\"id\":\"" + id + "\"" + more + "}"); };
    size_t held = g_held;
    CHECK(req(devrpc_download_begin, "download/begin", "{}") == "error -32602 download/begin: path is needed (a file on the device, at most 255 characters)");
    CHECK(beg("/SD/none") == "error -32013 download/begin: no such file: /SD/none");
    CHECK(get("d1", 0) == "error -32602 download/chunk: no download is open");
    g_files["/SD/a.bin"] = big;
    CHECK(beg("/SD/a.bin") == "{\"id\":\"d1\",\"frame_id\":1,\"size\":30000,\"max_chunk\":11904,\"revision\":null,\"mount_id\":null}");
    CHECK(beg("/SD/a.bin") == "error -32013 download/begin: a download is open: end it first, d1");
    CHECK(get("d2", 0) == "error -32602 download/chunk: id must be the open download's, d1");
    CHECK(get("d1", 5) == "error -32602 download/chunk: offset must be the bytes answered so far (chunks go in order): 0");
    for (size_t o = 0; o < big.size(); o += DEVRPC_MAX_CHUNK) {
        std::string part = big.substr(o, DEVRPC_MAX_CHUNK);
        CHECK(get("d1", o) == "{\"offset\":" + std::to_string(o) + ",\"bytes\":" + std::to_string(part.size()) + ",\"data_b64\":\"" + b64(part) + "\",\"last\":"
                                  + (o + part.size() == big.size() ? "true" : "false") + "}");
    }
    CHECK(fin("d1", "") == "{\"path\":\"/SD/a.bin\",\"bytes\":30000,\"complete\":true,\"sha256\":\"" + sha_hex(big) + "\",\"removed\":false}");
    CHECK(g_files.count("/SD/a.bin") && g_held == held);
    // every rest of the base64, and an empty file
    for (size_t n = 0; n < 5; n++) {
        std::string s = big.substr(0, n);
        g_files["/SD/s.bin"] = s;
        std::string id = field(beg("/SD/s.bin"), "id");
        CHECK(field(get(id, 0), "data_b64") == b64(s));
        CHECK(field(fin(id, ",\"remove\":true"), "sha256") == sha_hex(s) && !g_files.count("/SD/s.bin"));
    }
    // `remove` before the last byte removes nothing; nor does it a file in drive A
    std::string id = field(beg("/SD/a.bin"), "id");
    get(id, 0);
    CHECK(fin(id, ",\"remove\":true").find("\"complete\":false") != std::string::npos && g_files.count("/SD/a.bin"));
    g_files["/SD/d.d64"] = "d";
    g_media[1] = "/SD/d.d64";
    id = field(beg("/SD/d.d64"), "id");
    get(id, 0);
    CHECK(fin(id, ",\"remove\":true").find("\"removed\":false") != std::string::npos && g_files.count("/SD/d.d64"));
    g_media[1] = "";
    // the holder's end closes it
    id = field(beg("/SD/a.bin"), "id");
    devrpc_holder_gone();
    CHECK(g_held == held && get(id, 0) == "error -32602 download/chunk: no download is open");
    g_files.erase("/SD/a.bin");
    g_files.erase("/SD/d.d64");
    tables(true, true);
}

// U46 P3, U52 D6: stream/start to the connection's computer, stream/stop, the refusals, the holder's end (D9)
static void streams(void)
{
    std::vector<std::string> c;
    tables(true, true);
    g_op_code = OPE_OK;
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"port\":5000,\"session_id\":\"x\"}", &c)
          == "{\"kind\":\"video\",\"dest\":\"192.0.2.7:5000\",\"message\":\"Streaming to 192.0.2.7:5000\"}");
    CHECK(c == std::vector<std::string>{ "stream(0,192.0.2.7,5000)" });
    // without a port 11000 + the id; an address an older client gives is not used
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"audio\",\"ip\":\"198.51.100.9\"}", &c).find("\"dest\":\"192.0.2.7:11001\"") != std::string::npos);
    CHECK(c == std::vector<std::string>{ "stream(1,192.0.2.7,11001)" });
    // the holder's end stops both (D9), once
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == (std::vector<std::string>{ "stream.stop(id=0)", "stream.stop(id=1)" }));
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls.empty());
    // stream/stop; a stream the holder stopped is not stopped again at its end; one it did not start is stopped too
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\"}");
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"audio\"}");
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"audio\"}", &c) == "{\"kind\":\"audio\",\"stopped\":true}");
    CHECK(c == std::vector<std::string>{ "stream.stop(id=1)" });
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == std::vector<std::string>{ "stream.stop(id=0)" });
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"video\"}", &c) == "{\"kind\":\"video\",\"stopped\":true}" && c.size() == 1);
    for (const char *bad : { "{}", "{\"kind\":\"debug\"}", "{\"kind\":1}" }) {
        CHECK(req(devrpc_stream_start, "stream/start", bad, &c) == "error -32602 stream/start: kind must be \"video\" or \"audio\"" && c.empty());
    }
    for (const char *bad : { "0", "65536", "\"5000\"", "-1" }) {
        CHECK(req(devrpc_stream_start, "stream/start", std::string("{\"kind\":\"video\",\"port\":") + bad + "}", &c)
              == "error -32602 stream/start: port must be a number 1-65535" && c.empty());
    }
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"debug\"}", &c) == "error -32602 stream/stop: kind must be \"video\" or \"audio\"" && c.empty());
    // refused: the reason, and nothing for the holder's end to stop
    g_stream_why = "no cable";
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\"}") == "error -32013 stream/start: no cable");
    g_stream_why = 0;
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls.empty());
    // a stop that fails: refused; at the holder's end said in the log
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\"}");
    g_op_code = OPE_FAILED;
    g_op_msg = "the registry is busy";
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"video\"}") == "error -32013 the registry is busy");
    g_log.clear();
    devrpc_holder_gone();
    CHECK(g_log == std::vector<std::string>{ "the RPC holder is gone; its video stream did not stop: the registry is busy" });
    g_op_code = OPE_OK;
    g_op_msg = "";
}

// Each refusal of `bad` answers its error and calls no operation
struct Bad { std::string params, answer; };
static void refusals(void (*fn)(const devrpc_req_t *), const char *m, const std::vector<Bad> &bad)
{
    for (auto &b : bad) {
        std::vector<std::string> c;
        std::string a = req(fn, m, b.params, &c);
        CHECK(a == b.answer && c.empty());
        if (a != b.answer || !c.empty()) {
            printf("  %s %s -> %s (%zu calls)\n", m, b.params.c_str(), a.c_str(), c.size());
        }
    }
}

static const char *const WHERE = ",\"paused\":false,\"pc\":4660}";
// media/mount's end when plat_media's fake holds nothing: no mount_id
static const std::string MOUNTED = std::string(",\"revision\":0,\"mount_id\":0,\"ms\":{\"hash\":0,\"start\":0}") + WHERE;

// U46 P5, §3.3: media/mount, media/unmount, runtime/run_prg, session/load_prg; the operations they call and with what, their answers, the refusals
static void media(void)
{
    std::vector<std::string> c;
    file_tables(true);
    g_files.clear();
    g_dirs = { "/Usb0", "/Usb0/cores", "/Usb0/cores/trx64u", F };
    g_media[0] = g_media[1] = "";
    g_state = { { "set.Drive_Bus_ID", "8" } };
    g_op_code = OPE_OK;
    g_op_msg = "";
    std::string d64(174848, 'd'), crt = "C64 CARTRIDGE   " + std::string(9000, 'c');
    std::string basic = std::string("\x01\x08", 2) + "basic", code = std::string("\x00\xc0", 2) + "code";
    g_files[F + "/1-disk.d64"] = d64;
    g_files[F + "/2-cart.crt"] = crt;
    g_files[F + "/3-basic.prg"] = basic;
    g_files[F + "/4-code.prg"] = code;
    g_files[F + "/5-disk.g64"] = d64;                            // a d64 by content under a g64's name
    g_files[F + "/6-x.prg"] = "x";
    g_files[F + "/7-old.p00"] = std::string(26, 'h') + std::string("\x00\x10", 2) + "p00";
    g_files[F + "/8-top.prg"] = std::string("\xf0\xff", 2) + std::string(32, 't');
    std::string disk = "\"path\":\"" + F + "/1-disk.d64\"";

    // media/mount, a disk: drive.mount(drive_a, path, rw), the answer; read only; the unit as unit, slot, role or the default 8; the hash over 43 pieces
    g_peak = g_held = 0;
    g_allocs.clear();
    CHECK(req(devrpc_media_mount, "media/mount", "{" + disk + ",\"unit\":8}", &c)
          == "{\"mountedPath\":\"" + F + "/1-disk.d64\",\"type\":\"d64\",\"slot\":8,\"sha256\":\"" + sha_hex(d64) + "\"" + MOUNTED);
    CHECK(c == std::vector<std::string>{ "drive.mount(slot=\"drive_a\",path=\"" + F + "/1-disk.d64\",mode=\"rw\")" });
    CHECK(g_allocs == std::vector<uint32_t>{ 4096 } && g_peak == 4096 && g_held == 0);
    req(devrpc_media_mount, "media/mount", "{" + disk + ",\"write_protected\":true}", &c);
    CHECK(c == std::vector<std::string>{ "drive.mount(slot=\"drive_a\",path=\"" + F + "/1-disk.d64\",mode=\"ro\")" });
    req(devrpc_media_mount, "media/mount", "{" + disk + ",\"write_protected\":false,\"slot\":8}", &c);
    CHECK(c.size() == 1 && c[0].find("mode=\"rw\"") != std::string::npos);
    CHECK(req(devrpc_media_mount, "media/mount", "{" + disk + ",\"role\":\"drive8\"}", &c).find("\"slot\":8,") != std::string::npos && c.size() == 1);
    // the drive on bus ID 9: unit 9 is it, 8 (also the default) is no drive
    g_state["set.Drive_Bus_ID"] = "9";
    CHECK(req(devrpc_media_mount, "media/mount", "{" + disk + ",\"unit\":9}", &c).find("\"slot\":9,") != std::string::npos && c.size() == 1);
    CHECK(req(devrpc_media_mount, "media/mount", "{" + disk + ",\"role\":\"drive9\"}", &c).find("\"slot\":9,") != std::string::npos && c.size() == 1);
    refusals(devrpc_media_mount, "media/mount", {
        { "{" + disk + "}", "error -32602 media/mount: unit 8: no drive there; drive A answers to 9 (its setting Drive Bus ID)" },
        { "{" + disk + ",\"slot\":10}", "error -32602 media/mount: unit 10: no drive there; drive A answers to 9 (its setting Drive Bus ID)" },
    });
    g_state["set.Drive_Bus_ID"] = "8";
    // the other types by content: the operation and the type named
    struct { std::string name, bytes, type; } kinds[] = {
        { "a.g64", "GCR-1541" + std::string(500, 'g'), "g64" }, { "b.g71", "GCR-1571" + std::string(500, 'g'), "g71" },
        { "c.d71", std::string(349696, 'e'), "d71" }, { "d.D81", std::string(819200, 'f'), "d81" },
    };
    for (auto &k : kinds) {
        g_files[F + "/" + k.name] = k.bytes;
        std::string a = req(devrpc_media_mount, "media/mount", "{\"path\":\"" + F + "/" + k.name + "\"}", &c);
        CHECK(a == "{\"mountedPath\":\"" + F + "/" + k.name + "\",\"type\":\"" + k.type + "\",\"slot\":8,\"sha256\":\"" + sha_hex(k.bytes) + "\"" + MOUNTED);
        CHECK(c.size() == 1 && c[0].find("drive.mount(") == 0);
    }
    // a cartridge: crt.run(path), slot "cartridge"; a unit means nothing to it
    CHECK(req(devrpc_media_mount, "media/mount", "{\"path\":\"" + F + "/2-cart.crt\",\"unit\":12}", &c)
          == "{\"mountedPath\":\"" + F + "/2-cart.crt\",\"type\":\"crt\",\"slot\":\"cartridge\",\"sha256\":\"" + sha_hex(crt) + "\"" + MOUNTED);
    CHECK(c == std::vector<std::string>{ "crt.run(path=\"" + F + "/2-cart.crt\")" });
    // the refusals before the operation
    refusals(devrpc_media_mount, "media/mount", {
        { "{}", "error -32602 media/mount: path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"path\":\"\"}", "error -32602 media/mount: path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"path\":7}", "error -32602 media/mount: path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"path\":\"/" + std::string(519, 'p') + "\"}", "error -32602 media/mount: path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"bytes_b64\":\"AAAA\",\"name\":\"x.d64\"}", "error -32602 media/mount: bytes_b64 is not taken: upload it first (upload/begin, upload/chunk, upload/end) and give the path upload/end answers" },
        { "{" + disk + ",\"cart_type\":\"ef3\"}", "error -32602 media/mount: cart_type is not taken: the device runs .crt files, whose header names the type" },
        { "{\"path\":\"" + F + "/9-none.d64\"}", "error -32602 media/mount: cannot open " + F + "/9-none.d64" },
        { "{\"path\":\"" + F + "/3-basic.prg\"}", "error -32602 media/mount: not a disk or cartridge image by its content (a PRG goes to runtime/run_prg): " + F + "/3-basic.prg" },
        { "{\"path\":\"" + F + "/5-disk.g64\"}", "error -32602 media/mount: its content is a d64, its extension .g64 (the drive mounts by extension; upload/end names a file by its content)" },
        { "{" + disk + ",\"unit\":12}", "error -32602 media/mount: unit 12: a drive answers to 8-11" },
        { "{" + disk + ",\"unit\":7}", "error -32602 media/mount: unit 7: a drive answers to 8-11" },
        { "{" + disk + ",\"unit\":9}", "error -32602 media/mount: unit 9: no drive there; drive A answers to 8 (its setting Drive Bus ID)" },
        { "{" + disk + ",\"write_protected\":\"yes\"}", "error -32602 media/mount: write_protected must be true or false" },
    });
    // a read of the hash that fails, no memory for the piece: refused, nothing mounted, nothing held
    g_fail_read_from = 4096;
    refusals(devrpc_media_mount, "media/mount", { { "{" + disk + "}", "error -32013 media/mount: the file cannot be read (the medium is gone?): " + F + "/1-disk.d64" } });
    g_fail_read_from = UINT64_MAX;
    g_fail_mem = true;
    refusals(devrpc_media_mount, "media/mount", { { "{" + disk + "}", "error -32014 media/mount: no memory to hash " + F + "/1-disk.d64" } });
    g_fail_mem = false;
    CHECK(g_held == 0);
    // the operation's refusal: -32013 with its message
    g_op_code = OPE_FAILED;
    g_op_msg = "A .d81 needs a 1581: the drive gateware of this machine is a 1541 only.";
    CHECK(req(devrpc_media_mount, "media/mount", "{\"path\":\"" + F + "/d.D81\"}", &c) == std::string("error -32013 ") + g_op_msg && c.size() == 1);
    g_op_msg = "";
    CHECK(req(devrpc_media_mount, "media/mount", "{\"path\":\"" + F + "/2-cart.crt\"}") == "error -32013 crt.run refused it (OpErr -7)");

    // media/unmount: a unit's drive, the default; the cartridge by role or slot 0; "auto" by what plat_media's role 0 holds
    g_op_code = OPE_OK;
    struct { std::string params, call; } un[] = {
        { "{\"unit\":8}", "drive.eject(slot=\"drive_a\")" }, { "{}", "drive.eject(slot=\"drive_a\")" }, { "{\"role\":\"drive8\"}", "drive.eject(slot=\"drive_a\")" },
        { "{\"slot\":8}", "drive.eject(slot=\"drive_a\")" }, { "{\"role\":\"cartridge\"}", "c64.remove_cart()" }, { "{\"slot\":0}", "c64.remove_cart()" },
        { "{\"role\":\"auto\"}", "drive.eject(slot=\"drive_a\")" },
    };
    for (auto &u : un) {
        CHECK(req(devrpc_media_unmount, "media/unmount", u.params, &c) == std::string("{\"ok\":true,\"path\":null,\"revision\":0,\"mount_id\":0") + WHERE && c == std::vector<std::string>{ u.call });
    }
    g_state["set.Drive_Bus_ID"] = "9";                                   // "auto" without a cartridge ejects drive A on any bus ID
    CHECK(req(devrpc_media_unmount, "media/unmount", "{\"role\":\"auto\"}", &c) == std::string("{\"ok\":true,\"path\":null,\"revision\":0,\"mount_id\":0") + WHERE && c == std::vector<std::string>{ "drive.eject(slot=\"drive_a\")" });
    g_state["set.Drive_Bus_ID"] = "8";
    g_media[0] = F + "/2-cart.crt";
    CHECK(req(devrpc_media_unmount, "media/unmount", "{\"role\":\"auto\"}", &c).find("{\"ok\":true,\"path\":null,\"revision\":0,\"mount_id\":") == 0 && c == std::vector<std::string>{ "c64.remove_cart()" });
    g_media[0] = "";
    refusals(devrpc_media_unmount, "media/unmount", {
        { "{\"unit\":9}", "error -32602 media/unmount: unit 9: no drive there; drive A answers to 8 (its setting Drive Bus ID)" },
        { "{\"role\":\"drive11\"}", "error -32602 media/unmount: unit 11: no drive there; drive A answers to 8 (its setting Drive Bus ID)" },
        { "{\"unit\":3}", "error -32602 media/unmount: unit 3: a drive answers to 8-11" },
    });
    g_op_code = OPE_FAILED;
    g_op_msg = "No cartridge library";
    CHECK(req(devrpc_media_unmount, "media/unmount", "{\"role\":\"cartridge\"}") == "error -32013 No cartridge library");

    // runtime/run_prg: prg.run without run (BASIC RUN at $0801, else SYS at the load address), prg.load with it; the load address read from the file
    g_op_code = OPE_OK;
    g_op_msg = "";
    CHECK(req(devrpc_run_prg, "runtime/run_prg", "{\"prg_path\":\"" + F + "/3-basic.prg\"}", &c) == std::string("{\"loadAddress\":2049,\"action\":\"BASIC RUN\"") + WHERE);
    CHECK(c == std::vector<std::string>{ "prg.run(path=\"" + F + "/3-basic.prg\")" });
    CHECK(req(devrpc_run_prg, "runtime/run_prg", "{\"prg_path\":\"" + F + "/4-code.prg\",\"run\":null}", &c)
          == std::string("{\"loadAddress\":49152,\"action\":\"g $c000 (default = load address)\"") + WHERE);
    CHECK(c == std::vector<std::string>{ "prg.run(path=\"" + F + "/4-code.prg\")" });
    for (const char *run : { "2112", "\"$0840\"", "\"0x0840\"", "\"0X0840\"", "\"0840\"", "\"840\"" }) {
        CHECK(req(devrpc_run_prg, "runtime/run_prg", "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":" + run + "}", &c)
              == std::string("{\"loadAddress\":2049,\"action\":\"g $0840\"") + WHERE);
        CHECK(c == std::vector<std::string>{ "prg.load(path=\"" + F + "/3-basic.prg\",start=2112)" });
    }
    CHECK(req(devrpc_run_prg, "runtime/run_prg", "{\"prg_path\":\"" + F + "/4-code.prg\",\"run\":\"$c006\"}", &c).find("\"action\":\"g $c006\"") != std::string::npos
          && c == std::vector<std::string>{ "prg.load(path=\"" + F + "/4-code.prg\",start=49158)" });
    CHECK(req(devrpc_run_prg, "runtime/run_prg", "{\"prg_path\":\"" + F + "/7-old.p00\"}", &c).find("\"loadAddress\":4096,") != std::string::npos && c.size() == 1);
    std::string runbad = "error -32602 runtime/run_prg: run must be an address 0-65535: a number, or hex text such as 0840, $0840 or 0x0840";
    refusals(devrpc_run_prg, "runtime/run_prg", {
        { "{}", "error -32602 runtime/run_prg: prg_path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"path\":\"" + F + "/3-basic.prg\"}", "error -32602 runtime/run_prg: prg_path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"bytes_b64\":\"AQhh\"}", "error -32602 runtime/run_prg: bytes_b64 is not taken: upload it first (upload/begin, upload/chunk, upload/end) and give the path upload/end answers" },
        { "{\"prg_path\":\"" + F + "/9-none.prg\"}", "error -32602 runtime/run_prg: cannot open " + F + "/9-none.prg" },
        { "{\"prg_path\":\"" + F + "/6-x.prg\"}", "error -32602 runtime/run_prg: the file is no program (shorter than its 2-byte load address, or longer than 64 KB): " + F + "/6-x.prg" },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":65536}", runbad },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":-1}", runbad },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":\"zz\"}", runbad },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":\"\"}", runbad },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":\"$10000\"}", runbad },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":true}", runbad },
    });
    g_op_code = OPE_FAILED;
    g_op_msg = "$0300 is in the zero page, stack or KERNAL work area: a typed SYS cannot start it, and this bitstream cannot set the CPU's address";
    CHECK(req(devrpc_run_prg, "runtime/run_prg", "{\"prg_path\":\"" + F + "/4-code.prg\",\"run\":768}", &c) == std::string("error -32013 ") + g_op_msg && c.size() == 1);

    // session/load_prg: prg.load_reset; the end address of the last byte (wrapping at $FFFF), the bytes after the load address, reset: true
    g_op_code = OPE_OK;
    g_op_msg = "";
    CHECK(req(devrpc_load_prg, "session/load_prg", "{\"prg_path\":\"" + F + "/3-basic.prg\",\"load_address\":2049,\"run\":null}", &c)
          == std::string("{\"loadAddress\":2049,\"endAddress\":2053,\"bytesLoaded\":5,\"reset\":true") + WHERE);
    CHECK(c == std::vector<std::string>{ "prg.load_reset(path=\"" + F + "/3-basic.prg\")" });
    CHECK(req(devrpc_load_prg, "session/load_prg", "{\"prg_path\":\"" + F + "/8-top.prg\"}", &c)
          == std::string("{\"loadAddress\":65520,\"endAddress\":15,\"bytesLoaded\":32,\"reset\":true") + WHERE);
    refusals(devrpc_load_prg, "session/load_prg", {
        { "{}", "error -32602 session/load_prg: prg_path is needed: a file on the device (what upload/end answered), at most 519 characters" },
        { "{\"bytes_b64\":\"AQhh\",\"prg_path\":\"" + F + "/3-basic.prg\"}", "error -32602 session/load_prg: bytes_b64 is not taken: upload it first (upload/begin, upload/chunk, upload/end) and give the path upload/end answers" },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"run\":2049}", "error -32602 session/load_prg: run is not taken: runtime/run_prg does it" },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"load_address\":4096}", "error -32602 session/load_prg: load_address must be the file's own (the device loads a file where its header says; rewrite the header before the upload): $0801" },
        { "{\"prg_path\":\"" + F + "/3-basic.prg\",\"load_address\":\"0801\"}", "error -32602 session/load_prg: load_address must be the file's own (the device loads a file where its header says; rewrite the header before the upload): $0801" },
        { "{\"prg_path\":\"" + F + "/6-x.prg\"}", "error -32602 session/load_prg: the file is no program (shorter than its 2-byte load address, or longer than 64 KB): " + F + "/6-x.prg" },
    });
    g_op_code = OPE_FAILED;
    g_op_msg = "No program loader: no library exports \"cbmprg\"";
    CHECK(req(devrpc_load_prg, "session/load_prg", "{\"prg_path\":\"" + F + "/3-basic.prg\"}") == std::string("error -32013 ") + g_op_msg);
    g_op_code = OPE_OK;
    g_op_msg = "";
    CHECK(g_held == 0);
    g_state.clear();
    tables(true, true);
}

// U46 P6, §3.4, §3.5: session/drive_status, session/drive_power, session/drive_reset, session/reset, session/power and devrpc_poll's power off
static void machine(void)
{
    std::vector<std::string> c;
    tables(true, true);
    g_op_code = OPE_OK;
    g_op_msg = "";
    g_state = { { "set.Drive_Bus_ID", "8" }, { "set.Drive", "Enabled" }, { "hw.drive_a", "1541" } };

    // session/drive_status: reads only; the disk, the type's kinds, the unit as the other drive methods read it
    CHECK(req(devrpc_drive_status, "session/drive_status", "{}", &c)
          == std::string("{\"device\":8,\"powered\":true,\"type\":\"1541\",\"busId\":8,\"disk\":null,\"kinds\":[\"d64\",\"g64\"]") + WHERE && c.empty());
    g_state["drive.drive_a.image"] = "8-DISK.D64";
    g_state["drive.drive_a.path"] = F + "/8-DISK.D64";
    CHECK(req(devrpc_drive_status, "session/drive_status", "{\"unit\":8}", &c)
          == "{\"device\":8,\"powered\":true,\"type\":\"1541\",\"busId\":8,\"disk\":{\"path\":\"" + F + "/8-DISK.D64\",\"format\":\"d64\",\"revision\":0,\"mount_id\":0},\"kinds\":[\"d64\",\"g64\"]"
             + WHERE && c.empty());
    g_state.erase("drive.drive_a.path");                         // an unlinked or blank disk: an image without a file
    g_state["drive.drive_a.image"] = "blank.g71";
    g_state["hw.drive_a"] = "1571";
    CHECK(req(devrpc_drive_status, "session/drive_status", "{\"role\":\"drive8\"}", &c)
          == std::string("{\"device\":8,\"powered\":true,\"type\":\"1571\",\"busId\":8,\"disk\":{\"path\":null,\"format\":\"g71\",\"revision\":0,\"mount_id\":0},"
                         "\"kinds\":[\"d64\",\"g64\",\"d71\",\"g71\"]") + WHERE);
    g_state.erase("drive.drive_a.image");
    g_state["hw.drive_a"] = "1581";
    CHECK(req(devrpc_drive_status, "session/drive_status", "{}").find("\"type\":\"1581\",\"busId\":8,\"disk\":null,\"kinds\":[\"d81\"]") != std::string::npos);
    g_state["set.Drive"] = "Disabled";
    CHECK(req(devrpc_drive_status, "session/drive_status", "{}").find("{\"device\":8,\"powered\":false,\"type\":\"1581\",") == 0);
    g_state["set.Drive"] = "Enabled";
    g_state.erase("hw.drive_a");                                 // no ROM made the drive a type: off whatever the setting says
    CHECK(req(devrpc_drive_status, "session/drive_status", "{}") == std::string("{\"device\":8,\"powered\":false,\"type\":null,\"busId\":8,\"disk\":null,\"kinds\":[]") + WHERE);
    g_state["hw.drive_a"] = "1541";
    g_state["set.Drive_Bus_ID"] = "10";
    CHECK(req(devrpc_drive_status, "session/drive_status", "{\"unit\":10}").find("{\"device\":10,\"powered\":true,\"type\":\"1541\",\"busId\":10,") == 0);
    refusals(devrpc_drive_status, "session/drive_status", {
        { "{}", "error -32602 session/drive_status: unit 8: no drive there; drive A answers to 10 (its setting Drive Bus ID)" },
        { "{\"unit\":12}", "error -32602 session/drive_status: unit 12: a drive answers to 8-11" },
    });
    g_state["set.Drive_Bus_ID"] = "8";

    // session/drive_power: the setting Drive by settings.set; the bare press off and on
    CHECK(req(devrpc_drive_power, "session/drive_power", "{\"unit\":8,\"on\":false}", &c) == std::string("{\"device\":8,\"powered\":false") + WHERE);
    CHECK(c == std::vector<std::string>{ "settings.set(key=\"Drive\",value=\"Disabled\")" } && g_state["set.Drive"] == "Disabled");
    CHECK(req(devrpc_drive_power, "session/drive_power", "{\"on\":true}", &c) == std::string("{\"device\":8,\"powered\":true") + WHERE);
    CHECK(c == std::vector<std::string>{ "settings.set(key=\"Drive\",value=\"Enabled\")" });
    CHECK(req(devrpc_drive_power, "session/drive_power", "{\"unit\":8,\"on\":null}", &c) == std::string("{\"device\":8,\"reinitialized\":true") + WHERE);
    CHECK(c == (std::vector<std::string>{ "settings.set(key=\"Drive\",value=\"Disabled\")", "settings.set(key=\"Drive\",value=\"Enabled\")" }));
    g_state["set.Drive"] = "Disabled";                           // the press switches a drive that was off on
    CHECK(req(devrpc_drive_power, "session/drive_power", "{}", &c) == std::string("{\"device\":8,\"reinitialized\":true") + WHERE && c.size() == 2);
    CHECK(g_state["set.Drive"] == "Enabled");
    refusals(devrpc_drive_power, "session/drive_power", {
        { "{\"unit\":9,\"on\":true}", "error -32602 session/drive_power: unit 9: no drive there; drive A answers to 8 (its setting Drive Bus ID)" },
        { "{\"on\":1}", "error -32602 session/drive_power: on must be true or false (none: the power switch pressed off and on)" },
        { "{\"on\":\"true\"}", "error -32602 session/drive_power: on must be true or false (none: the power switch pressed off and on)" },
    });
    // no type (no ROM): switched on it stays off, refused; switched off it answers
    g_state.erase("hw.drive_a");
    std::string norom = "error -32013 session/drive_power: the setting Drive is Enabled but the drive stays off: it has no type yet (no drive ROM; the state hw.drive_a names none)";
    CHECK(req(devrpc_drive_power, "session/drive_power", "{\"on\":true}", &c) == norom && c.size() == 1);
    CHECK(req(devrpc_drive_power, "session/drive_power", "{}", &c) == norom && c.size() == 2);
    CHECK(req(devrpc_drive_power, "session/drive_power", "{\"on\":false}") == std::string("{\"device\":8,\"powered\":false") + WHERE);
    g_state["hw.drive_a"] = "1541";
    // the operation's refusal: -32013, and the bare press stops at the first
    g_op_code = OPE_IO;
    g_op_msg = "Drive enable: the value holds for this session; the .cfg could not be written";
    CHECK(req(devrpc_drive_power, "session/drive_power", "{}", &c) == std::string("error -32013 ") + g_op_msg && c.size() == 1);
    g_op_code = OPE_OK;
    g_op_msg = "";

    // session/drive_reset: drive.reset(drive_a); held cannot be served
    CHECK(req(devrpc_drive_reset, "session/drive_reset", "{\"unit\":8}", &c) == std::string("{\"device\":8") + WHERE);
    CHECK(c == std::vector<std::string>{ "drive.reset(slot=\"drive_a\")" });
    refusals(devrpc_drive_reset, "session/drive_reset", {
        { "{\"unit\":8,\"held\":true}", "error -32602 session/drive_reset: held is not taken: the device pulses the drive's reset, it cannot hold the line" },
        { "{\"held\":false}", "error -32602 session/drive_reset: held is not taken: the device pulses the drive's reset, it cannot hold the line" },
        { "{\"unit\":11}", "error -32602 session/drive_reset: unit 11: no drive there; drive A answers to 8 (its setting Drive Bus ID)" },
    });
    g_op_code = OPE_FAILED;
    g_op_msg = "No drive in slot drive_a";
    CHECK(req(devrpc_drive_reset, "session/drive_reset", "{}") == std::string("error -32013 ") + g_op_msg);
    g_op_code = OPE_OK;
    g_op_msg = "";

    // session/reset: cold (the default) machine.cold_reset, soft machine.warm_reset; c64Cycles with paused and pc
    std::string cold = "{\"mode\":\"cold\",\"c64Cycles\":987654,\"paused\":false,\"pc\":4660}";
    CHECK(req(devrpc_reset, "session/reset", "{}", &c) == cold && c == std::vector<std::string>{ "machine.cold_reset()" });
    CHECK(req(devrpc_reset, "session/reset", "{\"mode\":null}", &c) == cold && c.size() == 1);
    CHECK(req(devrpc_reset, "session/reset", "{\"mode\":\"cold\"}", &c) == cold && c.size() == 1);
    CHECK(req(devrpc_reset, "session/reset", "{\"mode\":\"soft\"}", &c) == "{\"mode\":\"soft\",\"c64Cycles\":987654,\"paused\":false,\"pc\":4660}"
          && c == std::vector<std::string>{ "machine.warm_reset()" });
    refusals(devrpc_reset, "session/reset", {
        { "{\"mode\":\"warm\"}", "error -32602 session/reset: mode must be \"soft\" or \"cold\" (none: cold)" },
        { "{\"mode\":\"hard\"}", "error -32602 session/reset: mode must be \"soft\" or \"cold\" (none: cold)" },
        { "{\"mode\":\"\"}", "error -32602 session/reset: mode must be \"soft\" or \"cold\" (none: cold)" },
        { "{\"mode\":1}", "error -32602 session/reset: mode must be \"soft\" or \"cold\" (none: cold)" },
    });
    g_op_code = OPE_FAILED;
    g_op_msg = "Nothing to reset yet: no program is loaded";
    CHECK(req(devrpc_reset, "session/reset", "{\"mode\":\"soft\"}") == std::string("error -32013 ") + g_op_msg);
    g_op_code = OPE_OK;
    g_op_msg = "";

    // session/power: off answered first, machine.power_off at the first poll pass 200 ms later, logged; on and anything else refused
    g_log.clear();
    g_calls.clear();
    devrpc_poll();
    CHECK(g_calls.empty() && g_log.empty());
    refusals(devrpc_power, "session/power", {
        { "{\"op\":\"on\"}", "error -32013 session/power: the board cannot switch itself on" },
        { "{}", "error -32602 session/power: op must be \"off\" (\"on\": the board cannot switch itself on)" },
        { "{\"op\":\"cycle\"}", "error -32602 session/power: op must be \"off\" (\"on\": the board cannot switch itself on)" },
        { "{\"op\":0}", "error -32602 session/power: op must be \"off\" (\"on\": the board cannot switch itself on)" },
    });
    devrpc_poll();
    CHECK(g_calls.empty());
    g_ms = 0xFFFFFF81u;                                          // the base's clock wraps between the answer and the pass (odd: the | 1 adds nothing)
    CHECK(req(devrpc_power, "session/power", "{\"op\":\"off\"}", &c) == "{\"op\":\"off\",\"powered\":false,\"c64Cycles\":987654,\"paused\":false,\"pc\":4660}"
          && c.empty());
    g_calls.clear();
    g_ms += 199;
    devrpc_poll();
    CHECK(g_calls.empty() && g_log.empty());
    g_ms += 1;
    g_op_msg = "Power off sent to the control module";
    devrpc_poll();
    CHECK(g_calls == std::vector<std::string>{ "machine.power_off()" } && g_log == std::vector<std::string>{ "session/power off: Power off sent to the control module" });
    g_calls.clear();
    g_ms += 1000;
    devrpc_poll();
    CHECK(g_calls.empty());                                      // once
    g_op_code = OPE_FAILED;
    g_op_msg = "The ESP32 control module is not there (no link)";
    g_ms |= 1;
    req(devrpc_power, "session/power", "{\"op\":\"off\"}");
    g_calls.clear();
    g_log.clear();
    g_ms += 200;
    devrpc_poll();
    CHECK(g_calls.size() == 1 && g_log == std::vector<std::string>{ "session/power off refused: The ESP32 control module is not there (no link)" });
    g_op_code = OPE_OK;
    g_op_msg = "";
    g_state.clear();
}

// ---- U46 P7: the C64's keys and joystick lines (§3.2) ----------------------------------------------------------------------------------------------
// The base's SvcIo members of base 4.4 (api.md 4.15.20-4.15.25): each call recorded into g_calls (with the operations' calls, so the order shows), a key
// matrix as its 8 bytes m[0]..m[7] in hex; keys_tap answers false when its queue has no room (g_tap_room places, each tap takes one)
static int g_tap_room = 127;
static std::string mhex(const uint8_t *m)
{
    if (!m) {
        return "null";
    }
    char t[17];
    for (int i = 0; i < 8; i++) {
        snprintf(t + 2 * i, 3, "%02x", m[i]);
    }
    return t;
}
static bool io_keys_tap(const uint8_t m[8], bool restore, uint8_t hold, uint8_t gap)
{
    if (g_tap_room <= 0) {
        return false;
    }
    g_tap_room--;
    g_calls.push_back("keys_tap(" + mhex(m) + "," + std::to_string(restore) + "," + std::to_string(hold) + "," + std::to_string(gap) + ")");
    return true;
}
static void io_keys_press(const uint8_t m[8]) { g_calls.push_back("keys_press(" + mhex(m) + ")"); }
static void io_keys_release(const uint8_t m[8]) { g_calls.push_back("keys_release(" + mhex(m) + ")"); }
static void io_keys_release_all(void) { g_calls.push_back("keys_release_all()"); }
static void io_joy_set(int port, uint8_t pressed) { g_calls.push_back("joy_set(" + std::to_string(port) + "," + std::to_string(pressed) + ")"); }
static void io_joy_release_all(void) { g_calls.push_back("joy_release_all()"); }
// what the sources hold: only asked here (a null pointer is skipped); false for a host without the sources (g_no_sources), which ignores the others
static bool g_no_sources;
static int g_held_asked;
static bool io_input_held(uint8_t m[8], bool *restore, uint8_t joy[2])
{
    g_held_asked++;
    return !g_no_sources && !m && !restore && !joy;
}
static SvcIo s_io;
// base 4.4's io (with_keys), or one that ends before keys_tap (base 4.3)
static void io_tables(bool with_keys)
{
    tables(true, true);
    memset(&s_io, 0, sizeof(s_io));
    s_io.size = with_keys ? sizeof(s_io) : (uint32_t)offsetof(SvcIo, keys_tap);
    s_io.keys_tap = io_keys_tap;
    s_io.keys_press = io_keys_press;
    s_io.keys_release = io_keys_release;
    s_io.keys_release_all = io_keys_release_all;
    s_io.joy_set = io_joy_set;
    s_io.joy_release_all = io_joy_release_all;
    s_io.input_held = io_input_held;
    s_api.io = &s_io;
}

// The matrix of keys given as (col, row): m[col] bit row, as api.md 4.15.20.2 lays it out (RETURN m[0] bit 1, A m[1] bit 2, left SHIFT m[1] bit 7)
static std::string mat(std::initializer_list<std::pair<int, int>> keys)
{
    uint8_t m[8] = { 0 };
    for (auto &k : keys) {
        m[k.first] |= (uint8_t)(1u << k.second);
    }
    return mhex(m);
}
static std::string tap(std::initializer_list<std::pair<int, int>> keys, int hold = 5, int gap = 5)
{
    return "keys_tap(" + mat(keys) + ",0," + std::to_string(hold) + "," + std::to_string(gap) + ")";
}
static const std::pair<int, int> RET = { 0, 1 }, LSH = { 1, 7 };

// The 64 key ids of the TRX64 daemon (keyboard.rs key_matrix) at (col, row); written down from the KERNAL 901227-03's decode table at $EB81, whose
// entry col * 8 + row is the key's PETSCII: $14 DEL, $0D RETURN, $1D, $88 F7, $85 F1, $86 F3, $87 F5, $11; '3' 'W' 'A' '4' 'Z' 'S' 'E' $01 (left SHIFT); ...
static const struct { const char *id; int col, row; } k_ids[64] = {
    { "DEL", 0, 0 }, { "RETURN", 0, 1 }, { "CRSR_RT", 0, 2 }, { "F7", 0, 3 }, { "F1", 0, 4 }, { "F3", 0, 5 }, { "F5", 0, 6 }, { "CRSR_DN", 0, 7 },
    { "3", 1, 0 }, { "W", 1, 1 }, { "A", 1, 2 }, { "4", 1, 3 }, { "Z", 1, 4 }, { "S", 1, 5 }, { "E", 1, 6 }, { "L_SHIFT", 1, 7 },
    { "5", 2, 0 }, { "R", 2, 1 }, { "D", 2, 2 }, { "6", 2, 3 }, { "C", 2, 4 }, { "F", 2, 5 }, { "T", 2, 6 }, { "X", 2, 7 },
    { "7", 3, 0 }, { "Y", 3, 1 }, { "G", 3, 2 }, { "8", 3, 3 }, { "B", 3, 4 }, { "H", 3, 5 }, { "U", 3, 6 }, { "V", 3, 7 },
    { "9", 4, 0 }, { "I", 4, 1 }, { "J", 4, 2 }, { "0", 4, 3 }, { "M", 4, 4 }, { "K", 4, 5 }, { "O", 4, 6 }, { "N", 4, 7 },
    { "+", 5, 0 }, { "P", 5, 1 }, { "L", 5, 2 }, { "-", 5, 3 }, { ".", 5, 4 }, { ":", 5, 5 }, { "@", 5, 6 }, { ",", 5, 7 },
    { "POUND", 6, 0 }, { "*", 6, 1 }, { ";", 6, 2 }, { "HOME", 6, 3 }, { "R_SHIFT", 6, 4 }, { "=", 6, 5 }, { "UP_ARROW", 6, 6 }, { "/", 6, 7 },
    { "1", 7, 0 }, { "LARROW", 7, 1 }, { "CTRL", 7, 2 }, { "2", 7, 3 }, { "SPACE", 7, 4 }, { "C_EQ", 7, 5 }, { "Q", 7, 6 }, { "RUN_STOP", 7, 7 },
};
static std::pair<int, int> at(const char *id)
{
    for (auto &k : k_ids) {
        if (!strcmp(k.id, id)) {
            return { k.col, k.row };
        }
    }
    CHECK(!"no such key id in the test's table");
    return { 0, 0 };
}

static std::string typed(const std::string &text_json, const std::string &more = "")
{
    return "{\"text\":" + text_json + more + "}";
}

static void input(void)
{
    std::vector<std::string> c;
    const std::string TYPED10 = "{\"c64Cycles\":987654,\"queued\":10}";

    // a base without the members (4.3: io ends before keys_tap; no io at all; 4.4 on a host without the sources, input_held false): -32013, nothing
    // called; the refusal before the parameters are read
    for (int pass = 0; pass < 3; pass++) {
        io_tables(pass == 2);
        if (pass == 1) {
            s_api.io = 0;
        }
        g_no_sources = pass == 2;
        const char *no = pass < 2 ? "this base has no key and joystick input (SvcIo::keys_tap and its members, base 4.4)"
                                  : "this host has no key and joystick sources (SvcIo::input_held answers false)";
        CHECK(req(devrpc_type, "session/type", typed("\"A\""), &c) == std::string("error -32013 session/type: ") + no && c.empty());
        CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"A\"}", &c) == std::string("error -32013 session/key_down: ") + no && c.empty());
        CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"RESTORE\"}", &c) == std::string("error -32013 session/key_down: ") + no && c.empty());
        CHECK(req(devrpc_key_up, "session/key_up", "{\"key\":\"A\"}", &c) == std::string("error -32013 session/key_up: ") + no && c.empty());
        CHECK(req(devrpc_release_keys, "session/release_keys", "{}", &c) == std::string("error -32013 session/release_keys: ") + no && c.empty());
        CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":2,\"fire\":true}", &c) == std::string("error -32013 session/joystick_set: ") + no
              && c.empty());
        CHECK(req(devrpc_joystick_clear, "session/joystick_clear", "{}", &c) == std::string("error -32013 session/joystick_clear: ") + no && c.empty());
        CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":3}", &c) == std::string("error -32013 session/joystick_set: ") + no && c.empty());
        CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"FOO\"}", &c) == std::string("error -32013 session/key_down: ") + no && c.empty());
        devrpc_holder_gone();
        devrpc_poll();
        CHECK(g_calls.empty());
    }
    CHECK(g_held_asked == 9);                                    // asked by each call on the host with the members, with null pointers only
    g_no_sources = false;

    // session/type: a tap per character, hold and gap 80,000 cycles = 5 ticks of 20 ms at PAL's 985,248 Hz (4.06, rounded up); letters, digits, '*',
    // the space, RETURN for "\n" (P m[5] bit 1, R m[2] bit 1, I m[4] bit 1, N m[4] bit 7, T m[2] bit 6, SPACE m[7] bit 4, 6 m[2] bit 3, * m[6] bit 1, 7 m[3]
    // bit 0, RETURN m[0] bit 1)
    io_tables(true);
    g_tap_room = 127;
    CHECK(req(devrpc_type, "session/type", typed("\"PRINT 6*7\\n\"", ",\"session_id\":\"x\""), &c) == TYPED10);
    CHECK(c == (std::vector<std::string>{ tap({ { 5, 1 } }), tap({ { 2, 1 } }), tap({ { 4, 1 } }), tap({ { 4, 7 } }), tap({ { 2, 6 } }), tap({ { 7, 4 } }),
                                          tap({ { 2, 3 } }), tap({ { 6, 1 } }), tap({ { 3, 0 } }), tap({ RET }) }));
    // lower case types the same keys as upper case; "\r" is RETURN too; the shifted characters go with the left SHIFT on their keys
    CHECK(req(devrpc_type, "session/type", typed("\"aZ\\r\\\"()?<>[]!#$%&'\""), &c) == "{\"c64Cycles\":987654,\"queued\":17}");
    CHECK(c == (std::vector<std::string>{ tap({ { 1, 2 } }), tap({ { 1, 4 } }), tap({ RET }),
                                          tap({ LSH, at("2") }), tap({ LSH, at("8") }), tap({ LSH, at("9") }), tap({ LSH, at("/") }), tap({ LSH, at(",") }),
                                          tap({ LSH, at(".") }), tap({ LSH, at(":") }), tap({ LSH, at(";") }), tap({ LSH, at("1") }), tap({ LSH, at("3") }),
                                          tap({ LSH, at("4") }), tap({ LSH, at("5") }), tap({ LSH, at("6") }), tap({ LSH, at("7") }) }));
    // every key named by its own character, unshifted; '^', '_' and the pound sign (as \u00a3 and as UTF-8) on UP_ARROW, LARROW and POUND
    {
        const char *own = "+-.:@,*;=/0123456789";            // 20 characters
        CHECK(req(devrpc_type, "session/type", typed(std::string("\"") + own + "\""), &c) == "{\"c64Cycles\":987654,\"queued\":20}" && c.size() == 20);
        for (size_t i = 0; i < 20 && i < c.size(); i++) {
            char one[2] = { own[i], 0 };
            CHECK(c[i] == tap({ at(one) }));
        }
    }
    CHECK(req(devrpc_type, "session/type", typed("\"^_\\u00a3\xc2\xa3\""), &c) == "{\"c64Cycles\":987654,\"queued\":4}");
    CHECK(c == (std::vector<std::string>{ tap({ { 6, 6 } }), tap({ { 7, 1 } }), tap({ { 6, 0 } }), tap({ { 6, 0 } }) }));
    // hold and gap: 20,000 cycles = 2 ticks (1.015 rounded up), 0 = 1 tick (the shortest; 0 would be the base's own 2 and 1), null the default; the
    // largest is 255 ticks; NTSC's 1,022,727 Hz makes 80,000 cycles 4 ticks (3.91)
    CHECK(req(devrpc_type, "session/type", typed("\"A\"", ",\"hold_cycles\":20000,\"gap_cycles\":0"), &c) == "{\"c64Cycles\":987654,\"queued\":1}");
    CHECK(c == std::vector<std::string>{ tap({ { 1, 2 } }, 2, 1) });
    CHECK(req(devrpc_type, "session/type", typed("\"A\"", ",\"hold_cycles\":null,\"gap_cycles\":5024764"), &c) == "{\"c64Cycles\":987654,\"queued\":1}");
    CHECK(c == std::vector<std::string>{ tap({ { 1, 2 } }, 5, 255) });
    g_ntsc = true;
    CHECK(req(devrpc_type, "session/type", typed("\"A\""), &c) == "{\"c64Cycles\":987654,\"queued\":1}" && c == std::vector<std::string>{ tap({ { 1, 2 } }, 4, 4) });
    g_ntsc = false;
    // an empty text types nothing
    CHECK(req(devrpc_type, "session/type", typed("\"\""), &c) == "{\"c64Cycles\":987654,\"queued\":0}" && c.empty());

    // the whole text is checked first: a character without a key, more than 1,024 characters, a bad hold or gap, no text: -32602, nothing typed
    std::string k1024(1024, 'A'), k1025(1025, 'A');
    refusals(devrpc_type, "session/type", {
        { typed("\"AB{\""), "error -32602 session/type: character 3 (U+007B '{') has no key of the C64; nothing was typed" },
        { typed("\"AB\\tC\""), "error -32602 session/type: character 3 (U+0009) has no key of the C64; nothing was typed" },
        { typed("\"x|\""), "error -32602 session/type: character 2 (U+007C '|') has no key of the C64; nothing was typed" },
        { typed("\"\\\\\""), "error -32602 session/type: character 1 (U+005C '\\') has no key of the C64; nothing was typed" },
        { typed("\"A\xc3\xa9\""), "error -32602 session/type: character 2 (U+00E9) has no key of the C64; nothing was typed" },
        { typed("\"A\\u00e9\""), "error -32602 session/type: character 2 (U+00E9) has no key of the C64; nothing was typed" },
        { typed("\"\\ud83d\\ude00A\""), "error -32602 session/type: character 1 (U+01F600) has no key of the C64; nothing was typed" },
        { typed("\"\xf0\x9f\x98\x80\""), "error -32602 session/type: character 1 (U+01F600) has no key of the C64; nothing was typed" },
        { typed("\"A\xff\""), "error -32602 session/type: character 2 (U+FFFD) has no key of the C64; nothing was typed" },
        { typed("\"" + k1025 + "\""), "error -32602 session/type: 1025 characters: at most 1,024 (split the text)" },
        { typed("\"A\"", ",\"hold_cycles\":5024765"), "error -32602 session/type: hold_cycles: at most 5024764 cycles (255 ticks of the base's 20 ms timer)" },
        { typed("\"A\"", ",\"gap_cycles\":\"80000\""), "error -32602 session/type: gap_cycles must be a number of the machine's cycles" },
        { typed("\"A\"", ",\"hold_cycles\":-1"), "error -32602 session/type: hold_cycles must be a number of the machine's cycles" },
        { "{}", "error -32602 session/type: text is needed: the characters to type" },
        { typed("7"), "error -32602 session/type: text is needed: the characters to type" },
    });
    g_tap_room = 127;
    CHECK(req(devrpc_type, "session/type", typed("\"" + k1024 + "\""), &c) == "{\"c64Cycles\":987654,\"queued\":1024}" && c.size() == 127);

    // the base's queue full (keys_tap false): the taps wait and devrpc_poll hands them on as room frees; the answer came when they were kept
    devrpc_holder_gone();                                        // drops the 897 that wait
    g_calls.clear();
    g_tap_room = 3;
    CHECK(req(devrpc_type, "session/type", typed("\"ABCDE\""), &c) == "{\"c64Cycles\":987654,\"queued\":5}");
    CHECK(c == (std::vector<std::string>{ tap({ at("A") }), tap({ at("B") }), tap({ at("C") }) }));
    g_calls.clear();
    devrpc_poll();
    CHECK(g_calls.empty());                                      // no room: nothing
    g_tap_room = 1;
    devrpc_poll();
    CHECK(g_calls == std::vector<std::string>{ tap({ at("D") }) });
    // a RESTORE tap waits behind them, in order
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"RESTORE\"}", &c) == "{\"ok\":true,\"pressed\":[]}" && c.empty());
    g_calls.clear();
    g_tap_room = 127;
    devrpc_poll();
    CHECK(g_calls == (std::vector<std::string>{ tap({ at("E") }), "keys_tap(null,1,0,0)" }));
    g_calls.clear();
    devrpc_poll();
    CHECK(g_calls.empty());
    // 1,024 taps wait at most: a text, or a RESTORE, that does not fit beside the ones waiting is refused (-32015) and types nothing
    g_tap_room = 0;
    CHECK(req(devrpc_type, "session/type", typed("\"" + std::string(1000, 'Q') + "\""), &c) == "{\"c64Cycles\":987654,\"queued\":1000}" && c.empty());
    CHECK(req(devrpc_type, "session/type", typed("\"" + std::string(25, 'Q') + "\""), &c)
          == "error -32015 session/type: 1000 taps of earlier calls wait for room in the base's queue (at most 1,024 wait at once): send it again later" && c.empty());
    CHECK(req(devrpc_type, "session/type", typed("\"" + std::string(24, 'Q') + "\""), &c) == "{\"c64Cycles\":987654,\"queued\":24}" && c.empty());
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"RESTORE\"}", &c)
          == "error -32015 session/key_down: 1024 taps of earlier calls wait for room in the base's queue (at most 1,024 wait at once): send it again later" && c.empty());
    g_tap_room = 2;
    g_calls.clear();
    devrpc_poll();
    CHECK(g_calls.size() == 2);
    // the two handed on make room for two more among the 1,024
    CHECK(req(devrpc_type, "session/type", typed("\"AB\""), &c) == "{\"c64Cycles\":987654,\"queued\":2}" && c.empty());
    // the holder's end drops them and lets go of every key (keys_release_all): nothing is handed on after it
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == std::vector<std::string>{ "keys_release_all()" });
    g_calls.clear();
    g_tap_room = 127;
    devrpc_poll();
    devrpc_holder_gone();
    CHECK(g_calls.empty());                                      // once: nothing of this connection is left to let go of

    // session/key_down and session/key_up: every id of the daemon presses and lets go of its matrix bit; `pressed` is what this connection holds
    for (auto &k : k_ids) {
        std::string a = req(devrpc_key_down, "session/key_down", std::string("{\"key\":\"") + k.id + "\"}", &c);
        CHECK(a == std::string("{\"ok\":true,\"pressed\":[\"") + k.id + "\"]}" && c == std::vector<std::string>{ "keys_press(" + mat({ { k.col, k.row } }) + ")" });
        a = req(devrpc_key_up, "session/key_up", std::string("{\"key\":\"") + k.id + "\"}", &c);
        CHECK(a == "{\"ok\":true,\"pressed\":[]}" && c == std::vector<std::string>{ "keys_release(" + mat({ { k.col, k.row } }) + ")" });
    }
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"L_SHIFT\",\"source\":\"llm\"}", &c) == "{\"ok\":true,\"pressed\":[\"L_SHIFT\"]}");
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"S\"}", &c) == "{\"ok\":true,\"pressed\":[\"L_SHIFT\",\"S\"]}");
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"L_SHIFT\"}", &c) == "{\"ok\":true,\"pressed\":[\"L_SHIFT\",\"S\"]}" && c.size() == 1);
    CHECK(req(devrpc_key_up, "session/key_up", "{\"key\":\"Q\"}", &c) == "{\"ok\":true,\"pressed\":[\"L_SHIFT\",\"S\"]}"
          && c == std::vector<std::string>{ "keys_release(" + mat({ at("Q") }) + ")" });     // not held here: the base's release all the same
    // RESTORE: key_down taps the line once (the base's hold and gap, 0 and 0), key_up does nothing; neither is in `pressed`
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"RESTORE\"}", &c) == "{\"ok\":true,\"pressed\":[\"L_SHIFT\",\"S\"]}"
          && c == std::vector<std::string>{ "keys_tap(null,1,0,0)" });
    CHECK(req(devrpc_key_up, "session/key_up", "{\"key\":\"RESTORE\"}", &c) == "{\"ok\":true,\"pressed\":[\"L_SHIFT\",\"S\"]}" && c.empty());
    // session/release_keys: what this connection holds, in one release
    CHECK(req(devrpc_release_keys, "session/release_keys", "{}", &c) == "{\"ok\":true}" && c == std::vector<std::string>{ "keys_release(" + mat({ LSH, at("S") }) + ")" });
    CHECK(req(devrpc_release_keys, "session/release_keys", "{}", &c) == "{\"ok\":true}" && c.empty());
    CHECK(req(devrpc_key_down, "session/key_down", "{\"key\":\"B\"}", &c) == "{\"ok\":true,\"pressed\":[\"B\"]}");
    refusals(devrpc_key_down, "session/key_down", {
        { "{\"key\":\"FOO\"}", "error -32602 session/key_down: no key \"FOO\": the ids are the TRX64 daemon's (A-Z, 0-9, RETURN, SPACE, L_SHIFT, RUN_STOP, CRSR_DN, RESTORE, ...)" },
        { "{\"key\":\"a\"}", "error -32602 session/key_down: no key \"a\": the ids are the TRX64 daemon's (A-Z, 0-9, RETURN, SPACE, L_SHIFT, RUN_STOP, CRSR_DN, RESTORE, ...)" },
        { "{\"key\":\"RETURN_AND_MORE_THAN_ANY\"}", "error -32602 session/key_down: no key \"(longer than any id)\": the ids are the TRX64 daemon's (A-Z, 0-9, RETURN, SPACE, L_SHIFT, RUN_STOP, CRSR_DN, RESTORE, ...)" },
        { "{}", "error -32602 session/key_down: key is needed: a key id of the TRX64 daemon (A, RETURN, L_SHIFT, RESTORE, ...)" },
        { "{\"key\":\"\"}", "error -32602 session/key_down: key is needed: a key id of the TRX64 daemon (A, RETURN, L_SHIFT, RESTORE, ...)" },
        { "{\"key\":65}", "error -32602 session/key_down: key is needed: a key id of the TRX64 daemon (A, RETURN, L_SHIFT, RESTORE, ...)" },
        { "{\"key\":\"A\",\"at_cycle\":100}", "error -32602 session/key_down: at_cycle is not taken: the device has no cycle-timed input (the key goes when the call comes)" },
    });
    refusals(devrpc_key_up, "session/key_up", {
        { "{\"key\":\"FOO\"}", "error -32602 session/key_up: no key \"FOO\": the ids are the TRX64 daemon's (A-Z, 0-9, RETURN, SPACE, L_SHIFT, RUN_STOP, CRSR_DN, RESTORE, ...)" },
        { "{\"key\":\"A\",\"at_cycle\":100}", "error -32602 session/key_up: at_cycle is not taken: the device has no cycle-timed input (the key goes when the call comes)" },
    });

    // session/joystick_set: the port's five lines exactly (bits 0-4 up, down, left, right, fire); session/joystick_clear lets go of one port or both
    CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":2,\"fire\":true}", &c) == "{\"ok\":true}" && c == std::vector<std::string>{ "joy_set(2,16)" });
    CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":1,\"up\":true,\"left\":true,\"fire\":false,\"down\":null}", &c) == "{\"ok\":true}"
          && c == std::vector<std::string>{ "joy_set(1,5)" });
    CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":2,\"up\":true,\"down\":true,\"left\":true,\"right\":true,\"fire\":true}", &c)
          == "{\"ok\":true}" && c == std::vector<std::string>{ "joy_set(2,31)" });
    CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":2,\"right\":true}", &c) == "{\"ok\":true}" && c == std::vector<std::string>{ "joy_set(2,8)" });
    CHECK(req(devrpc_joystick_set, "session/joystick_set", "{\"port\":1}", &c) == "{\"ok\":true}" && c == std::vector<std::string>{ "joy_set(1,0)" });
    CHECK(req(devrpc_joystick_clear, "session/joystick_clear", "{\"port\":2}", &c) == "{\"ok\":true}" && c == std::vector<std::string>{ "joy_set(2,0)" });
    CHECK(req(devrpc_joystick_clear, "session/joystick_clear", "{}", &c) == "{\"ok\":true}" && c == (std::vector<std::string>{ "joy_set(1,0)", "joy_set(2,0)" }));
    CHECK(req(devrpc_joystick_clear, "session/joystick_clear", "{\"port\":null}", &c) == "{\"ok\":true}" && c.size() == 2);
    refusals(devrpc_joystick_set, "session/joystick_set", {
        { "{\"port\":3,\"fire\":true}", "error -32602 session/joystick_set: port must be 1 or 2" },
        { "{\"port\":0}", "error -32602 session/joystick_set: port must be 1 or 2" },
        { "{\"fire\":true}", "error -32602 session/joystick_set: port must be 1 or 2" },
        { "{\"port\":\"2\"}", "error -32602 session/joystick_set: port must be 1 or 2" },
        { "{\"port\":2,\"up\":1}", "error -32602 session/joystick_set: up must be true or false" },
        { "{\"port\":2,\"fire\":\"yes\"}", "error -32602 session/joystick_set: fire must be true or false" },
        { "{\"port\":2,\"fire\":true,\"at_cycle\":5}", "error -32602 session/joystick_set: at_cycle is not taken: the device has no cycle-timed input (the lines change when the call comes)" },
    });
    refusals(devrpc_joystick_clear, "session/joystick_clear", {
        { "{\"port\":3}", "error -32602 session/joystick_clear: port must be 1 or 2 (none: both)" },
        { "{\"port\":0}", "error -32602 session/joystick_clear: port must be 1 or 2 (none: both)" },
        { "{\"at_cycle\":5}", "error -32602 session/joystick_clear: at_cycle is not taken: the device has no cycle-timed input (the lines change when the call comes)" },
    });

    // the holder's end (D9): keys_release_all when it pressed or queued a key, joy_release_all when it holds a line; nothing else
    devrpc_holder_gone();                                        // B held from above, no line
    CHECK(g_calls == std::vector<std::string>{ "keys_release_all()" });
    req(devrpc_joystick_set, "session/joystick_set", "{\"port\":2,\"down\":true}");
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == std::vector<std::string>{ "joy_release_all()" });
    req(devrpc_joystick_set, "session/joystick_set", "{\"port\":2,\"down\":true}");
    req(devrpc_joystick_clear, "session/joystick_clear", "{\"port\":2}");    // let go of by itself: nothing left
    req(devrpc_type, "session/type", typed("\"A\""));
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == std::vector<std::string>{ "keys_release_all()" });
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls.empty());

    // session/reset lets go after the operation (api.md 4.15.20.1: a reset through the operations lets go of nothing); not when the operation refused
    req(devrpc_key_down, "session/key_down", "{\"key\":\"A\"}");
    req(devrpc_joystick_set, "session/joystick_set", "{\"port\":1,\"fire\":true}");
    g_tap_room = 0;
    req(devrpc_type, "session/type", typed("\"XYZ\""));
    g_op_code = OPE_FAILED;
    g_op_msg = "No program yet";
    CHECK(req(devrpc_reset, "session/reset", "{}", &c) == "error -32013 No program yet" && c == std::vector<std::string>{ "machine.cold_reset()" });
    g_op_code = OPE_OK;
    g_op_msg = "";
    CHECK(req(devrpc_reset, "session/reset", "{\"mode\":\"soft\"}", &c) == "{\"mode\":\"soft\",\"c64Cycles\":987654,\"paused\":false,\"pc\":4660}");
    CHECK(c == (std::vector<std::string>{ "machine.warm_reset()", "keys_release_all()", "joy_release_all()" }));
    CHECK(req(devrpc_key_up, "session/key_up", "{\"key\":\"Z\"}") == "{\"ok\":true,\"pressed\":[]}");      // A is no longer held here
    g_tap_room = 127;
    g_calls.clear();
    devrpc_poll();
    CHECK(g_calls.empty());                                      // the taps that waited went with the reset
    CHECK(req(devrpc_reset, "session/reset", "{}", &c) == "{\"mode\":\"cold\",\"c64Cycles\":987654,\"paused\":false,\"pc\":4660}"
          && c == std::vector<std::string>{ "machine.cold_reset()" });           // nothing of this connection left
    s_api.io = 0;
}

// §3.10: a path a held medium would not be named by (over 190 characters with an extension of 4) is refused before a file is made; 190 is taken
static void held_path(void)
{
    file_tables(true);
    std::string sha = sha_hex("x");
    std::string id = "/Usb0/" + std::string(160, 'f') + "/";             // the folder: id + "c64re", the name "<n>-a.prg"
    g_dirs = { "/Usb0", id.substr(0, id.size() - 1) };
    g_core = id;
    std::string folder = id + "c64re";
    std::string name = "a.prg";
    for (int pad = 0; pad < 40; pad++) {                                  // the first name whose path and an extension of 4 pass 190
        std::string nm = std::string(pad, 'n') + name;
        std::string a = begin(nm, 1, sha);
        if (a.rfind("{\"id\":", 0) == 0) {
            std::string u = field(a, "id");
            size_t len = folder.size() + 1 + u.size() - 1 + 1 + nm.size();   // "<n>-<name>": n is the id without its 'u'
            CHECK(len + 4 <= 190);
            CHECK(req(devrpc_upload_abort, "upload/abort", "{\"id\":\"" + u + "\"}") == "{\"ok\":true}");
            continue;
        }
        CHECK(a == "error -32013 upload/begin: the core folder's path is too long to keep a mounted upload (190 characters with the file's name): " + folder);
        size_t files = 0;
        for (auto &f : g_files) {
            files += f.first.rfind(folder + "/", 0) == 0;
        }
        CHECK(files == 0 && g_held == 0);                                 // nothing made in the folder, nothing held
        CHECK(pad > 0);                                                   // a shorter name was taken first
        g_core = "/Usb0/cores/trx64u/";
        return;
    }
    CHECK(!"no name was refused");
    g_core = "/Usb0/cores/trx64u/";
}

static std::string le32(uint32_t v) { return { (char)v, (char)(v >> 8), (char)(v >> 16), (char)(v >> 24) }; }
static void send_frame_(uint32_t id, uint32_t off, const std::string &d)
{
    std::string f = le32(id) + le32(off) + d;
    devrpc_frame((const uint8_t *)f.data(), (int)f.size());
}
static uint32_t number(const std::string &a, const char *k)
{
    size_t p = a.find(std::string("\"") + k + "\":");
    return p == std::string::npos ? 0xFFFFFFFFu : (uint32_t)strtoul(a.c_str() + p + strlen(k) + 3, 0, 10);
}

// U52: the RAM store and its room, frames up and down, the hash used again, cart_status, the revisions and mount ids, the copies
static void like_the_emulator(void)
{
    std::vector<std::string> c;
    const std::string R = "/C64RE-RAM/c64re";
    file_tables(true);
    g_files.clear();
    g_dirs = { "/Usb0", "/Usb0/cores", "/Usb0/cores/trx64u", F, "/C64RE-RAM" };
    g_media[0] = g_media[1] = "";
    g_state = { { "set.Drive_Bus_ID", "8" }, { "set.Drive", "Enabled" }, { "hw.drive_a", "1541" } };
    g_op_code = OPE_OK;
    std::string crt = "C64 CARTRIDGE   " + std::string(100000, 'c'), sha = sha_hex(crt);
    auto beg = [&](const char *name, size_t size, const char *store) {
        return req(devrpc_upload_begin, "upload/begin", std::string("{\"name\":\"") + name + "\",\"size\":" + std::to_string(size) + ",\"sha256\":\"" + sha + "\",\"store\":" + store + "}");
    };
    CHECK(beg("a.crt", 5, "\"ram\"") == "error -32013 upload/begin: this device has no store \"ram\" (ping's limits.stores)");
    CHECK(beg("a.crt", 5, "\"disk\"") == "error -32602 upload/begin: store must be \"ram\" or \"medium\"");
    g_ram = true;
    CHECK(ping_members().find("\"stores\":[\"ram\",\"medium\"]") != std::string::npos);
    // the room: a cartridge three times, a disk twice, a program once, and 64 KB
    g_ram_free = 3 * 100016 + 65535;
    std::string full = "error -32013 upload/begin: no room in the store \"ram\" (a cartridge counts three times, a disk twice, the mounted ones too): use store \"medium\"";
    CHECK(beg("a.crt", crt.size(), "\"ram\"") == full && g_held == 0);
    CHECK(beg("a.d64", 174848, "\"ram\"") == full);
    g_ram_free++;

    // frames: in order into the RAM folder, progress every 32 KB and at the end
    std::string a = beg("a.crt", crt.size(), "\"ram\"");
    uint32_t n = number(a, "frame_id");
    std::string id = field(a, "id");
    CHECK(id == "u" + std::to_string(n));
    g_notes.clear();
    send_frame_(n + 1, 0, "other");                               // another number, too short: dropped
    devrpc_frame((const uint8_t *)"abc", 3);
    for (size_t o = 0; o < crt.size(); o += DEVRPC_MAX_FRAME) {
        send_frame_(n, (uint32_t)o, crt.substr(o, DEVRPC_MAX_FRAME));
    }
    std::string note = "upload/progress {\"id\":\"" + id + "\",\"received\":";
    CHECK(g_notes == (std::vector<std::string>{ note + "32768}", note + "65536}", note + "98304}", note + "100016}" }));
    CHECK(devrpc_poll() == 1);                                    // bytes just moved: again at once
    g_ms += 20;
    CHECK(devrpc_poll() == 0);
    a = end_(id);
    std::string path = R + "/" + std::to_string(n) + "-a.crt";
    CHECK(field(a, "path") == path && field(a, "sha256") == sha && g_files[path] == crt && g_held == 0);

    // media/mount uses that hash: the file is not read past its first piece; the second mount hashes it again
    g_fail_read_from = 16;
    CHECK(field(req(devrpc_media_mount, "media/mount", "{\"path\":\"" + path + "\"}"), "sha256") == sha);
    CHECK(req(devrpc_media_mount, "media/mount", "{\"path\":\"" + path + "\"}").find("error -32013") == 0);
    g_fail_read_from = UINT64_MAX;

    // a frame that does not fit ends the upload: one notification, the file gone, upload/end answers the reason, later frames dropped
    g_ram_free = 16u << 20;
    struct { uint32_t off; size_t len; bool fail; const char *why; } bad[] = {
        { 5, 10, false, "a frame's offset is not the next byte" }, { 0, 16385, false, "a frame has at most 16384 bytes of the file (ping's limits.max_frame)" },
        { 0, 2001, false, "a frame goes past the size upload/begin gave" }, { 0, 10, true, "the write failed (the store may be full)" },
    };
    for (auto &b : bad) {
        a = beg("b.prg", 2000, "\"medium\"");
        n = number(a, "frame_id");
        id = field(a, "id");
        g_notes.clear();
        g_fail_write = b.fail;
        send_frame_(n, b.off, std::string(b.len, 'x'));
        g_fail_write = false;
        send_frame_(n, 0, "later");
        CHECK(g_notes == std::vector<std::string>{ "upload/failed {\"id\":\"" + id + "\",\"offset\":0,\"reason\":\"" + b.why + "\"}" });
        CHECK(end_(id) == std::string("error -32013 upload/end: ") + b.why && end_(id + "0") == "error -32602 upload/end: no upload is open");
        CHECK(!g_files.count(F + "/" + std::to_string(n) + "-b.prg") && g_held == 0);
    }

    // session/cart_status
    CHECK(req(devrpc_cart_status, "session/cart_status", "{}") == "null");
    path = R + "/3-Game.crt";
    g_files[path] = crt;
    g_dirs.insert(R);
    g_media[0] = path;
    g_crt = 32;
    g_cart_changes++;
    g_ms += 5000;
    devrpc_poll();
    a = req(devrpc_cart_status, "session/cart_status", "{}");
    uint32_t mid = number(a, "mount_id");
    CHECK(a == "{\"type\":\"easyflash\",\"bank\":5,\"activity\":\"idle\",\"booted\":false,\"sourceName\":\"Game.crt\",\"revision\":0,\"mount_id\":" + std::to_string(mid)
                   + ",\"path\":\"" + path + "\"}" && mid > 5000);
    g_exrom = 0;
    CHECK(field(req(devrpc_cart_status, "session/cart_status", "{}"), "activity") == "read");
    g_wr = (uint16_t)(g_wr + 65535);                              // the counter wraps
    a = req(devrpc_cart_status, "session/cart_status", "{}");
    CHECK(field(a, "activity") == "write" && number(a, "revision") == 65535 && number(a, "mount_id") == mid);
    g_ms += 1200;
    CHECK(field(req(devrpc_cart_status, "session/cart_status", "{}"), "activity") == "read");
    g_exrom = 1;
    g_crt = 0;
    CHECK(field(req(devrpc_cart_status, "session/cart_status", "{}"), "type") == "normal_8k");
    g_crt = 32;

    // download/begin of the mounted cartridge: a copy of its memory, sent as frames without being asked; the copy goes at the end, the medium stays
    g_cart_now = "C64 CARTRIDGE   saved" + std::string(20000, 's');
    a = req(devrpc_download_begin, "download/begin", "{\"path\":\"" + path + "\",\"frames\":true}");
    CHECK(number(a, "revision") == 65535 && number(a, "mount_id") == mid && number(a, "size") == g_cart_now.size());
    size_t files = g_files.size();
    g_frames.clear();
    CHECK(devrpc_poll() == 1 && g_frames.size() == 1);            // one a pass
    devrpc_poll();
    CHECK(devrpc_poll() == 0 && g_frames.size() == 3);
    devrpc_poll();
    CHECK(g_frames.size() == 3);
    std::string got;
    for (auto &f : g_frames) {
        CHECK(f.substr(0, 8) == le32(number(a, "frame_id")) + le32((uint32_t)got.size()));
        got += f.substr(8);
    }
    CHECK(got == g_cart_now);
    a = req(devrpc_download_end, "download/end", "{\"id\":\"" + field(a, "id") + "\"}");
    CHECK(field(a, "sha256") == sha_hex(g_cart_now) && a.find("\"complete\":true") != std::string::npos && g_files.size() == files - 1 && g_files.count(path) && g_held == 0);
    // a read that fails under way: one notification, the download ended
    a = req(devrpc_download_begin, "download/begin", "{\"path\":\"" + path + "\",\"frames\":true}");
    g_fail_read_from = 0;
    g_notes.clear();
    devrpc_poll();
    g_fail_read_from = UINT64_MAX;
    CHECK(g_notes == std::vector<std::string>{ "download/failed {\"id\":\"" + field(a, "id") + "\",\"offset\":0,\"reason\":\"the read failed\"}" } && g_held == 0);
    CHECK(g_files.size() == files - 1);

    // media/unmount: no copy possible (the game writes all the time, the medium is full): refused, the medium stays; discard: without one
    g_wr_during_save = true;
    refusals(devrpc_media_unmount, "media/unmount", {
        { "{\"role\":\"cartridge\"}", "error -32013 media/unmount: the changed medium could not be copied: the game is writing" } });
    g_wr_during_save = false;
    g_fail_write = true;
    refusals(devrpc_media_unmount, "media/unmount", {
        { "{\"role\":\"cartridge\"}", "error -32013 media/unmount: the changed medium could not be copied: medium full" } });
    g_fail_write = false;
    CHECK(g_files.size() == files - 1);
    a = req(devrpc_media_unmount, "media/unmount", "{\"role\":\"cartridge\",\"discard\":true}", &c);
    CHECK(a.find("\"path\":null,\"revision\":65539,") != std::string::npos && c == std::vector<std::string>{ "c64.remove_cart()" });
    // with a copy: its path and revision; it stays for the download; without room in RAM it lies on the medium
    a = req(devrpc_media_unmount, "media/unmount", "{\"role\":\"cartridge\"}", &c);
    CHECK(field(a, "path").find(R + "/") == 0 && g_files[field(a, "path")] == g_cart_now && number(a, "mount_id") == mid && c.size() == 1);
    g_ram_free = 65536;
    a = req(devrpc_media_unmount, "media/unmount", "{\"role\":\"cartridge\"}", &c);
    CHECK(field(a, "path").find(F + "/") == 0 && g_files[field(a, "path")] == g_cart_now);
    g_ram_free = 16u << 20;
    // the next upload into RAM cleans both folders, the mounted file stays
    std::string left = field(a, "path");
    id = field(beg("c.prg", 1, "\"ram\""), "id");
    CHECK(!g_files.count(left) && g_files.count(path));
    req(devrpc_upload_abort, "upload/abort", "{\"id\":\"" + id + "\"}");

    // the same file mounted again: another id, the revision from 0
    g_cart_changes++;
    a = req(devrpc_cart_status, "session/cart_status", "{}");
    CHECK(number(a, "mount_id") != mid && number(a, "revision") == 0);
    g_media[0] = "";
    g_crt = -1;
    g_cart_changes++;

    // the disk: the file's time and the drive's pending write count; the time counts once more after its step of 2 s
    path = F + "/9-disk.d64";
    g_files[path] = std::string(174848, 'd');
    g_media[1] = path;
    g_state["drive.drive_a.image"] = "9-disk.d64";
    g_state["drive.drive_a.path"] = path;
    auto rev = [&]() { return number(req(devrpc_drive_status, "session/drive_status", "{}"), "revision"); };
    CHECK(rev() == 0);
    g_file_time = 78;
    CHECK(rev() == 1 && rev() == 1);
    g_ms += 2500;
    CHECK(rev() == 2 && rev() == 2);
    g_disk_pend = true;
    devrpc_poll();
    CHECK(rev() == 2);
    g_disk_pend = false;
    devrpc_poll();
    CHECK(rev() == 3);
    g_flush_fails = true;
    refusals(devrpc_media_unmount, "media/unmount", {
        { "{}", "error -32013 media/unmount: the changed medium could not be copied: The drive is still writing the disk." } });
    g_flush_fails = false;
    a = req(devrpc_media_unmount, "media/unmount", "{}", &c);
    CHECK(g_files[field(a, "path")] == g_files[path] && field(a, "path") != path && number(a, "revision") == 3 && c == std::vector<std::string>{ "drive.eject(slot=\"drive_a\")" });
    // the holder's end in the middle of a download of a mounted disk: the copy goes
    files = g_files.size();
    req(devrpc_download_begin, "download/begin", "{\"path\":\"" + path + "\"}");
    CHECK(g_files.size() == files + 1);
    devrpc_holder_gone();
    CHECK(g_files.size() == files && g_held == 0);
    g_media[1] = "";
    g_ram = false;
    g_state.clear();
    tables(true, true);
}

int main(void)
{
    tables(true, true);
    CHECK(ping_members() == "{\"backend\":\"c64u\",\"device\":{\"product\":\"C64 Ultimate\",\"core\":\"TRX64U\",\"core_version\":\"" TEST_CORE_VERSION "\","
                            "\"firmware_version\":\"3.14.1\",\"firmware_git\":\"abc1234\",\"video\":{\"model\":\"c64-pal\"}},"
                            "\"limits\":{\"max_upload\":8454144,\"max_chunk\":11904,\"max_frame\":16384,\"stores\":[\"medium\"],\"stream_to_caller\":true}}");

    // what the base does not tell is null: no ops table, a base before 3.3 (no app_version, app_git), a state that answers null
    tables(false, false);
    CHECK(ping_members() == "{\"backend\":\"c64u\",\"device\":{\"product\":null,\"core\":\"TRX64U\",\"core_version\":\"" TEST_CORE_VERSION "\","
                            "\"firmware_version\":null,\"firmware_git\":null,\"video\":{\"model\":\"c64-pal\"}},"
                            "\"limits\":{\"max_upload\":8454144,\"max_chunk\":11904,\"max_frame\":16384,\"stores\":[\"medium\"],\"stream_to_caller\":true}}");
    tables(true, true);
    g_board = 0;
    CHECK(ping_members().find("\"product\":null,") != std::string::npos);

    // a name the base gives is a JSON string whatever it holds
    g_board = "C64 \"U\"\\";
    CHECK(ping_members().find("\"product\":\"C64 \\\"U\\\"\\\\\",") != std::string::npos);

    // the limits: 8 MiB + 64 KiB; the chunk's base64 and 512 bytes of envelope fill the 16 KB message buffer
    CHECK(DEVRPC_MAX_UPLOAD == 8u * 1024 * 1024 + 64 * 1024);
    CHECK((DEVRPC_MAX_CHUNK + 2) / 3 * 4 + 512 == 16 * 1024);

    streams();
    uploads();
    downloads();
    media();
    machine();
    held_path();
    input();
    like_the_emulator();

    printf("test_devrpc: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
