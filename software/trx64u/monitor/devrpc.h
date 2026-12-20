// The device's own methods of the TRX64 runtime contract on TCP 4312 (docs/specs/U46-c64re-native-rpc.md D10): what C64RE drives trx64u with besides
// trxmon's debugger. trxmon_rpc.c keeps the one method table and ping; a row of the table calls in here. C linkage: trxmon_rpc.c is C.
#ifndef TRX64U_DEVRPC_H
#define TRX64U_DEVRPC_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../trxmon/mjson.h"            // jw_t; trxmon is C: its declarations keep C linkage when C++ includes this first

// U46 §3.10, given in ping's "limits": the largest upload, an EasyFlash 3 CRT (8 MiB of image and its CHIP headers: 8 MiB + 64 KiB), and the largest
// chunk, whose base64 (15,872 characters) leaves 512 bytes of the holder's 16 KB message buffer for the envelope (monsrv.cc asserts it against MSG_SIZE).
#define DEVRPC_MAX_UPLOAD 8454144u
#define DEVRPC_MAX_CHUNK  11904u

// ping's members "device" (product, core, core_version, firmware_version, firmware_git, video) and "limits" (U46 §3.9), written into the object w is in
void devrpc_ping(jw_t *w);

// A request as trxmon_rpc.c read it: its text, its tokens (json_parse) and the index of its "params" (-1: none). A method answers through rpc.h's
// rpc_result / rpc_result_end or rpc_error.
typedef struct {
    const char *q;
    const jtok_t *t;
    int params;
} devrpc_req_t;

// U46 §3.7: stream/start {kind "video" | "audio", ip, port (11000 + the stream's id)} runs the base's operation stream.start_to(id, "<ip>:<port>", 0);
// stream/stop {kind} runs stream.stop(id). The FPGA sends the UDP packets itself; the holder's end stops what stream/start started (D9).
void devrpc_stream_start(const devrpc_req_t *r);
void devrpc_stream_stop(const devrpc_req_t *r);

// The holder's end (U46 D9; monsrv.cc drop_client, every time the one connection goes): what the holder started on the device is let go here
void devrpc_holder_gone(void);

#ifdef __cplusplus
}
#endif

#endif
