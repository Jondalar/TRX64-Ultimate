/* Moved from TREX/1541ultimate 0103c585, apps/trxmon/src/rpc.h (TRX64-Ultimate U20 A2). */
/*
 * rpc.h — JSON-RPC 2.0 over the TRX64 runtime contract (T21-monitor.md
 * §7.4): method names, parameters and result shapes are TRX64's
 * (crates/trx64-daemon/src/main.rs dispatch_request).
 */
#ifndef TRXMON_RPC_H
#define TRXMON_RPC_H

#include <stdint.h>

#include "mlib.h"
#include "mjson.h"

/* trxmon's build id: "in-trx64u", the one build of this copy (the monitor library, linked into trx64u's app: ../app/toml_b.toml, which names no
 * define); a host test may give its own with -DTRXMON_BUILD=\"...\" */
#ifndef TRXMON_BUILD
#define TRXMON_BUILD "in-trx64u"
#endif
#define TRXMON_VERSION "trxmon " TRXMON_BUILD
/* The device's own JSON-RPC error codes (U46 §3.8, D4); -32700, -32600, -32601, -32602 and -32603 are JSON-RPC's.
 * RPC_BUSY_CODE: a second RPC connection is refused (id null, close 1013); it means that and nothing else. */
#define RPC_BUSY_CODE     -32001
#define RPC_TOKEN_MISSING -32010 /* the base gates and the upgrade carried no t=: refused at the handshake, id null, close 1008 */
#define RPC_TOKEN_REFUSED -32011 /* the upgrade's t= is not the UI service's token: refused at the handshake, id null, close 1008 */
#define RPC_TOKEN_NEEDED  -32012 /* the gate came on while a holder without an accepted token held the board: id null, close 1008, dropped */
#define RPC_REFUSED       -32013 /* the device refused the request, the reason in the message */
#define RPC_NO_MEMORY     -32014 /* no memory for the request (upload/begin: the folder's listing, the upload's block; media/mount: the hash's piece) */
#define RPC_NOT_NOW       -32015 /* the machine or the ring cannot do it now (a run waits for its stop, no debug block, a frame left the ring) */
#define RUNTIME_VERSION "trx64-runtime/2"

/* The server side (in trx64u ../monitor/monsrv.cc; the fork's main.c, its host tests capture it) */
void srv_send(int cid, const char *text, int len);
void srv_broadcast(const char *text, int len);
/* One binary frame to the holder (U52 D3: a download's bytes) */
void srv_send_bin(const void *p, int len);
/* Frames sent while corked leave in one packet when it is released (the log notifications) */
void srv_cork(int on);
/* Milliseconds since the last byte came from the RPC holder; UINT32_MAX when there is none */
uint32_t srv_holder_idle_ms(void);
/* The firmware's git hash (what GET /v1/version calls git_commit_hash) and its version number; "" when the
 * firmware's app API does not tell */
const char *plat_firmware_git(void);
const char *plat_firmware_version(void);
/* The file behind a medium: role 0 cartridge, 1 drive A. 0 when empty. */
int plat_media(int role, char *buf, int len);
/* The machine's identity (model, videoStandard, chip, the timing, frameRate, canvas) as members of the object w is in: session/create,
 * session/state, monitor/state and ping's device.video (U46 §3.9, ../monitor/devrpc.cc) */
void rpc_identity(jw_t *w);
/* Where the machine stands, as members of the object w is in: "c64Cycles" (when `cycles`), "paused" and "pc", read when called (U46 §3: the results of
 * the media, program, drive and machine methods of ../monitor/devrpc.cc, read after their operation returned) */
void rpc_where(jw_t *w, int cycles);
/* The machine's cycles now, as "c64Cycles" counts them (session/type's answer, ../monitor/devrpc.cc) */
uint64_t rpc_cycles(void);

/* The answer to the request being dispatched, for a method outside trxmon_rpc.c (../monitor/devrpc.cc, U46 D10): rpc_result() begins it and gives the
 * writer its result's value goes into, rpc_result_end() sends it; rpc_error() answers an error instead. A request without an id (a notification) gets
 * neither. */
jw_t *rpc_result(void);
void rpc_result_end(void);
void rpc_error(int code, const char *msg);
/* A notification of ../monitor/devrpc.cc: its params object with session_id is open, rpc_note_end() sends it */
jw_t *rpc_note(const char *method);
void rpc_note_end(void);

void rpc_init(void);
/* One text message from client cid; text[len] is a NUL. A method may overwrite the text while it runs (upload/chunk decodes its base64 in place,
 * ../monitor/devrpc.cc), so the caller hands its own buffer, which it drops afterwards (monsrv.cc: the holder's message buffer). */
void rpc_request(int cid, char *text, int len);
/* Stops that came, run-tos that took too long: call often */
void rpc_poll(void);
void rpc_client_gone(int cid);
int rpc_quit_requested(void);

/* The person at the screen (trxmon_ui.c, T21 §8). Runs a line as the screen's own: narrow formatting,
 * source "human". MON_PENDING: a run-to verb waits for its stop; rpc_local_take gives its text.
 * MON_QUEUED: a ring file verb waits for the platform's poll (ring_job_queue, ring.h). */
int rpc_local_exec(const char *cmd, sbuf_t *out);
/* The same line run now, never queued (ring_job_poll runs a queued line with it) */
int rpc_local_run(const char *cmd, sbuf_t *out);
int rpc_local_take(sbuf_t *out); /* the text of the finished run-to, once; 0 when none */
int rpc_local_waiting(void);
/* A stop came that no run was waiting for (a `g` ran into a breakpoint, an observer): once */
int rpc_take_unclaimed(void);
/* A breakpoint or an observer stopped the machine (whoever was waiting): once per stop */
int rpc_take_user_stop(void);
/* Any breakpoint, observer, drive comparator or cycle compare armed: a stop can still come */
int rpc_stops_armed(void);

#endif
