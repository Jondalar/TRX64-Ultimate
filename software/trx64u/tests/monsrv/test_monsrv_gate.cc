// U24 T2: the confirmation gate of the monitor's socket (monsrv.cc gate_refused) with the upgrade's t=<token>. monsrv.cc and trxmon's ws.c, mlib.c,
// mjson.c are compiled on the host as the library has them; the base's tables are fakes (net, mem, ops), and rpc_request records what got through.
#include "libapi.h"
#include "../../monitor/monsrv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fails++; } } while (0)

static const char GOOD[] = "0123456789abcdef0123456789abcdef";      // a token as the UI service makes one (32 lower case hex)

// ---- the base's tables -------------------------------------------------------------------------------------------------------------------------
static bool g_gated;
static int g_token_calls;
static std::string g_in;                 // what the connection has still to read
static std::string g_out;                // what the server sent on it
static bool g_pending, g_closed_by_peer;
static int g_next_h = 10, g_conn = -1;

static int f_listen(uint16_t, int) { return 1; }
static int f_accept(int)
{
    if (!g_pending) {
        return -5;
    }
    g_pending = false;
    g_conn = g_next_h++;
    return g_conn;
}
static int f_recv(int h, void *buf, int len)
{
    if (h != g_conn) {
        return -5;
    }
    if (g_in.empty()) {
        return g_closed_by_peer ? 0 : -5;
    }
    int n = (int)g_in.size() < len ? (int)g_in.size() : len;
    memcpy(buf, g_in.data(), (size_t)n);
    g_in.erase(0, (size_t)n);
    return n;
}
static int f_send(int h, const void *buf, int len)
{
    if (h == g_conn) {
        g_out.append((const char *)buf, (size_t)len);
    }
    return len;
}
static int f_close(int h)
{
    if (h == g_conn) {
        g_conn = -1;
    }
    return 0;
}
static int f_peer(int, char *buf, int len) { snprintf(buf, (size_t)len, "192.0.2.2"); return 0; }
static void f_announce(uint16_t) { }
static bool f_token_ok(const char *t) { g_token_calls++; return !strcmp(t, GOOD); }
static void *f_malloc(uint32_t n) { return malloc(n); }
static void f_free(void *p) { free(p); }
static const char *f_state(const char *name, uint32_t *) { return !strcmp(name, "net.gated") ? (g_gated ? "1" : "0") : 0; }

static SvcNet s_net;
static SvcMem s_mem;
static SvcOps s_ops;
static LibApi s_api;
const LibApi *g_mon_api = &s_api;

// ---- what monsrv.cc calls besides the tables -------------------------------------------------------------------------------------------------
static std::vector<std::string> g_rpc;
static uint32_t g_ms;
bool mon_claim(void) { return true; }
void monlib_log(const char *) { }
extern "C" {
uint32_t plat_ms(void) { return g_ms; }
void rpc_request(int, const char *text, int len) { g_rpc.push_back(std::string(text, (size_t)len)); }
void rpc_client_gone(int) { }
}

