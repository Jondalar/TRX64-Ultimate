// U24 T2, U46 P1, P2, P1b: the monitor socket's handshake and gate (monsrv.cc): the upgrade's t=<token> and client=<name>, the token refusals at the
// handshake (RPC_TOKEN_MISSING, RPC_TOKEN_REFUSED, close 1008, the board not held), a holder without the token closed when the gate comes on
// (RPC_TOKEN_NEEDED, close 1008, D8 since P1b), the busy refusal naming the holder (RPC_BUSY_CODE, close 1013), a holder that leaves in the pass a new
// connection comes in (the new one gets the board, P1b), the holder's end calling devrpc.cc (D9). monsrv.cc and trxmon's ws.c, mlib.c, mjson.c are compiled on the host as the library has them;
// the base's tables are fakes (net with several connections, mem, ops), rpc_request records what got through, devrpc_holder_gone counts its calls.
#include "libapi.h"
#include "../../monitor/monsrv.h"
extern "C" {
#include "../../trxmon/rpc.h"
#include "../../trxmon/mjson.h"
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fails++; } } while (0)

static const char GOOD[] = "0123456789abcdef0123456789abcdef";      // a token as the UI service makes one (32 lower case hex)

// ---- the base's tables -------------------------------------------------------------------------------------------------------------------------
struct Conn {
    std::string in;                      // what the connection has still to read
    std::string out;                     // what the server sent on it
    bool peer_closed = false, open = true;
};
static std::map<int, Conn> g_c;
static std::vector<int> g_pending;       // connections the next accepts give
static int g_next_h = 10;
static bool g_gated;
static int g_token_calls;

static int f_listen(uint16_t, int) { return 1; }
static int f_accept(int)
{
    if (g_pending.empty()) {
        return -5;
    }
    int h = g_pending.front();
    g_pending.erase(g_pending.begin());
    return h;
}
static int f_recv(int h, void *buf, int len)
{
    auto it = g_c.find(h);
    if (it == g_c.end() || !it->second.open) {
        return -2;
    }
    Conn &c = it->second;
    if (c.in.empty()) {
        return c.peer_closed ? 0 : -5;
    }
    int n = (int)c.in.size() < len ? (int)c.in.size() : len;
    memcpy(buf, c.in.data(), (size_t)n);
    c.in.erase(0, (size_t)n);
    return n;
}
static int f_send(int h, const void *buf, int len)
{
    auto it = g_c.find(h);
    if (it != g_c.end() && it->second.open) {
        it->second.out.append((const char *)buf, (size_t)len);
    }
    return len;
}
static int f_close(int h)
{
    auto it = g_c.find(h);
    if (it != g_c.end()) {
        it->second.open = false;
    }
    return 0;
}
static int f_peer(int, char *buf, int len) { snprintf(buf, (size_t)len, "192.0.2.2:49152"); return 0; }
static void f_announce(uint16_t) { }
static bool f_token_ok(const char *t) { g_token_calls++; return !strcmp(t, GOOD); }
static void *f_malloc(uint32_t n) { return malloc(n); }
static void f_free(void *p) { free(p); }
static const char *f_state(const char *name, uint32_t *) { return !strcmp(name, "net.gated") ? (g_gated ? "yes" : 0) : 0; }

static SvcNet s_net;
static SvcMem s_mem;
static SvcOps s_ops;
static LibApi s_api;
const LibApi *g_mon_api = &s_api;

// ---- what monsrv.cc calls besides the tables -------------------------------------------------------------------------------------------------
static std::vector<std::string> g_rpc;
static uint32_t g_ms;
static uint32_t g_rpc_ms;                                       // how long a request runs
bool mon_claim(void) { return true; }
void monlib_log(const char *) { }
extern "C" {
uint32_t plat_ms(void) { return g_ms; }
void rpc_request(int, char *text, int len)
{
    g_rpc.push_back(std::string(text, (size_t)len));
    g_ms += g_rpc_ms;
}
void rpc_client_gone(int) { }
}
static int g_gone;
extern "C" void devrpc_holder_gone(void) { g_gone++; }
static std::vector<std::string> g_bin;                          // U52 D3: the binary frames' payloads
extern "C" void devrpc_frame(const uint8_t *p, int len) { g_bin.push_back(std::string((const char *)p, (size_t)len)); }

