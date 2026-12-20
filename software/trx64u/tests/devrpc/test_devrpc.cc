// U46 P2: devrpc.cc on the host against fake tables of the base (sys, ops), with trxmon's mjson.c and mlib.c as the library has them and a fake
// rpc_identity (trxmon_rpc.c's, which the emulator run checks). run.sh writes the corever.h pack_cor.sh would, with the version TEST_CORE_VERSION.
#include "libapi.h"
#include "../../monitor/devrpc.h"
#include <stdio.h>
#include <string.h>
#include <string>

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fails++; } } while (0)

// ---- the base's tables -------------------------------------------------------------------------------------------------------------------------
static const char *g_board = "C64 Ultimate";
static const char *f_core_name(void) { return "TRX64U"; }
static const char *f_app_version(void) { return "3.14.1"; }
static const char *f_app_git(void) { return "abc1234"; }
static const char *f_state(const char *name, uint32_t *) { return !strcmp(name, "diag.board") ? g_board : 0; }

static SvcSys s_sys;
static SvcOps s_ops;
static LibApi s_api;
const LibApi *g_mon_api = &s_api;

extern "C" void rpc_identity(jw_t *w) { jw_kstr(w, "model", "c64-pal"); }

static void tables(bool appended, bool with_ops)
{
    memset(&s_sys, 0, sizeof(s_sys));
    s_sys.size = appended ? sizeof(SvcSys) : (uint32_t)offsetof(SvcSys, ms_timer);   // a base before 3.3 has SvcSys without its appended members
    s_sys.core_name = f_core_name;
    s_sys.app_version = appended ? f_app_version : 0;
    s_sys.app_git = appended ? f_app_git : 0;
    s_ops.size = sizeof(s_ops);
    s_ops.state = f_state;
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

int main(void)
{
    tables(true, true);
    CHECK(ping_members() == "{\"backend\":\"c64u\",\"device\":{\"product\":\"C64 Ultimate\",\"core\":\"TRX64U\",\"core_version\":\"" TEST_CORE_VERSION "\","
                            "\"firmware_version\":\"3.14.1\",\"firmware_git\":\"abc1234\",\"video\":{\"model\":\"c64-pal\"}},"
                            "\"limits\":{\"max_upload\":8454144,\"max_chunk\":11904}}");

    // what the base does not tell is null: no ops table, a base before 3.3 (no app_version, app_git), a state that answers null
    tables(false, false);
    CHECK(ping_members() == "{\"backend\":\"c64u\",\"device\":{\"product\":null,\"core\":\"TRX64U\",\"core_version\":\"" TEST_CORE_VERSION "\","
                            "\"firmware_version\":null,\"firmware_git\":null,\"video\":{\"model\":\"c64-pal\"}},"
                            "\"limits\":{\"max_upload\":8454144,\"max_chunk\":11904}}");
    tables(true, true);
    g_board = 0;
    CHECK(ping_members().find("\"product\":null,") != std::string::npos);

    // a name the base gives is a JSON string whatever it holds
    g_board = "C64 \"U\"\\";
    CHECK(ping_members().find("\"product\":\"C64 \\\"U\\\"\\\\\",") != std::string::npos);

    // the limits: 8 MiB + 64 KiB; the chunk's base64 and 512 bytes of envelope fill the 16 KB message buffer
    CHECK(DEVRPC_MAX_UPLOAD == 8u * 1024 * 1024 + 64 * 1024);
    CHECK((DEVRPC_MAX_CHUNK + 2) / 3 * 4 + 512 == 16 * 1024);

    devrpc_holder_gone();                                           // the holder's end: nothing to let go yet (P3, P4, P7)

    printf("test_devrpc: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
