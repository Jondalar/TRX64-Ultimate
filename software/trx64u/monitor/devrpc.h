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
// rpc_result / rpc_result_end or rpc_error. The text is the holder's message buffer, which a method may overwrite (rpc_request): upload/chunk decodes
// its data_b64 in place.
typedef struct {
    char *q;
    const jtok_t *t;
    int params;
} devrpc_req_t;

// U46 §3.7: stream/start {kind "video" | "audio", ip, port (11000 + the stream's id)} runs the base's operation stream.start_to(id, "<ip>:<port>", 0);
// stream/stop {kind} runs stream.stop(id). The FPGA sends the UDP packets itself; the holder's end stops what stream/start started (D9).
void devrpc_stream_start(const devrpc_req_t *r);
void devrpc_stream_stop(const devrpc_req_t *r);

// U46 §3.10: a file into the core's own folder c64re on the medium the .cor was started from (SvcCtx::core_folder, D13), one at a time:
// upload/begin {name, size, sha256} cleans the folder (every file no medium holds goes) and opens <n>-<name>, answering {id "u<n>", max_chunk};
// upload/chunk {id, offset, data_b64} in order, at most DEVRPC_MAX_CHUNK bytes, answering {received}; upload/end {id} checks the bytes and the
// SHA-256, gives a disk or a cartridge the extension of its content and answers {path, size, sha256}; upload/abort {id} removes the file. The
// holder's end removes an upload it did not end (D9).
void devrpc_upload_begin(const devrpc_req_t *r);
void devrpc_upload_chunk(const devrpc_req_t *r);
void devrpc_upload_end(const devrpc_req_t *r);
void devrpc_upload_abort(const devrpc_req_t *r);

// U51: a file of the device to the client. download/begin {path} opens it for reading and answers {id "d<n>", size, max_chunk}; download/chunk {id,
// offset}: the next bytes in order, {offset, bytes, data_b64, last}; download/end {id, remove} answers {path, bytes, complete, sha256 of the bytes
// answered, removed}. One at a time; the holder's end closes it.
void devrpc_download_begin(const devrpc_req_t *r);
void devrpc_download_chunk(const devrpc_req_t *r);
void devrpc_download_end(const devrpc_req_t *r);

// U46 §3.3: media and programs, files on the device (what upload/end answered, or any path the base's operations take). Each result ends with
// "paused" and "pc" (rpc.h rpc_where), read after the operation returned; an operation's refusal is RPC_REFUSED with its message.
// media/mount {path, unit | slot | role "driveN" (8), write_protected}: the type by the file's content (d64, g64, d71, g71, d81, crt), which its
// extension must name; a disk by drive.mount("drive_a", path, rw | ro), a cartridge by crt.run(path); {mountedPath, type, slot (the unit, or
// "cartridge"), sha256}. media/unmount {unit | slot | role}: role "cartridge" or slot 0 by c64.remove_cart, role "auto" the cartridge when one is in,
// else the drive by drive.eject("drive_a"); {ok}. runtime/run_prg {prg_path, run}: prg.run(path), or prg.load(path, run); {loadAddress, action}.
// session/load_prg {prg_path, load_address}: prg.load_reset(path); {loadAddress, endAddress, bytesLoaded, reset: true}.
void devrpc_media_mount(const devrpc_req_t *r);
void devrpc_media_unmount(const devrpc_req_t *r);
void devrpc_run_prg(const devrpc_req_t *r);
void devrpc_load_prg(const devrpc_req_t *r);

// U46 §3.4, §3.5: drive A and the machine; the results end with "paused" and "pc" as above. session/drive_status {unit}: reads only; {device,
// powered, type, busId, disk {path, format} | null, kinds}. session/drive_power {unit, on}: the setting "Drive" by settings.set; {device, powered},
// without `on` off and on, {device, reinitialized: true}. session/drive_reset {unit}: drive.reset("drive_a"); {device}. session/reset {mode "soft" |
// "cold"}: machine.warm_reset or machine.cold_reset, then the keys and joystick lines of this connection let go; {mode, c64Cycles}. session/power {op "off"}: answered {op, powered: false, c64Cycles}, then
// machine.power_off from devrpc_poll.
void devrpc_drive_status(const devrpc_req_t *r);
void devrpc_drive_power(const devrpc_req_t *r);
void devrpc_drive_reset(const devrpc_req_t *r);
void devrpc_reset(const devrpc_req_t *r);
void devrpc_power(const devrpc_req_t *r);

// U46 §3.2: the C64's keys and joystick lines through SvcIo's members of base 4.4 (keys_tap, keys_press, keys_release, keys_release_all, joy_set,
// joy_release_all; a base without them: RPC_REFUSED). Key ids as the TRX64 daemon's (keyboard.rs), RESTORE a tap. session/type {text (at most 1,024
// characters, each with a key, else nothing typed), hold_cycles, gap_cycles (80,000)}: a tap per character, in ticks of the base's 20 ms timer; {c64Cycles,
// queued}. session/key_down {key}, session/key_up {key}: {ok, pressed (the keys this connection holds)}. session/release_keys: {ok}.
// session/joystick_set {port 1 | 2, up, down, left, right, fire}, session/joystick_clear {port (none: both)}: {ok}. at_cycle is refused (-32602).
// A reset (session/reset) and the holder's end let go of what this connection pressed.
void devrpc_type(const devrpc_req_t *r);
void devrpc_key_down(const devrpc_req_t *r);
void devrpc_key_up(const devrpc_req_t *r);
void devrpc_release_keys(const devrpc_req_t *r);
void devrpc_joystick_set(const devrpc_req_t *r);
void devrpc_joystick_clear(const devrpc_req_t *r);

// Each pass of the monitor's poll (monitor.cc mon_serve), holder or not: the taps of session/type that wait for room in the base's queue, the power off
// session/power answered
void devrpc_poll(void);

// The holder's end (U46 D9; monsrv.cc drop_client, every time the one connection goes): what the holder started on the device is let go here
void devrpc_holder_gone(void);

#ifdef __cplusplus
}
#endif

#endif
