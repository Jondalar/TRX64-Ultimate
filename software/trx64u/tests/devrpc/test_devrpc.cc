// U46 P2, P3: devrpc.cc on the host against fake tables of the base (sys, ops with a recording call), with trxmon's mjson.c and mlib.c as the library
// has them and fakes of what trxmon_rpc.c gives it (rpc_identity, the answer: rpc_result, rpc_result_end, rpc_error; the emulator run checks those) and
// of lib_monitor.cc's monlib_log. run.sh writes the corever.h pack_cor.sh would, with the version TEST_CORE_VERSION.
#include "libapi.h"
#include "../../monitor/devrpc.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fails++; } } while (0)

// ---- the base's tables -------------------------------------------------------------------------------------------------------------------------
static const char *g_board = "C64 Ultimate";
static const char *f_core_name(void) { return "TRX64U"; }
static const char *f_app_version(void) { return "3.14.1"; }
static const char *f_app_git(void) { return "abc1234"; }
static const char *f_state(const char *name, uint32_t *) { return !strcmp(name, "diag.board") ? g_board : 0; }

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
    return g_op_code;
}

static SvcSys s_sys;
static SvcOps s_ops;
static LibApi s_api;
const LibApi *g_mon_api = &s_api;

extern "C" void rpc_identity(jw_t *w) { jw_kstr(w, "model", "c64-pal"); }

// The answer, as trxmon_rpc.c would send it: the result's value, or the error as "error <code> <message>"
static std::string g_answer;
static char s_res[4096];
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