// ---- a client ---------------------------------------------------------------------------------------------------------------------------------
static std::string upgrade(const std::string &target)
{
    return "GET " + target + " HTTP/1.1\r\nHost: board\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
           "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
}
static std::string frame(const std::string &text, int first = 0x81)  // a masked frame (text, the last of its message), as a client must send it
{
    std::string f;
    f += (char)first;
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

static int dial(void)                                               // a new TCP connection, accepted
{
    int h = g_next_h++;
    g_c[h] = Conn();
    g_pending.push_back(h);
    polls(1);
    return h;
}
static void put(int h, const std::string &d) { g_c[h].in += d; polls(1); }
static void hang_up(int h)
{
    g_c[h].peer_closed = true;
    polls(2);                                                       // the server reads 0 and drops the connection
}

// A new connection: upgrade with `target`, then each method as one request. Returns what got through to rpc_request; *ph the connection.
static std::vector<std::string> session(const std::string &target, std::vector<const char *> methods, int *ph)
{
    g_rpc.clear();
    int h = dial();
    put(h, upgrade(target));
    for (const char *m : methods) {
        put(h, call(m));
    }
    *ph = h;
    return g_rpc;
}

// What the server sent on a connection: the HTTP head, the text messages, the close frame's code and reason
struct Seen {
    std::string head;
    std::vector<std::string> texts;
    int close = -1;
    std::string reason;
};
static Seen seen(int h)
{
    Seen s;
    const std::string &o = g_c[h].out;
    size_t e = o.find("\r\n\r\n");
    if (e == std::string::npos) {
        s.head = o;
        return s;
    }
    s.head = o.substr(0, e);
    size_t i = e + 4;
    while (i + 2 <= o.size()) {
        int op = (unsigned char)o[i] & 15;
        uint64_t n = (unsigned char)o[i + 1] & 127;
        i += 2;
        if (n == 126) {
            n = ((uint64_t)(unsigned char)o[i] << 8) | (unsigned char)o[i + 1];
            i += 2;
        }
        std::string p = o.substr(i, (size_t)n);
        i += (size_t)n;
        if (op == 1) {
            s.texts.push_back(p);
        } else if (op == 8 && p.size() >= 2) {
            s.close = ((unsigned char)p[0] << 8) | (unsigned char)p[1];
            s.reason = p.substr(2);
        }
    }
    return s;
}
static int code_of(const std::string &t)                            // the error code of a JSON-RPC answer, 0 when none
{
    size_t k = t.find("\"code\":");
    return k == std::string::npos ? 0 : atoi(t.c_str() + k + 7);
}
static bool has(const std::string &t, const std::string &s) { return t.find(s) != std::string::npos; }
// One handshake refusal: upgraded, exactly one id-null error with `code`, then the close with `close_code` and the message as its reason
static bool refused_with(int h, int code, int close_code)
{
    Seen s = seen(h);
    return has(s.head, " 101 ") && s.texts.size() == 1 && code_of(s.texts[0]) == code && has(s.texts[0], "\"id\":null") && s.close == close_code &&
           !s.reason.empty() && has(s.texts[0], "\"message\":\"" + s.reason + "\"");
}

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

// The busy refusal a second connection gets now (-32001, id null, data {port}, close 1013, closed): its reason
static std::string busy_reason(void)
{
    int h = dial();
    put(h, upgrade("/?av=0"));
    Seen s = seen(h);
    CHECK(refused_with(h, RPC_BUSY_CODE, 1013));
    CHECK(s.texts.size() == 1 && has(s.texts[0], "\"data\":{\"port\":4312}"));
    CHECK(!g_c[h].open);
    return s.reason;
}

// A holder whose upgrade's query is the token and `query`: the reason of the busy refusal a second connection gets
static std::string named(const std::string &query)
{
    int h;
    session("/?av=0&t=" + std::string(GOOD) + query, {}, &h);
    CHECK(seen(h).texts.empty());
    std::string r = busy_reason();
    CHECK(monsrv_has_client());                                     // the holder stays
    hang_up(h);
    CHECK(!monsrv_has_client());
    return r;
}

int main(void)
{
    tables(true);
    monsrv_start();
    CHECK(monsrv_listening());
    std::string q = std::string("/?av=0&t=") + GOOD;
    std::string q_first = std::string("/?t=") + GOOD + "&av=0";
    std::string q_long = std::string("/?av=0&t=") + GOOD + GOOD;
    int h;

    // gated, the right token: the gated methods go through, the token is asked once for the connection
    g_gated = true;
    g_token_calls = 0;
    std::vector<std::string> r = session(q, { "monitor/exec", "checkpoint/restore", "memory/read" }, &h);
    CHECK(r.size() == 3); CHECK(seen(h).texts.empty()); CHECK(g_token_calls == 1); CHECK(monsrv_has_client());
    CHECK(r.size() == 3 && has(r[0], "monitor/exec"));
    hang_up(h);
    CHECK(!monsrv_has_client());

    // t= before av=: the same
    g_token_calls = 0;
    r = session(q_first, { "media/mount" }, &h);
    CHECK(r.size() == 1); CHECK(seen(h).texts.empty()); CHECK(g_token_calls == 1);
    hang_up(h);

    // gated, no t=: refused at the handshake (-32010, id null, close 1008 with the message as its reason, naming t=); nothing gets through, nobody
    // asked about a token, the connection closed and the board not held: the next client with the token gets in at once
    g_token_calls = 0;
    r = session("/?av=0&client=nokey", { "memory/read" }, &h);
    CHECK(r.empty()); CHECK(refused_with(h, RPC_TOKEN_MISSING, 1008)); CHECK(has(seen(h).reason, "t=<token>")); CHECK(g_token_calls == 0);
    CHECK(!g_c[h].open); CHECK(!monsrv_has_client());
    r = session(q, { "monitor/exec" }, &h);
    CHECK(r.size() == 1); CHECK(seen(h).texts.empty());
    hang_up(h);

    // gated, a wrong token: -32011, close 1008, asked once, not held; the next client gets in
    g_token_calls = 0;
    r = session("/?av=0&t=00000000000000000000000000000000", { "memory/read" }, &h);
    CHECK(r.empty()); CHECK(refused_with(h, RPC_TOKEN_REFUSED, 1008)); CHECK(g_token_calls == 1);
    CHECK(!g_c[h].open); CHECK(!monsrv_has_client());
    r = session(q, { "snapshot/undump" }, &h);
    CHECK(r.size() == 1);
    hang_up(h);

    // a value longer than a token: refused (-32011), the base not asked; an empty t= and a name that only ends in t are no token (-32010)
    g_token_calls = 0;
    r = session(q_long, { "memory/read" }, &h);
    CHECK(r.empty()); CHECK(refused_with(h, RPC_TOKEN_REFUSED, 1008)); CHECK(!monsrv_has_client());
    r = session("/?t=&av=0", { "memory/read" }, &h);
    CHECK(r.empty()); CHECK(refused_with(h, RPC_TOKEN_MISSING, 1008)); CHECK(!monsrv_has_client());
    r = session("/?at=" + std::string(GOOD), { "memory/read" }, &h);
    CHECK(r.empty()); CHECK(refused_with(h, RPC_TOKEN_MISSING, 1008)); CHECK(!monsrv_has_client());
    CHECK(g_token_calls == 0);

    // not gated: everything goes through without a token, as before
    g_gated = false;
    r = session("/?av=0", { "monitor/exec", "sandbox/start" }, &h);
    CHECK(r.size() == 2); CHECK(seen(h).texts.empty());

    // U46 D8 (P1b): a holder without the token when the gate comes on gets one error with id null (-32012, naming t=), close 1008 with the message as its
    // reason, in the next poll pass without saying anything; it is dropped (the holder's end runs once), nothing of it gets through, the board is free
    g_gone = 0;
    polls(3);
    CHECK(seen(h).texts.empty() && monsrv_has_client() && g_gone == 0);             // the gate off: it holds, however long
    g_gated = true;
    polls(1);
    CHECK(refused_with(h, RPC_TOKEN_NEEDED, 1008)); CHECK(has(seen(h).reason, "t=<token>")); CHECK(!seen(h).texts.empty() && has(seen(h).texts[0], "\"id\":null"));
    CHECK(!g_c[h].open); CHECK(!monsrv_has_client()); CHECK(g_gone == 1);
    g_rpc.clear();
    g_c[h].in += call("monitor/exec");
    polls(2);
    CHECK(g_rpc.empty() && seen(h).texts.size() == 1 && g_gone == 1);
    r = session(q, { "monitor/exec" }, &h);                                          // the next client, with the token, gets in
    CHECK(r.size() == 1 && seen(h).texts.empty() && monsrv_has_client());
    // a holder with the token stays when the gate comes on; so does one without it while the gate stays off
    g_gated = false;
    hang_up(h);
    r = session(q, {}, &h);
    g_gated = true;
    polls(3);
    CHECK(seen(h).texts.empty() && monsrv_has_client());
    r = session(q, { "media/mount", "sandbox/start" }, &h);                          // busy: refused, the holder above stays
    CHECK(r.empty());
    CHECK(monsrv_has_client());
    monsrv_drop_client();
    g_gated = false;
    r = session("/?av=0", { "monitor/exec", "media/mount", "upload/begin", "stream/start" }, &h);
    polls(5);
    CHECK(r.size() == 4 && seen(h).texts.empty() && monsrv_has_client());           // no method list: everything goes through without the gate
    hang_up(h);

    // U46 P1b: the holder's close frame and a new connection in the same poll pass: the holder is read and dropped first, the new connection gets the
    // board (no busy refusal naming the one that left), and its own upgrade then holds it
    {
        int a;
        session(q, {}, &a);
        std::string cl;
        cl += (char)0x88;
        cl += (char)(0x80 | 2);
        const unsigned char m[4] = { 1, 2, 3, 4 };
        cl.append((const char *)m, 4);
        cl += (char)(0x03 ^ 1);
        cl += (char)(0xE8 ^ 2);                                                       // close 1000, masked
        g_c[a].in += cl;
        int b2 = g_next_h++;
        g_c[b2] = Conn();
        g_pending.push_back(b2);
        g_gone = 0;
        polls(1);                                                                    // one pass: the close and the new connection
        CHECK(g_gone == 1 && !g_c[a].open);
        CHECK(monsrv_has_client() && g_c[b2].out.empty() && g_c[b2].open);
        put(b2, upgrade(q));
        Seen sb = seen(b2);
        CHECK(has(sb.head, " 101 ") && sb.texts.empty() && monsrv_has_client());
        hang_up(b2);
    }

    // the busy refusal names the holder: by its address without client=, by client= and its address with it
    g_gated = false;
    session("/?av=0", {}, &h);
    CHECK(busy_reason() == "port 4312 is held by 192.0.2.2:49152 (trxmon serves one RPC connection at a time)");
    CHECK(monsrv_has_client());
    hang_up(h);
    g_gated = true;
    CHECK(named("&client=emu") == "port 4312 is held by emu (192.0.2.2:49152) (trxmon serves one RPC connection at a time)");
    // none, or an empty one: the address; URL-decoded ('+' a space), every character outside A-Za-z0-9._- made '_', an escape without two hex digits
    // kept as its characters; a quote, a backslash and a newline never reach the JSON; at most 31 kept
    CHECK(has(named(""), "held by 192.0.2.2:49152 ("));
    CHECK(has(named("&client="), "held by 192.0.2.2:49152 ("));
    CHECK(has(named("&client=C64RE%20main+1"), "held by C64RE_main_1 (192.0.2.2:49152)"));
    CHECK(has(named("&client=a%2Fb%2.c%41%4"), "held by a_b_2.cA_4 (192.0.2.2:49152)"));
    CHECK(has(named("&client=%22%5C%0Aq"), "held by ___q (192.0.2.2:49152)"));
    CHECK(named("&client=0123456789012345678901234567890123456789") ==
          "port 4312 is held by 0123456789012345678901234567890 (192.0.2.2:49152) (trxmon serves one RPC connection at a time)");    // 31 of 40
    // client= first in the query
    {
        int hh = dial();
        put(hh, upgrade("/?client=first&av=0&t=" + std::string(GOOD)));
        CHECK(seen(hh).texts.empty());
        CHECK(has(busy_reason(), "held by first (192.0.2.2:49152)"));
        hang_up(hh);
    }
    // a holder still in its handshake (accepted, no upgrade yet): named by its address
    {
        int hh = dial();
        CHECK(has(busy_reason(), "held by 192.0.2.2:49152 ("));
        hang_up(hh);
        CHECK(!monsrv_has_client());
    }
    monsrv_stop();

    // U46 D9: every end of the holder calls devrpc_holder_gone once: the peer's close, a dead connection, the keep-alive, monsrv_drop_client,
    // monsrv_stop, a connection refused at the handshake (it had the holder's place for the pass); a busy refusal does not (it never held it)
    tables(true);
    g_gated = true;
    monsrv_start();
    g_gone = 0;
    session(q, {}, &h);
    CHECK(g_gone == 0);
    busy_reason();
    CHECK(g_gone == 0);
    hang_up(h);
    CHECK(g_gone == 1);
    session(q, {}, &h);
    g_c[h].open = false;                                            // the connection breaks: recv fails
    polls(1);
    CHECK(g_gone == 2); CHECK(!monsrv_has_client());
    session(q, {}, &h);
    g_ms += 50000;                                                  // 50 s of silence: the keep-alive drops it
    polls(1);
    CHECK(g_gone == 3); CHECK(!monsrv_has_client());
    session(q, {}, &h);                                             // U51: a request that ran for 100 s is not the holder's silence
    g_rpc_ms = 100000;
    size_t had = g_rpc.size();
    g_c[h].in += frame("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"x\"}");
    polls(2);
    g_rpc_ms = 0;
    CHECK(g_rpc.size() == had + 1); CHECK(monsrv_has_client()); CHECK(g_gone == 3);
    monsrv_drop_client();
    CHECK(g_gone == 4); CHECK(!monsrv_has_client());
    session("/?av=0", {}, &h);                                      // refused at the handshake (no t=)
    CHECK(g_gone == 5);
    session(q, {}, &h);
    monsrv_stop();
    CHECK(g_gone == 6); CHECK(!monsrv_has_client());

    // a base without token_ok (its SvcNet ends before it): a token cannot be checked; under the gate t= is refused at the handshake (-32011, the reason
    // says why), without the gate the same upgrade holds and is served
    tables(false);
    g_gated = true;
    monsrv_start();
    g_token_calls = 0;
    r = session(q, { "monitor/exec" }, &h);
    CHECK(r.empty()); CHECK(refused_with(h, RPC_TOKEN_REFUSED, 1008)); CHECK(has(seen(h).reason, "token_ok")); CHECK(g_token_calls == 0);
    CHECK(!monsrv_has_client());
    g_gated = false;
    r = session(q, { "monitor/exec" }, &h);
    CHECK(r.size() == 1);
    hang_up(h);
    monsrv_stop();

    // U52: binary frames between requests, one split over many reads, handed on whole and in order; the peer's address without its port; a binary frame
    // to the client; a binary message in parts is refused
    tables(true);
    monsrv_start();
    CHECK(!strcmp(monsrv_peer_ip(), ""));
    session("/?av=0", {}, &h);
    CHECK(!strcmp(monsrv_peer_ip(), "192.0.2.2"));
    g_rpc.clear();
    std::string big(16392, 'b');
    for (size_t i = 0; i < big.size(); i++) {
        big[i] = (char)(i * 13);
    }
    std::string wire = frame(big, 0x82) + call("a") + frame("tail", 0x82) + call("b");
    for (size_t i = 0; i < wire.size(); i += 1460) {
        put(h, wire.substr(i, 1460));
    }
    CHECK(g_bin == (std::vector<std::string>{ big, "tail" }) && g_rpc.size() == 2 && monsrv_has_client());
    g_c[h].out.clear();
    srv_send_bin(big.data(), 8200);
    CHECK(g_c[h].out == std::string("\x82\x7e\x20\x08", 4) + big.substr(0, 8200));
    put(h, frame("part", 0x02));
    CHECK(!monsrv_has_client() && g_bin.size() == 2);
    monsrv_stop();

    printf("test_monsrv_gate: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
