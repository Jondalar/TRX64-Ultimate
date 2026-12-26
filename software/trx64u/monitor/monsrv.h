// The TRX64 runtime contract of the monitor library on TCP 4312 (WebSocket JSON-RPC 2.0, T21-monitor.md 7.4): the server half of trxmon's main.c, over the
// base's net table. One RPC connection at a time; a second is refused with the reason. The server runs from the start of the library, polled by mon_serve()
// (monitor.cc) on every call of the library's poll. The monitor session (the engine) is claimed when a client sends its first command (mon_claim).
#ifndef TRX64U_MONSRV_H
#define TRX64U_MONSRV_H

#include <stdint.h>

// Listens on TCP 4312 (once; a port that is taken leaves the monitor without RPC and says so in monsrv_status(); mon_serve() asks again every 5 s).
void monsrv_start(void);
// One pass without waiting: read what the holder sent, answer, keep-alive, close a holder without the token once the gate is on, drop the holder when
// it is dead, then accept and answer the refused connections (U46 P1b: the holder before the accept).
void monsrv_poll(void);
// Closes the holder, the refused connections and the listener.
void monsrv_stop(void);
// "RPC on TCP 4312", "TCP port 4312 is taken", or "" when the server is not up.
const char *monsrv_status(void);

bool monsrv_listening(void);
bool monsrv_has_client(void);          // a holder is connected (handshake done or not)
void monsrv_drop_client(void);
// The address of the holder's computer without its port, "" without a holder (U52 D6: where stream/start sends)
const char *monsrv_peer_ip(void);

#endif