// U46 P3, §3.7: stream/start and stream/stop, the base's operations they call and with what, the refusals, the holder's end (D9)
static void streams(void)
{
    std::vector<std::string> c;
    tables(true, true);
    g_op_code = OPE_OK;
    g_op_msg = "Streaming to 192.0.2.7:5000";
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"192.0.2.7\",\"port\":5000,\"session_id\":\"x\"}", &c)
          == "{\"kind\":\"video\",\"dest\":\"192.0.2.7:5000\",\"message\":\"Streaming to 192.0.2.7:5000\"}");
    CHECK(c == std::vector<std::string>{ "stream.start_to(id=0,dest=\"192.0.2.7:5000\",stop_after=0)" });
    // audio is stream 1; without a port its default 11000 + id; a host name is the operation's to resolve
    g_op_msg = "Streaming to pc.example:11001";
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"audio\",\"ip\":\"pc.example\"}", &c)
          == "{\"kind\":\"audio\",\"dest\":\"pc.example:11001\",\"message\":\"Streaming to pc.example:11001\"}");
    CHECK(c == std::vector<std::string>{ "stream.start_to(id=1,dest=\"pc.example:11001\",stop_after=0)" });
    // the holder's end stops both (D9), once
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"192.0.2.7\"}");
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == (std::vector<std::string>{ "stream.stop(id=0)", "stream.stop(id=1)" }));
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls.empty());

    // stream/stop: the operation, the answer; a stream stopped by the holder is not stopped again at its end
    g_op_msg = "Streaming to 192.0.2.7:11000";
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"192.0.2.7\"}");
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"audio\",\"ip\":\"192.0.2.7\"}");
    g_op_msg = "Stream stopped";
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"audio\"}", &c) == "{\"kind\":\"audio\",\"stopped\":true}");
    CHECK(c == std::vector<std::string>{ "stream.stop(id=1)" });
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls == std::vector<std::string>{ "stream.stop(id=0)" });
    // a stop the holder did not start is still the operation's (it stops a stream the menu started, as the base's REST does)
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"video\"}", &c) == "{\"kind\":\"video\",\"stopped\":true}");
    CHECK(c == std::vector<std::string>{ "stream.stop(id=0)" });

    // refusals before the operation: -32602, no call
    struct { const char *params, *msg; } bad[] = {
        { "{\"ip\":\"192.0.2.7\"}", "stream/start: kind must be \"video\" or \"audio\"" },
        { "{\"kind\":\"debug\",\"ip\":\"192.0.2.7\"}", "stream/start: kind must be \"video\" or \"audio\"" },
        { "{\"kind\":1,\"ip\":\"192.0.2.7\"}", "stream/start: kind must be \"video\" or \"audio\"" },
        { "{\"kind\":\"video\"}", "stream/start: ip is needed: the address the stream goes to (without it the base streams to the host its setting names)" },
        { "{\"kind\":\"video\",\"ip\":\"\"}", "stream/start: ip is needed: the address the stream goes to (without it the base streams to the host its setting names)" },
        { "{\"kind\":\"video\",\"ip\":7}", "stream/start: ip is needed: the address the stream goes to (without it the base streams to the host its setting names)" },
        { "{\"kind\":\"video\",\"ip\":\"192.0.2.7:5000\"}", "stream/start: ip must be an address or a host name (A-Za-z0-9 . -), its port is `port`" },
        { "{\"kind\":\"video\",\"ip\":\"a b\"}", "stream/start: ip must be an address or a host name (A-Za-z0-9 . -), its port is `port`" },
        { "{\"kind\":\"video\",\"ip\":\"192.0.2.7\",\"port\":0}", "stream/start: port must be a number 1-65535" },
        { "{\"kind\":\"video\",\"ip\":\"192.0.2.7\",\"port\":65536}", "stream/start: port must be a number 1-65535" },
        { "{\"kind\":\"video\",\"ip\":\"192.0.2.7\",\"port\":\"5000\"}", "stream/start: port must be a number 1-65535" },
        { "{\"kind\":\"video\",\"ip\":\"192.0.2.7\",\"port\":-1}", "stream/start: port must be a number 1-65535" },
        // 31 characters and ":11000" are 37, one more than the operation's dest takes; a name longer than the buffer as well
        { "{\"kind\":\"video\",\"ip\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}", "stream/start: ip:port is longer than the 36 characters the base's stream.start_to takes" },
        { "{\"kind\":\"video\",\"ip\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}", "stream/start: ip:port is longer than the 36 characters the base's stream.start_to takes" },
    };
    for (auto &b : bad) {
        std::string a = req(devrpc_stream_start, "stream/start", b.params, &c);
        CHECK(a == std::string("error -32602 ") + b.msg && c.empty());
        if (a != std::string("error -32602 ") + b.msg) {
            printf("  %s -> %s\n", b.params, a.c_str());
        }
    }
    // 30 characters and ":11000" are 36: taken
    g_op_msg = "ok";
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}", &c).find("\"dest\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa:11000\"")
          != std::string::npos);
    CHECK(c.size() == 1);
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"debug\"}", &c) == "error -32602 stream/stop: kind must be \"video\" or \"audio\"" && c.empty());
    CHECK(req(devrpc_stream_stop, "stream/stop", "null", &c) == "error -32602 stream/stop: kind must be \"video\" or \"audio\"" && c.empty());
    devrpc_holder_gone();

    // the operation's refusal: -32013 with its message, and nothing for the holder's end to stop
    g_op_code = OPE_FAILED;
    g_op_msg = "No valid IP address yet";
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"192.0.2.7\"}", &c) == "error -32013 No valid IP address yet" && c.size() == 1);
    g_op_msg = "";
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"audio\",\"ip\":\"192.0.2.7\"}") == "error -32013 stream.start_to refused it (OpErr -7)");
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls.empty());
    g_op_msg = "the registry is busy";
    CHECK(req(devrpc_stream_stop, "stream/stop", "{\"kind\":\"video\"}") == "error -32013 the registry is busy");
    // a stop that fails at the holder's end is said in the log
    g_op_code = OPE_OK;
    req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"192.0.2.7\"}");
    g_op_code = OPE_FAILED;
    g_log.clear();
    devrpc_holder_gone();
    CHECK(g_log == std::vector<std::string>{ "the RPC holder is gone; its video stream did not stop: the registry is busy" });
    g_op_code = OPE_OK;
    g_calls.clear();
    devrpc_holder_gone();
    CHECK(g_calls.empty());
    // a base without the operations table
    tables(true, false);
    CHECK(req(devrpc_stream_start, "stream/start", "{\"kind\":\"video\",\"ip\":\"192.0.2.7\"}") == "error -32013 this base has no operations table");
    tables(true, true);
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

    streams();

    printf("test_devrpc: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