// ---- a client ---------------------------------------------------------------------------------------------------------------------------------
static std::string upgrade(const char *target)
{
    return std::string("GET ") + target + " HTTP/1.1\r\nHost: board\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
           "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
}
static std::string frame(const std::string &text)                   // a masked text frame, as a client must send it
{
    std::string f;
    f += (char)0x81;
    if (text.size() < 126) {
        f += (char)(0x80 | text.size());
    } else {
        f += (char)(0x80 | 126);
        f += (char)(text.size() >> 8);
        f += (char)(text.size() & 0xFF);
    }
    const unsigned char m[4] = { 0x12, 0x34, 0x56, 0x78 };
    f.append((const char *)m, 4);
    for (size_t i = 0; i < text.size(); i++) {
        f += (char)(text[i] ^ m[i % 4]);
    }
    return f;
}
static std::string call(const char *method) { return frame(std::string("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"") + method + "\",\"params\":{}}"); }
static void polls(int n) { for (int i = 0; i < n; i++) { g_ms += 10; monsrv_poll(); } }

// A new connection: upgrade with `target`, then each method as one request. Returns what got through to rpc_request.
static std::vector<std::string> session(const char *target, std::vector<const char *> methods)
{
    g_rpc.clear();
    g_out.clear();
    g_closed_by_peer = false;
    g_pending = true;
    polls(1);                                                       // accepted
    g_in = upgrade(target);
    polls(1);                                                       // upgraded
    for (const char *m : methods) {
        g_in += call(m);
        polls(1);
    }
    return g_rpc;
}
static void hang_up(void)
{
    g_closed_by_peer = true;
    polls(2);                                                       // the server reads 0 and drops the holder
    CHECK(!monsrv_has_client());
}
static bool refused(void) { return g_out.find("-32001") != std::string::npos; }

static void tables(bool with_token_ok)
{
    memset(&s_net, 0, sizeof(s_net));
    s_net.size = with_token_ok ? sizeof(SvcNet) : (uint32_t)offsetof(SvcNet, token_ok);   // a base before 4.1 has the table without token_ok
    s_net.listen = f_listen;
    s_net.accept = f_accept;
    s_net.recv = f_recv;
    s_net.send = f_send;
    s_net.close = f_close;
    s_net.peer = f_peer;
    s_net.announce = f_announce;
    s_net.token_ok = with_token_ok ? f_token_ok : 0;
    s_mem.size = sizeof(s_mem);
    s_mem.malloc = f_malloc;
    s_mem.free = f_free;
    s_ops.size = sizeof(s_ops);
    s_ops.state = f_state;
    memset(&s_api, 0, sizeof(s_api));
    s_api.struct_size = sizeof(s_api);
    s_api.mem = &s_mem;
    s_api.ops = &s_ops;
    s_api.net = &s_net;
}

int main(void)
{
    tables(true);
    monsrv_start();
    CHECK(monsrv_listening());
    std::string q = std::string("/?av=0&t=") + GOOD;
    std::string q_first = std::string("/?t=") + GOOD + "&av=0";
    std::string q_long = std::string("/?av=0&t=") + GOOD + GOOD;

    // gated, the right token: the gated methods go through, the token is asked once for the connection
    g_gated = true;
    g_token_calls = 0;
    std::vector<std::string> r = session(q.c_str(), { "monitor/exec", "checkpoint/restore", "memory/read" });
    CHECK(r.size() == 3); CHECK(!refused()); CHECK(g_token_calls == 1);
    CHECK(r.size() == 3 && r[0].find("monitor/exec") != std::string::npos);
    hang_up();

    // t= before av=: the same
    g_token_calls = 0;
    r = session(q_first.c_str(), { "media/mount" });
    CHECK(r.size() == 1); CHECK(!refused()); CHECK(g_token_calls == 1);
    hang_up();

    // gated, no token: refused with the reason naming t=; an ungated method still goes through; nobody asked about a token
    g_token_calls = 0;
    r = session("/?av=0", { "monitor/exec", "memory/read" });
    CHECK(r.size() == 1 && r[0].find("memory/read") != std::string::npos);
    CHECK(refused()); CHECK(g_out.find("t=<token>") != std::string::npos); CHECK(g_token_calls == 0);
    hang_up();

    // the next connection without a token after one with it: refused (the answer belongs to the connection)
    r = session(q.c_str(), { "monitor/exec" });
    CHECK(r.size() == 1);
    hang_up();
    r = session("/", { "snapshot/undump" });
    CHECK(r.empty()); CHECK(refused());
    hang_up();

    // a wrong token: refused, asked once
    g_token_calls = 0;
    r = session("/?av=0&t=00000000000000000000000000000000", { "monitor/exec", "transport/goto" });
    CHECK(r.empty()); CHECK(refused()); CHECK(g_token_calls == 1);
    hang_up();

    // a value longer than a token, an empty one, a name that only ends in t: refused, the base not asked
    g_token_calls = 0;
    r = session(q_long.c_str(), { "monitor/exec" });
    CHECK(r.empty()); CHECK(refused());
    hang_up();
    r = session("/?t=&av=0", { "monitor/exec" });
    CHECK(r.empty()); CHECK(refused());
    hang_up();
    r = session((std::string("/?at=") + GOOD).c_str(), { "monitor/exec" });
    CHECK(r.empty()); CHECK(refused());
    hang_up();
    CHECK(g_token_calls == 0);

    // not gated: everything goes through without a token, as before
    g_gated = false;
    r = session("/?av=0", { "monitor/exec", "sandbox/start" });
    CHECK(r.size() == 2); CHECK(!refused());
    hang_up();
    monsrv_stop();

    // a base without token_ok (its SvcNet ends before it): a token cannot be checked, the gate stays shut
    tables(false);
    g_gated = true;
    monsrv_start();
    g_token_calls = 0;
    r = session(q.c_str(), { "monitor/exec" });
    CHECK(r.empty()); CHECK(refused()); CHECK(g_token_calls == 0);
    hang_up();
    monsrv_stop();

    printf("test_monsrv_gate: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
