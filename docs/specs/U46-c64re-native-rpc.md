# U46 — C64RE drives trx64u over the runtime RPC natively: no REST, no bridge

**Status:** 2026-12-20, agreed with C64RE (its review the same day), Alex's three answers in (D11-D13). Branch `u46-c64re-rpc`:
P1-P8 done (P1b with them); board test passed 2026-12-20 with C64RE (`docs/board-tests-pending.md` §1d, results in §9). Done (Alex
2026-12-20); the immediate re-select on the board is C64RE's (its token store, spec 923), not this spec's. Input (§3.2)
calls the base's B1 (§6), which SDK 0.6.8 carries (MultiCore T333, base 4.4).
**Repo:** TRX64-Ultimate: `software/trx64u/monitor/` (monsrv.cc/.h, lib_monitor.cc, a new devrpc.cc), `software/trx64u/trxmon/` (rpc.h,
trxmon_rpc.c), `software/trx64u/app/toml_b.toml` (the monitor's heap), `software/trx64u/pack_cor.sh` (the core version), `tests/monsrv`, a new
`tests/devrpc`, `tools/emu_ops.py`. C64ReverseEngineeringMCP changes its own side (§4, "C64RE"); not written from here.
**Number:** U46 (registry: the TODO table in `TODO.md`). GitHub issue #57.
**Origin:** Alex, 2026-12-20: *"Da wir das GideonUI jetzt gar nicht mehr brauchen, müssen wir den Gideon Rest weg auch nicht mehr unterstützen.
... Im Grunde wäre es sinnvoll, wenn wir C64RE RPC nativ sprächen, mit Handshake / Token und dann ists gut."* On the one client: *"Wenn eine
C64RE session connected ist das ist das Board ja belegt .. ist ja nur 1 runtime."* On picture and sound (the FPGA keeps its UDP streams,
started over RPC): *"ok, dann b"*.

---

## 1. The problem (measured 2026-12-20)

C64RE's `c64u` backend drives a C64 Ultimate through the device's REST on port 80, its bridge daemon, and one WebSocket to trxmon on TCP 4312
(U24 §1). Against trx64u today:

- `GET /v1/info` answers 401 "A token is needed". UDP 64 (the ident) gives no answer.
- C64RE `master` (654e0a21) sends no token: its WebSocket URL is `ws://<host>:<port>/?av=0` (`src/runtime/c64u/rpc-link.ts:46`). The token
  work (spec 922) is only on branch `spec/922-c64u-token` (d8790930).
- trxmon refuses the input, media and machine methods by name: "media, machine and input are the Ultimate's REST API"
  (`software/trx64u/trxmon/trxmon_rpc.c:1841-1855`).
- The REST uploads of U24 cannot work on trx64u as it starts now. The base mounts its Temp RAM disk only on the board kind "monolith"
  (MultiCore 2fa7d7f0 `coreapp/src/tempdisk_exports.cc:22-27`); the kind is "multicore" when the ICAP block answers 0x7A and the hand-over page
  is valid (`coreapp/src/board.cc:11-16`). Our bitstream answers 0x7A (`designs/c64_basic/ultimate_sys.vhd:1418-1420`) and the host hands the
  page over (the core finds its own folder through it: U45 S4 on the board), so trx64u has no `/Temp`.

Gideon's UI firmware (trx64g) is not needed any more, so neither is the REST shape it defined. The device speaks the runtime's own method
names and shapes (the TRX64 daemon, `crates/trx64-daemon/src/main.rs`, b947336), on the one socket it serves already.

## 2. Decisions

Alex's (2026-12-20, not reopened):

- **D1 Native RPC.** C64RE speaks JSON-RPC 2.0 over WebSocket to trx64u's monitor socket, TCP 4312. No REST, no bridge, no UDP ident, nothing on
  port 80 for C64RE. The board is named by its address; mDNS is not part of it.
- **D2 The handshake.** `ws://<host>:4312/?av=0&t=<token>&client=<name>`, then `ping`. The token is the UI service's, checked once per
  connection with `SvcNet::token_ok` (U24 T2, `monsrv.cc:241-265`). The token is the person's consent (U24 D4).
- **D3 One client.** While a C64RE session is connected the board is held. A second connection is refused as `refuse_answer` does today
  (`monsrv.cc:393-436`): the upgrade accepted, one JSON-RPC error with id null, code -32001 and data `{port}`, close 1013 with the same reason.
  New: the reason names the holder by its `client=` value, else its address. No fan-out, no multiplexing.
- **D4 -32001 means "board held" and nothing else.** Every other refusal gets its own code (§3.8).
- **D5 Picture and sound: option (b).** The FPGA keeps sending the Ultimate's UDP video and audio packets (`designs/c64_basic/udp_stream.v`,
  `udp_audio.v`). RPC starts and stops them (`stream/start`, `stream/stop`, §3.7); C64RE re-packs them in its own process. No `audio/start`,
  `audio/stop` on the device.
- **D6 C64RE's side.** Its REST code, its spec 922 and the bridge go once trx64u serves this contract. That is C64RE's work.

Derived here (open to Alex's review, §7):

- **D7 The token gate follows the base** (Alex 2026-12-20: "a"). While the base gates (the state `net.gated`, `monsrv.cc:163-167`), a connection without a valid token
  is refused at the handshake and does not hold the board: a client that cannot drive the board must not block the one that can. Without the
  base's gate nothing is gated, as today.
- **D8 A holder without the token is closed when the gate comes on** (Alex 2026-12-20; it replaces the list of gated methods). The gate
  comes on once, when the UI service is up, and stays (MultiCore `uiapp.cc:1173`, `rest_uic`; `libboard.cc:349`); since P1 every
  connection under the gate carries the token, so only a holder that connected before the gate came on can lack one. When the state
  `net.gated` is on and the holder's upgrade carried no accepted token, the holder gets one error with id null, -32012
  `RPC_TOKEN_NEEDED` "the network is gated since this connection's upgrade: connect again with t=<token> (the UI service's token)", close
  1008 with the message as its reason, and is dropped (`drop_client`, so `devrpc_holder_gone` runs and the board is free). The server checks
  it in its poll pass (`monsrv_poll`, `gate_close`), not only when a message comes, so such a holder gets no notification after it. No
  method is checked by name: `monsrv_gated()`, the per-method refusal `gate_refused` and its request parse are gone (P1b).
- **D9 The holder's end cleans up after it.** When the holder goes (close, a dead connection, the keep-alive), the device lets go of every key
  and joystick line it pressed, stops the streams it started, and removes an upload it did not end. The machine, its media and ended uploads
  stay: a game keeps running after C64RE leaves.
- **D10 New methods live in one new file.** `software/trx64u/monitor/devrpc.cc` (C++, reads the SDK through `g_mon_api`). trxmon_rpc.c keeps
  the one method table (`trxmon_rpc.c:1774-1823`), which `ping` lists (`put_method_names`, :1825-1830); each new row calls into devrpc.cc.
  The device registers no new operation: it calls existing ones by name (`SvcOps::call`, `svctab.h:60-64`), so the ops golden does not change.

Answered by Alex (2026-12-20):

- **D11 The frame comes from the video stream** ("b"). The device serves no `session/frame_indices` and the base needs no still call (no
  B2). C64RE's holder process starts the video stream at connect and takes its frames from it (C64RE `StreamsFrameSource`). Known gaps: a
  change of the screen while the machine is stopped that runs no frame (a restore while paused) shows only once a frame runs; a host that
  gets no UDP from the board (a firewall, another subnet) has no picture.
- **D12 The token gate follows the base** ("a"): D7 as written.
- **D13 Uploads go to the core's own folder on the medium the core was started from**, never a fixed volume: "Das ist ok, aber es darf
  nicht hart /SD sein, sondern das Medium, wo der Core installiert ist." (That is fine, but it must not be a hard-coded /SD; it must be the
  medium where the core is installed.) Cleaned at each `upload/begin` (§3.10).

## 3. The contract

The client is C64RE after its change (§4). Unknown params are ignored and `session_id` is ignored, as the daemon does. A param the device
cannot serve is refused by name with -32602, never dropped in silence. "Op" means an operation of the registry called by name. It runs on the
task of the monitor's poll (`op_serve`, `lib_monitor.cc:434-442`), directly, not through the executor (MultiCore `coreapp/src/libload.cc:296-307`:
`svc_call` calls the registry). An op's refusal is -32013 with the op's own message. Results of the media, program, drive and machine methods
(§3.3-§3.5) carry `paused` and `pc`, read after the op returned (C64RE reads neither today; `debug/state` stays the full read).

### 3.1 The handshake

| Step | What the device does | Code |
|---|---|---|
| TCP accept | The first connection is the candidate holder (`monsrv.cc:478-486`); later ones go to the busy refusal | `monsrv.cc:472-491` |
| Upgrade `GET /?av=0&t=<token>&client=<name>` | `client=`: URL-decoded (`%XX`; `+` a space; a `%` without two hex digits stays as it is), at most 31 characters kept, anything outside `A-Za-z0-9._-` becomes `_` (`upgrade_client`); `t=`: checked once (`upgrade_token`); an empty `t=` is none | `monsrv.cc` `http_head` |
| The base gates, no `t=` | upgrade accepted, error id null -32010 "token missing: connect with t=<token> (the UI service's token)", close 1008 with the message as its reason; the connection is dropped in the same poll pass, the board is not held (`token_refuse`) | P1 |
| The base gates, `t=` refused | the same with -32011 "token refused: t= is not the UI service's token" (a value longer than a token is refused without asking the base); a base without `SvcNet::token_ok` cannot check it: -32011 "token refused: this base cannot check t= (no SvcNet::token_ok)" | P1 |
| Otherwise | the holder; C64RE sends `ping` first | |
| Second connection | upgrade accepted, error id null -32001 "port 4312 is held by `<client>` (`<address>`) (trxmon serves one RPC connection at a time)", without `client=` "held by `<address>`" (the address as the base's `SvcNet::peer` gives it: `<ip>:<port>`, in the emulator the guest network's gateway and the client's port), data `{"port":4312}`, close 1013, same reason (31 characters of name and the longest address make 123, all of a close reason); a plain HTTP client gets 503. A holder still in its handshake has no name yet: its address | `monsrv.cc` `refuse_text`, `refuse_answer` |
| The gate comes on, the holder has no token | error id null -32012 "the network is gated since this connection's upgrade: connect again with t=<token> (the UI service's token)", close 1008 with the message as its reason, dropped in the same poll pass (D8) | `monsrv.cc` `gate_close` (P1b) |
| The holder leaves as a new connection comes | the holder is read and dropped before the pass accepts: the new connection gets the board, not -32001 naming the one that left (measured by C64RE under ue2emu: release and select again at once) | `monsrv.cc` `monsrv_poll` (P1b) |
| Keep-alive | as today: a ping after 20 s of silence, dropped after 50 s | `monsrv.cc` `monsrv_poll` |

C64RE already reports an id-null error and a close 1013 verbatim and does not read the code (`rpc-link.ts:82-85`, `:99`).

### 3.2 Input (after B1)

| Method | Params | Result | Device | Refusals |
|---|---|---|---|---|
| `session/type` | `text`, `hold_cycles` (80000), `gap_cycles` (80000) | `{c64Cycles, queued}` | each character a tap of its key through B1 (`keys_tap`; a shifted character with the left SHIFT in the same tap); `"\n"`, `"\r"` = RETURN; the daemon's table (TRX64 `trx64-core/src/keyboard.rs:18-71`) plus `^` UP_ARROW, `_` LARROW, `£` POUND (C64RE `rest-map.ts:15-53`); hold and gap become ticks of the base's 20 ms REST timer, rounded up, at least 1, from the machine's `cpu_hz` (`monlib.h:23-33`); the taps the base's queue (127) has no room for wait in `devrpc.cc` (1,024 at most) and the monitor's poll hands them on | the whole text is checked first: a character without a key -32602 naming it (its place and U+ code), nothing typed (the daemon skips it, `keyboard.rs:237`; C64RE refuses it, `c64u-backend.ts:679-681`); more than 1,024 characters -32602 (C64RE splits longer text); a hold or gap that is no number or more than 255 ticks -32602; more taps than 1,024 waiting -32015 |
| `session/key_down`, `session/key_up` | `key` | `{ok, pressed}` | press / release the key's matrix bit through B1 (`keys_press`, `keys_release`); `pressed` is what this connection holds, in the order pressed | ids exactly as the daemon's (`keyboard.rs:18-46`); an unknown id -32602 by name (the daemon stores it, `keyboard.rs:268-272`); `at_cycle` -32602 (no cycle-timed input on hardware) |
| (RESTORE) | `key: "RESTORE"` | as above | not a matrix key: `key_down` taps the RESTORE line once (the base's hold and gap, in order with the taps of `session/type`), `key_up` does nothing (as `keyboard.rs:313-320`); never in `pressed` | as `session/type`'s -32015 |
| `session/release_keys` | none | `{ok}` | every key this connection holds let go (one `keys_release`); joysticks and waiting taps stay | |
| `session/joystick_set` | `port` 1 or 2, `up`, `down`, `left`, `right`, `fire` (false) | `{ok}` | the port's five lines become exactly these through B1 (`joy_set`), held until changed | another or no port -32602 (the daemon takes anything else as port 2, `main.rs:7519`); a line that is not true, false or null -32602; `at_cycle` -32602 |
| `session/joystick_clear` | `port` (none: both) | `{ok}` | the lines let go (`joy_set` with 0) | another port -32602; `at_cycle` -32602 |

Each of them asks first whether the base has the members (`SVC_HAS`, base 4.4) and whether the host has the sources behind them
(`input_held` answers true; a host without them ignores the calls, api.md 4.15.20.1): -32013 "this base has no key and joystick input" or
"this host has no key and joystick sources", before the params are read. The sources are REST's `machine:input`, shared: a REST release
lets go of what this connection pressed, and the other way round. A tap runs on the base's 20 ms timer, not on the CPU's cycles: one whose
ticks run out while the machine stands (a breakpoint, the menu) is not seen by it (api.md 4.15.20.3).

### 3.3 Media and programs

| Method | Params | Result | Device | Refusals |
|---|---|---|---|---|
| `media/mount` | `path`; `unit` (else `slot` 8-11, else `role` "driveN"; default 8, as the daemon's `unit_param`, `main.rs:14510`); `write_protected` | disk: `{mountedPath, type, slot, sha256, paused, pc}`, `slot` the unit; cartridge: the same with `type` "crt", `slot` "cartridge" | type by content: `GCR-1541` g64, `GCR-1571` g71, `C64 CARTRIDGE   ` crt; by size d64 (174,848 / 175,531 / 196,608 / 197,376), d71 (349,696 / 351,062), d81 (819,200 / 822,400). Disk: op `drive.mount("drive_a", path, ro|rw)` (`base/ops_trx64u.txt:107`), `ro` for `write_protected: true`. Cartridge: op `crt.run(path)` (`base/lib_trx64u.cc:243`, `base/c64core.cc:735-740`), the cartridge's cold start; a unit means nothing to it. `sha256`: the file read in 4 KB pieces and hashed, before the op (a file that cannot be read leaves the machine as it is) | no `path`, or one over 519 characters (the ops' `path` argument) -32602; `bytes_b64` -32602 ("upload it first"); a file that cannot be opened -32602; not a medium -32602 ("a PRG goes to runtime/run_prg"); the path's extension not the content's type -32602 naming both (the drive library mounts by extension, MultiCore `app/lib/cbm1541/d1541_drive.cc` `CbmDrive::mount`); a unit outside 8-11 -32602; a unit that is not drive A's bus ID (its setting "Drive Bus ID", the state `set.Drive_Bus_ID`) -32602; `write_protected` not a boolean -32602; `cart_type` -32602 (the device runs `.crt` files only); a read of the hash that fails -32013, no memory for its piece -32014; the op's refusal (a 1541 refusing a d81, a bad CRT) -32013 |
| `media/unmount` | `unit`, `slot`, `role` | `{ok, paused, pc}` | `role` "cartridge" or `slot` 0: op `c64.remove_cart` (`lib_trx64u.cc:250`, `c64core.cc:742-746`; the op cold resets the machine also when the port is empty, MultiCore `coreapp/cores/c64_cart.cc` `c64_cart_remove`); `role` "auto": the cartridge when one is in (`plat_media` role 0, `lib_monitor.cc:272`), else the drive; else the unit as `media/mount` reads it: op `drive.eject("drive_a")` | a unit outside 8-11, or not drive A's bus ID -32602; the op's refusal -32013 |
| `runtime/run_prg` | `prg_path`; `run` (number, or `$0840` / `0x0840` / `0840`, as the daemon's `parse_run_param`, `main.rs:13838`) | `{loadAddress, action, paused, pc}` | no `run`: op `prg.run(path)`: reset, the file placed, RUN for a program at $0801, else SYS at its load address (`c64core.cc:482-484`, `:377-391`); action "BASIC RUN" or "g $xxxx (default = load address)". With `run`: op `prg.load(path, run)`: the CPU's address set, or SYS typed (`c64core.cc:486-488`, `:393-405`); action "g $xxxx". `loadAddress` read from the file (behind the 26-byte header of a `.p00`, as `c64core.cc` `read_prg`) | no `prg_path` -32602; `bytes_b64` -32602 ("upload it first"); a file that cannot be opened, shorter than its 2-byte load address or over 64 KB -32602; a `run` that is no address -32602; the op's refusal -32013 |
| `session/load_prg` | `prg_path`, `load_address` | `{loadAddress, endAddress, bytesLoaded, reset: true, paused, pc}` (the device resets first; the daemon pokes without a reset, `main.rs:7762`; C64RE tells the caller) | op `prg.load_reset(path)`: reset, the file placed with the BASIC pointers set, READY, nothing typed (`c64core.cc:491-493`, `:382-385`); `endAddress` = (load + bytes - 1) & 0xFFFF as the daemon (`main.rs:7795-7805`), `bytesLoaded` the bytes after the load address | `load_address` other than the file's, or no number, -32602 (C64RE rewrites the header before the upload, as today: `c64u-backend.ts:761-778`); `run` -32602 ("runtime/run_prg does it"); `prg_path` and the file as `runtime/run_prg` -32602; the op's refusal -32013 |

The program ops answer when their job is queued; the machine reaches READY and runs after the answer (`c64core.cc:348`, U24 §3).
`queue_prg` reads the file before it answers (`c64core.cc:325`), so the file can go afterwards. `paused` and `pc` are read after the op returned
(trxmon_rpc.c `rpc_where`): an op that resets the machine has run control back with the base, so `paused` is read from the hardware's owner bit as
`mach_poll` reads it, not from trxmon's own state; `pc` is where the CPU is at the answer, before the queued program runs.

### 3.4 Drives

trx64u has one drive, `drive_a`, on the bus ID its setting "Drive Bus ID" names (8-11, `base/menu.toml:1137-1141`). A unit is that drive when
the IDs match.

| Method | Params | Result | Device | Refusals |
|---|---|---|---|---|
| `session/drive_status` | `unit` (else `slot`, `role`, as `media/mount`; 8) | `{device, powered, type, busId, disk: {path, format} or null, kinds, paused, pc}` | reads only. States `hw.drive_a` ("1541" / "1571" / "1581", null before a ROM made the drive a type; MultiCore `coreapp/cores/cbm1541.cc` `cbm1541_register`), `drive.drive_a.path` (null for a disk without a file), `drive.drive_a.image` (its extension, lower case, is `format`), `set.Drive`, `set.Drive_Bus_ID` (as `plat_config` reads a setting, `lib_monitor.cc`). `powered`: `set.Drive` "Enabled" and a type (`CbmDrive::set_power` keeps a drive without one off). `kinds`: the image types the present type mounts (1541 d64 g64; 1571 d64 g64 d71 g71; 1581 d81; none: empty); a mount of another type switches the drive when its gateware and ROMs allow (`CbmDrive::mount`), which no state tells | a unit outside 8-11, or not drive A's bus ID -32602 |
| `session/drive_power` | `unit`, `on` | with `on`: `{device, powered, paused, pc}`; without: off then on, `{device, reinitialized: true, paused, pc}` | op `settings.set("Drive", "Enabled" / "Disabled")`, the row whose apply is `drive.set_power` (`base/menu.toml`, key "Drive"), so the menu and the `.cfg` agree; the base applies it at once. The disk stays in (`CbmDrive::set_power` keeps the image), as the daemon's bare press | the unit as above -32602; `on` neither true, false nor null -32602; the op's refusal (the `.cfg` not written) -32013; switched on, a drive without a type stays off: -32013 (the setting stays Enabled) |
| `session/drive_reset` | `unit` | `{device, paused, pc}` | op `drive.reset("drive_a")`: one pulse (`CbmDrive::reset` sets the bus ID again and switches the drive as its setting says) | the unit as above -32602; `held` -32602 (the drive library cannot hold the line); the op's refusal -32013 |

`ledOn`, `motorOn`, `track` are not given: the drive's status word holds its PC and two state bits only (`trxmon/hw_trx.c:254`, read by
`verb_r_drive`, `trxmon/mon.c:2224-2242`). The daemon's `session/drives`, `session/drive_stop`, `session/drive_type` and `session/drive_unit` are
not in this table and not served: `not_offered`'s row `session/drive` went with P6, so they are "method not found" (-32601); C64RE routes by
ping's list and refuses them itself (`src/runtime/c64u/routing.ts`).

### 3.5 Machine

| Method | Params | Result | Device | Refusals |
|---|---|---|---|---|
| `session/reset` | `mode` "soft" / "cold" (default "cold", as the daemon: `main.rs:7820-7841`) | `{mode, c64Cycles, paused, pc}` | soft: op `machine.warm_reset` (MultiCore `coreapp/src/boot.cc` `boot_warm_reset`); cold: op `machine.cold_reset` (`boot_cold_reset`), the op the base's `machine:reboot` named (U24 B7). trx64u's core has no warm reset hook (`base/lib_trx64u.cc` `core_hooks`), so the base's warm reset is its cold reset: both hold the C64 in reset, apply the reset-time settings and let it go; RAM stays (measured: a byte at $C000), unlike the daemon's cold reset, which cycles the power. Then, as the op lets go of nothing (api.md 4.15.20.1), the keys and lines of this connection go: `keys_release_all` (every key, queued tap and RESTORE, REST's too: the sources are shared) when it pressed or queued one, `joy_release_all` when it holds a line, and its taps that wait in `devrpc.cc` are dropped (P7) | another `mode` -32602 (the daemon takes any other text as cold); the op's refusal (a write-back first, no program yet: `boot.cc` `flush_first`, `need_program`) -32013 |
| `session/power` | `op` "off" / "on" | `{op, powered: false, c64Cycles, paused, pc}` | off: the answer is sent first, then op `machine.power_off` (`base/u64cfg.cc` `op_power_off`: the medium flushed, the ESP32 told) from the monitor's poll 200 ms later (`devrpc.cc` `devrpc_poll`, its outcome logged); the board and its network go | "on" -32013 "the board cannot switch itself on"; another `op` -32602 |

### 3.6 The frame

Not on the device (D11). C64RE takes its frames from the video stream (§3.7). `session/frame_indices` and `session/screenshot` are not
served; neither is listed in `ping`.

### 3.7 Streams

**Changed by [U52](U52-like-the-emulator.md) D6:** the target is the connection's own computer, `ip` is not used, `stream.start_to` is not called. Below: as built in P3.

| Method | Params | Result | Device | Refusals |
|---|---|---|---|---|
| `stream/start` | `kind` "video" / "audio", `ip`, `port` (11000 + id) | `{kind, dest, message}`: `dest` "<ip>:<port>", `message` the op's ("Streaming to <ip>:<port>", `netops.cc:281`) | op `stream.start_to(0 or 1, "<ip>:<port>", 0)` (MultiCore `coreapp/src/netops.cc:320`, `:367`; default port `:233`) | another or no `kind` -32602; no `ip` or an empty one -32602 (the op would stream to the configured host, `netops.cc:231`); an `ip` with a character outside `A-Za-z0-9.-` -32602 (the op cuts `dest` at its first `:` and resolves the host, `netops.cc:231-247`, so a port in `ip` would be taken as the port); a `port` that is not a number 1-65535 -32602; a `dest` over 36 characters -32602 (`ops_trx64u.txt:73`); the op's refusal -32013 with its message ("No network link", "No valid IP address yet", "The host ... could not be resolved", "The MAC of ... could not be found", `netops.cc:219-275`) |
| `stream/stop` | `kind` | `{kind, stopped: true}` | op `stream.stop(0 or 1)` (`netops.cc:321-327`), also for a stream the holder did not start (the menu's) | another or no `kind` -32602; the op's refusal -32013 |

`stream.start_to` asks ARP up to 25 times 100 ms when the address is not in the table (`netops.cc:260-268`): the poll, and with it the
socket, waits that long. The holder's end stops the streams it started and did not stop (D9; `devrpc.cc` keeps one bit per stream, set when
the op answered OK, cleared by `stream/stop`); a stop that fails there is written to the base's log.

### 3.8 Error codes

| Code | Name | Meaning | Where |
|---|---|---|---|
| -32700 | | parse error | `trxmon_rpc.c:1891` (unchanged) |
| -32600 | | invalid request, request too large | `trxmon_rpc.c:1891`, `:1913` (unchanged) |
| -32601 | | unknown method | `not_offered`: the sandbox, T20 and trace rows with their way out; its REST rows went with the parts that serve their methods (P7 cut the last), so what is not served (`session/pot_`, `session/screenshot`, `device/`, ...) is "method not found" |
| -32602 | | bad params | (unchanged) |
| -32603 | | internal: the answer does not fit, a step did not stop | `trxmon_rpc.c:95`, `:838` (unchanged) |
| -32001 | `RPC_BUSY_CODE` | the board is held by another client; only on a refused connection, id null | `rpc.h:21`, `monsrv.cc:405` |
| -32010 | `RPC_TOKEN_MISSING` | the base gates and the upgrade carried no `t=`; handshake refusal, id null, close 1008 | new |
| -32011 | `RPC_TOKEN_REFUSED` | the upgrade's `t=` is not the UI service's token; handshake refusal, id null, close 1008 | new |
| -32012 | `RPC_TOKEN_NEEDED` | the gate came on while a holder without an accepted token held the board (D8): id null, close 1008, the holder dropped | `monsrv.cc` `gate_close` (P1b; before it, the per-method refusal) |
| -32013 | `RPC_REFUSED` | the device refused the request; the reason in the message (an op's message, "on", a full medium, a hash mismatch, no key input on this base) | new |
| -32014 | `RPC_NO_MEMORY` | no memory for the request | `devrpc.cc` `upload/begin` (the folder's listing, the upload's block; P4) and `media/mount` (the hash's piece; P5); since P1b the gate's parse is out of `monsrv.cc` |
| -32015 | `RPC_NOT_NOW` | the machine or the ring cannot do it now (a run waits for its stop, no debug block, a frame left the ring, 1,024 taps already wait, ...) | replaces trxmon's 22 uses of -32001 (`trxmon_rpc.c:583` ... `:1699`); `devrpc.cc` `taps_room` (P7) |

None of -32010 to -32015 is used in trxmon or in the TRX64 daemon (which uses -32000 to -32003). The daemon uses -32001 for "cannot now"
(94 places); on the device that meaning moves to -32015 (D4). C64RE compares no code but -32601 (`c64u-backend.ts:502`).

### 3.9 ping

`ping` keeps its fields (`trxmon_rpc.c:602-631`): `runtime_version` "trx64-runtime/2" (`rpc.h:23`; C64RE requires the 2), `backend` "c64u"
(C64RE requires it, `c64u-backend.ts:263`), `version`, `project` null, `build` {`trxmon_git`, `firmware_git`, `firmware_version`},
`capabilities` {`methods`, `notifications`}. `methods` is the method table, so every new method is listed by being in it. New:

```
"device": {
  "product": <state diag.board: the board's product name, MultiCore coreapp/src/diag.cc:215>,
  "core": <sys.core_name()>,
  "core_version": <the .cor's version (pack_cor.sh --version), built into the app>,
  "firmware_version": <sys.app_version: the base's version>, "firmware_git": <sys.app_git>,
  "video": <identity(): model, videoStandard, chip, cyclesPerLine, linesPerFrame, cyclesPerFrame, cpuHz, frameRate, canvas>
},
"limits": { "max_upload": 8454144, "max_chunk": 11904 }
```

[U52](U52-like-the-emulator.md) adds `max_frame`, `stores` and `stream_to_caller` to `limits`.

The core version is not reachable at run time through the SDK (it is the base's `CoreCtx::core_version`, MultiCore `coreapp/src/ctx.h:48`, in
no table): pack_cor.sh writes its `--version` into `build/app/corever.h` (`TRX64U_CORE_VERSION`), as it makes the headers of setting.cc and
twbar.cc, and refuses a version with characters outside `A-Za-z0-9.+_-`; CI passes `--version` already (`ci/lane.sh` package, `ci/cor.sh`:
`cor_version`). What the base does not tell (no `diag.board`, a base before 3.3 without `app_version`, `app_git`) is null. `identity()` gave the
canvas 384 x 272 also at 60 Hz; since P2 it is `rpc_identity()` (rpc.h; also `session/create`, `session/state`, `monitor/state`) with the
stream's frame, 384 x 240 at 60 Hz (`udp_stream.v` `LINES_60`).

### 3.10 Uploads

[U52](U52-like-the-emulator.md) D1, D3 and D8 add the store in RAM, binary frames and the times.

| Method | Params | Result | Refusals |
|---|---|---|---|
| `upload/begin` | `name`, `size`, `sha256` (64 hex) | `{id, max_chunk}`, `id` "u<n>" | an upload open already -32013 ("an upload is open: end or abort u<n>"); no `name`, a `name` with nothing after its last slash, a `sha256` that is not 64 hex digits, no `size` -32602; `size` 0 or over the maximum -32013 with the maximum; no core folder, a folder that cannot be made or listed, a file that cannot be written -32013; no memory for the listing or the upload -32014 |
| `upload/chunk` | `id`, `offset`, `data_b64` | `{received}` | an `id` that is not the open upload's -32602; `offset` not the bytes received so far -32602 (chunks come in order: the hash runs over them); no `data_b64`, or one that is no padded base64 (RFC 4648; a JSON escape in it is none) -32602; more than `max_chunk` or past `size` -32602; a failed write -32013, the file removed, the upload ended |
| `upload/end` | `id` | `{path, size, sha256}` | an `id` that is not the open upload's -32602; fewer bytes than `size` -32602 (the upload stays open); the hash not `sha256` -32013, the file removed; a rename to the content's extension that fails -32013, the file removed |
| `upload/abort` | `id` | `{ok: true}` | an `id` that is not the open upload's -32602 |

- **Folder (D13).** The core's own folder `c64re` on the medium the `.cor` was started from: `SvcCtx::core_folder("c64re")` builds
  `<folder of the .cor>/<name of the .cor without .cor>/c64re` from the core's `.cor` path (MultiCore `coreapp/src/svc_ctx.h:47`,
  `libsvc.cc:208-218`, `corefolder.cc:6-22`, `:70-73`: the `.cor`'s own file name, not the core's name; U45 reads `roms` the same way). No
  volume is named in our code. With `trx64u.cor` in `cores` of the SD card, as on Alex's board: `/SD/cores/trx64u/c64re`; in the emulator
  `/Usb0/cores/trx64u/c64re`. devrpc.cc makes it (`SvcFs::mkdir`) at the first `upload/begin`. A core not started from a `.cor` has no
  folder: uploads are refused. The files stay across a power-off. A disk the game writes keeps its writes while it is mounted; once it is
  unmounted, the next `upload/begin` removes it; `download/*` (§3.11) hands it back before.
- **Names.** `<n>-<name>`: `n` is one more than the highest of the uploads since the start and the `<n>-` names the cleanup left in the
  folder (so a held file's name is never given again after a restart); `name` is the last part of the given name (after its last `/` or
  `\`), every character outside `A-Za-z0-9._-` made `_`, at most 48 characters (a longer one loses the end of its stem and keeps an
  extension of up to 4 characters). At `upload/end` the extension follows the content (§3.3: d64, g64, d71, g71, d81, crt; the same
  extension in other case is kept; a PRG and any other file keep their name; the file is renamed, so the returned `path` mounts).
- **Maximum.** 8,454,144 bytes (8 MiB + 64 KiB): the largest file the device runs is an EasyFlash 3 CRT, 8 MiB of image (MultiCore
  `coreapp/cores/c64_cart.cc:19-20`, `:538-544`) plus its CHIP headers (16 bytes per packet). Other cartridges have a 4 MiB window; disks are below
  1 MB. The space on the medium is not known to a library (`SvcFs` has no call for it, `svctab.h:79-97`) and is never reported as free: a write
  that fails refuses the upload and removes its file.
- **max_chunk** 11,904 bytes: its base64 is 15,872 characters, which leaves 512 bytes of the 16 KB message buffer (`monsrv.cc:28`) for the
  envelope. No new buffer: devrpc.cc decodes the base64 in place in the holder's message buffer (decoded bytes never overtake the text;
  `rpc_request` takes the buffer as writable since P4) and writes them with `SvcFs::write`; monsrv drops the message after the dispatch.
- **Hash.** SHA-256 over the chunks as they come, with the ring library's `trx_sha256.c` (`ring/trx_sha256.h:21-23`), linked once into
  the app (`app/toml_b.toml:142-143`).
- **Cleanup.** `upload/begin` first removes every file of the folder that no medium holds (`plat_media` roles 0 and 1, the paths compared
  without regard to case); folders stay. Role 0 names the `.crt` that `crt.run` started: the cartridge library keeps the path it was given
  (MultiCore `coreapp/cores/c64_cart.cc` `c64_cart_path`), the slot "Cartridge" gives it as its spec (`base/c64core.cc` `c64_hook_slot_spec`),
  `ctx.media_source` hands it on (P5, measured in the emulator). A program needs no keeping: `prg.run`, `prg.load` and `prg.load_reset` read the
  file before they answer. The base passes a slot's spec in 200 bytes (MultiCore `coreapp/src/hookhost.cc` `s_spec`, `Settings::MOUNT_VAL_LEN`):
  a drive's spec puts `unlinked ` (9 characters) before the path (`coreapp/cores/cbm1541.cc` `drive_spec`), so a held path over 190 characters
  is named by no role and would be removed. `upload/begin` therefore refuses (-32013) when the folder, the name and an extension of 4 would
  pass 190 (the folder `/SD/cores/trx64u/c64re` and a name of at most 64 make 87). It lists 16 entries at a time (`SvcFs::list_long`, whole names, base 3.3; else `SvcFs::list`)
  until a pass removes nothing. `upload/abort`, a failed write, a hash mismatch, a failed rename and the holder's end (D9) remove the open
  upload's file.

### 3.11 Downloads (U51)

[U52](U52-like-the-emulator.md) D2 and D3 add frames and the content of a mounted medium as it is now.

| Method | Params | Result | Refusals |
|---|---|---|---|
| `download/begin` | `path` | `{id, size, max_chunk}`, `id` "d<n>" | no `path` -32602; a download open already, no such file, a folder, a file over 4 GB, a file that cannot be opened -32013; no memory -32014 |
| `download/chunk` | `id`, `offset` | `{offset, bytes, data_b64, last}` | an `id` that is not the open download's -32602; `offset` not the bytes answered so far -32602; a failed read -32013, the download ended; no memory -32014 |
| `download/end` | `id`, `remove` | `{path, bytes, complete, sha256, removed}` | an `id` that is not the open download's -32602 |

Any file of the device, by its path. `sha256` covers the bytes answered. `remove: true` removes the file when every byte was answered and neither drive A
nor the cartridge slot holds it. `download/end` before the last chunk gives the download up. The holder's end closes it.

## 4. Parts

One commit each, in this order. Each runs `ci/lint.sh core:trx64u` (lint, rtl_check, the monitor tests) and `pack_cor.sh --emu`. The ops
golden (`base/ops_trx64u.txt`) does not change in any part (D10). Heap figures are the monitor library's `heap_peak`
(`app/toml_b.toml`, at the draft 50,244 = the holder 40,004 + the gate's tokens 10,240; since P1b 44,904, its comment gives the sum); its
comment follows each change.

- **P1 — the handshake and the codes.** monsrv.cc: `client=` parsed and kept (`Client` +32 bytes: 40,036); the busy reason names it; the
  handshake refusals -32010 / -32011 with close 1008 when `gated()`; the gate's refusal -32012, its no-memory answer -32014. rpc.h: the codes
  of §3.8. trxmon_rpc.c: its 22 -32001 become -32015. heap_peak 50,276. tests/monsrv: each refusal, its code and close, the next client gets in after
  a token refusal, the busy reason with and without `client=`, -32001 only on a refused connection (a grep of the sources in the test).
- **P2 — devrpc.cc and ping.** The new file; `ping`'s `device` and `limits`; the generated core-version header (pack_cor.sh); `monsrv_gated`
  (`monsrv.h:28-29`) takes D8's names; the D9 hook in `drop_client` (`monsrv.cc:217-230`). New `tests/devrpc`: devrpc.cc against fake tables
  (P2 reads `SvcSys` and `SvcOps`; `SvcFs` and `SvcCtx` come with the parts that use them). P2 serves no new method, so `methods[]` gains no
  row and `not_offered` keeps its REST rows: each of P3-P7 cuts the rows of the methods it serves.
- **P3 — streams** (§3.7), stopped at the holder's end. The answer goes through trxmon_rpc.c's `rpc_result` / `rpc_result_end` /
  `rpc_error` (rpc.h), the request as `devrpc_req_t` (text, tokens, params); every later device method follows it. No heap.
- **P4 — uploads** (§3.10). The open upload's state (`devrpc.cc` `Upload`) is 236 bytes of heap on the board (232 and a 4-byte pointer;
  asserted): heap_peak 50,512 (40,036 + 236 + the gate's 10,240). upload/begin's listing of the folder (16 x 264 = 4,224) is freed before the
  upload's block is taken.
- **P1b — no method list, the holder before the accept** (Alex 2026-12-20, after P4). D8 as rewritten: a holder without the token is closed
  when the gate comes on; `monsrv_gated()`, `gate_refused` and its 10,240 bytes of tokens go (heap_peak 44,904). `monsrv_poll` reads the
  holder and drops it when it is dead before it accepts (a race C64RE measured under ue2emu).
- **P5 — media and programs** (§3.3). The hash of `media/mount` reads in 4 KB pieces (40,036 + 236 + 24 + 4,096 = 44,392 at most; below P1b's
  44,904, which the larger listing sets).
- **P6 — drives and machine** (§3.4, §3.5). Nothing on the heap: the power off that is due is one static word.
- **P7 — input** (§3.2), when an SDK with B1 is pinned (`sdk.pin`, `fetch_sdk.sh --release`, as U45 D7). Release at the holder's end and after a
  reset.
- **P8 — docs.** This spec's status, the TODO row, `docs/board-tests-pending.md`, the manual's monitor chapter (the token, the new methods,
  the codes).

### C64RE (not written from here)

- `t=<token>&client=<name>` in the URL (`rpc-link.ts:46`).
- Route by the device's `ping` capabilities: today `REST_METHODS` wins before `served` (`routing.ts:155-156`).
- The identity from `ping.device`, not `/v1/info` (`discovery.ts:40-52`).
- Streams through `stream/start` / `stream/stop`, not `PUT /v1/streams/...` (`c64u-streams/control.ts:117-118`).
- Uploads through `upload/*` before `media/mount`, `runtime/run_prg`, `session/load_prg`.
- Then its REST code, spec 922 and the bridge go (D6).

## 5. Tests

- **Host.** `tests/monsrv` (P1) and `tests/devrpc` (P2-P7): every row of §3 with its params, its op and arguments, its refusal and code;
  uploads: chunks out of order, over `max_chunk`, past `size`, a failed write, a hash mismatch, the cleanup keeping a held file; type by
  content for each size and signature; the D9 cleanup on a dropped holder. A negative control per part (the change taken out, the test fails).
- **Emulator** (`pack_cor.sh --emu`, `tools/emu_ops.py`). Today's ping goes without `t=` (`emu_ops.py:552-559`); under the gate it must take
  the token from `POST /v1/ui/grant` (`emu_ops.py:446-450`). Checks: no `t=` and a wrong `t=` refused with -32010 / -32011; `ping` with
  `t=&client=emu` lists every method of §3; a second connection is refused naming "emu"; a D64 uploaded, `media/mount`, `drive_status` shows
  its path; a PRG uploaded, `runtime/run_prg`, the screen shows it ran (`c64_screen`); `session/load_prg` leaves READY; soft and cold reset.
  Input (P7) types `PRINT 6*7` and reads 42 on the screen; a program reads the keys and joystick lines back from CIA 1. D8's close of a
  holder without the token is the host test's: the emulator's UI service gates the network before `emu_ops.py` can connect (the REST
  service already asks for a token), so it cannot easily hold the board before the gate comes on. Streams (P3): ue2emu models the FPGA's
  stream generators (u64-emulator's S24) and hands their datagrams to its user-mode network, which delivers a datagram to the host as that
  network sees it on the host's own 127.0.0.1 (the address the busy refusal names as the holder's); `emu_ops.py` receives them there. What
  it does not model is the board's: the packets spread over the frame (ue2emu sends a frame's datagrams in one burst, S24 §5), a real
  network between board and host (a firewall, another subnet), the still (none, D11).
- **Board (Alex, with C64RE after its change).** C64RE selects the board by address with its token; without it, it reports the token
  refusal. A second C64RE gets "held by ...". Type `PRINT 1+1`. Upload and run a PRG; `load_prg` leaves READY. Upload and run an EasyFlash
  CRT, then the 4 MB test CRT. Upload a D64, mount it, `LOAD"$",8`. Joystick port 2 in a game. A picture from the video stream (C64RE's
  `runtime_render_screen`). Soft and cold reset; power off. Pull the network cable while connected: after 50 s another client
  gets in, and the keys and streams of the first are let go. Then Wasteland as in U24 §5. The steps, each with what to expect:
  `docs/board-tests-pending.md` §1d (P8).

## 6. Base needs (MultiCore; not asked before Alex's go)

- **B1 — the C64's keys and joystick lines for a library.** The base's REST input path is reachable only from its HTTP route:
  `rest_input` is set to `restinput_serve` (MultiCore `coreapp/src/restsrv.cc:150-151`) and called only from `rest.cc:994-1000` and `:1257`.
  `SvcIo` has no matrix or joystick write (its members, `svc_io.h:29-83`). A library cannot write the matrix itself: Keyboard_USB writes
  all eleven matrix bytes from its own state on every pass (`host-app/software/io/usb/keyboard_usb.cc:225-245`). Needed: press, release and
  tap of a matrix (8 bytes and the RESTORE line) with hold and gap in ticks; let go of all keys without the joysticks (`restinput.cc:323-325`
  lets go of both); set and let go of a port's lines; all as `restinput.cc` applies them. Built by MultiCore T333 (Alex's go, 2026-12-20): seven
  members at the end of `SvcIo` (base 4.4, SDK 0.6.8, api.md 4.15.20-4.15.25), pinned in `sdk.pin`.
- **B2** (the still for a library) is not needed: the frame comes from the stream (D11).

## 7. Open questions for Alex

None left. Answered 2026-12-20: the frame from the stream (D11), the token gate follows the base (D12), uploads in the core's own folder
on its medium (D13). B1: Alex's go 2026-12-20, MultiCore T333, SDK 0.6.8.

Found on the way (no code changed here):

- U24 §1 counts on the Temp volume for trx64u's uploads; under the MultiCore host it is not mounted (§1). U24's REST uploads answer 507 there.
- The comment `monsrv.h:23-25` called the gate list "the methods ... that change the machine's state"; several that do were not in it
  (fixed in P1). Since P1b there is no list (D8).
- TRX64 (not ours): `main.rs:8312` says "same 384×272 crop", the code gives NTSC 384 x 247; `keyboard.rs:228-233` says `type_text` returns
  a count, it returns nothing.

## 8. Out of scope

- `download/*`: built with U51 (§3.11).
- mDNS, the UDP ident, anything on port 80 for C64RE.
- More than one client: no fan-out, no multiplexing.
- REST: the base's REST stays as MultiCore built it (T268); trx64u adds nothing there.
- `audio/start`, `audio/stop`, `session/screenshot`: C64RE's, from the streams.
- `media/list_paths`, `media/browse`, `media/recent`: host side.
- Paddles and the mouse (`session/pot_`, `session/input_`), `at_cycle` input, the debug stream (id 2).

## 9. Status and history

- **2026-12-20:** spec draft. Read: trx64u's monitor library and trxmon (integration 1f7841f), MultiCore's base at 2fa7d7f0 (SDK 0.6.7), the
  TRX64 daemon (b947336), C64RE `master` (654e0a21). Found: no library path to the keys and joystick lines (B1) or to the still's indices
  (B2); no `/Temp` under the host; trxmon's 22 other uses of -32001.
- **2026-12-20: C64RE's review and Alex's answers.** C64RE (its maintainer session, against its `master`): agreed. Its client compares no
  code but -32601, so the new codes break nothing; it splits text above 1,024 characters; `load_prg` says `reset: true`; it drops its
  `media/ingress` and `media/open` for `upload/*`. Its recommendation, the frame from the stream, Alex took (D11): `session/frame_indices`,
  B2 and P8's 58 KB of heap are gone. Alex: the token gate follows the base (D12); uploads in the core's folder on its own medium, not a
  hard-coded `/SD` (D13).
- **2026-12-20: P1 built** (the handshake and the codes). `monsrv.cc`: `client=` parsed into the holder (`Client` 40,036 bytes, asserted;
  heap_peak 50,276); the busy reason names it and the address; under the gate an upgrade without `t=` gets -32010, a refused one -32011,
  both id null and close 1008 with the message as the reason, and the connection is dropped in the same poll pass (not held); the gate's
  refusal -32012, its no-memory answer -32014. `rpc.h`: the codes of §3.8 (`RPC_BUSY_CODE_STR` gone, unused); `ws.h`: `WS_TOKEN_CLOSE`
  1008; `trxmon_rpc.c`: the 22 uses of -32001 are `RPC_NOT_NOW` (-32015). The comment `monsrv.h:23-25` fixed (§7). Checks:
  `tests/monsrv` 111 checks (each refusal with its code and close, the next client in after a token refusal, the busy reason with and without
  `client=`, the decoding, -32012 and -32014 on a connection made before the gate) and `run.sh`'s source check (-32001 only as
  `RPC_BUSY_CODE`, sent only by the busy refusal); negative controls, not committed, each failed: no handshake refusal (52 checks),
  a token refusal that holds the board (49), the busy reason without the name (6), no decoding (3), a wrong token answered as missing (3),
  -32012 and -32014 as another number (1 each), and -32001 written back in `monsrv.cc` or `trxmon_rpc.c` (the source check). `ci/lint.sh
  core:trx64u` green; `pack_cor.sh --emu` (bitstream fw-bit-c64u-2cb4558165227250, 4070f777): 433 lines, none missing either way;
  `emu_ops.py` pings with the token of `POST /v1/ui/grant` and `client=emu`, then no `t=` -32010, a wrong `t=` -32011 (both close 1008),
  with `t=&client=emu` the ping answers and a second connection gets -32001 "port 4312 is held by emu (<ip>:<port>) ...", close 1013;
  the U45 and K11 checks pass as before.
- **2026-12-20: P2 built** (devrpc.cc and ping). New `monitor/devrpc.cc`/`.h` (in the monitor library of `app/toml_b.toml`): `ping`'s
  `device` and `limits` (`devrpc_ping`, called from `m_ping`); what the base does not tell is null. `pack_cor.sh` writes its `--version` into
  `build/app/corever.h` and refuses characters outside `A-Za-z0-9.+_-`; CI passes the version already (`cor_version`). trxmon's `identity()`
  is `rpc_identity()` with the canvas 384 x 240 at 60 Hz. `monsrv_gated` takes D8's names (`session/drive_power`, `session/drive_reset` by
  name, so `session/drive_status` is not gated); `drop_client` calls `devrpc_holder_gone` (D9; nothing to let go before P3). `monsrv.cc`
  asserts that `max_chunk`'s base64 and 512 bytes fit `MSG_SIZE`. No method is new, so `methods[]` and `not_offered` are unchanged (§4).
  Heap: devrpc.cc allocates nothing, heap_peak stays 50,276. Checks: `tests/devrpc` 6 checks (the members exactly, nulls on a base without
  them, escaping, the limits' arithmetic), `tests/monsrv` 148 (P1's and every D8 name -32012, `session/drive_status` through, the D9 hook
  once per end of the holder: close, broken connection, keep-alive, `monsrv_drop_client`, `monsrv_stop`, a handshake refusal; not for a busy
  refusal); negative controls, not committed, each failed: no D9 call (6 checks), `stream/` not gated (2), `session/drive_` as a prefix (2),
  another core_version (2), no limits (2), "" for null (2), a max_chunk past the buffer (the test 3, monsrv.cc's static_assert stops the
  build). `ci/lint.sh core:trx64u` green (the new check "the device methods of the monitor socket"); `pack_cor.sh --emu`: 433 lines, none
  missing either way; `emu_ops.py` checks `device` and `limits` (core and core_version the .cor's, the firmware's as `build` says, the canvas
  the stream's frame; packed at P1's commit before a doc-only amend, 4d991c40): `{"product":"C64 Ultimate","core":"TRX64U","core_version":"0.4.3-dev+4d991c40","firmware_version":"0.3.4-dev+2fa7d7f0",
  "firmware_git":"2fa7d7f","video":{...,"canvas":{"width":384,"height":272}}}`, limits as §3.9; P1's handshake checks, U45 and K11 pass.
  Not run: the 60 Hz canvas (the emulator runs PAL).
- **2026-12-20: P3 built** (streams). `devrpc.cc`: `stream/start` checks `kind`, `ip` (a name or an address, `A-Za-z0-9.-`), `port`
  (1-65535, default 11000 + id) and the 36 characters of `dest`, then calls `stream.start_to(id, "<ip>:<port>", 0)` and answers `{kind,
  dest, message}`; `stream/stop` calls `stream.stop(id)` and answers `{kind, stopped: true}`; an op's refusal is -32013 with its message;
  `devrpc_holder_gone` stops what the holder started and did not stop (D9). trxmon_rpc.c: the two rows in `methods[]` (so `ping` lists them)
  and `rpc_result` / `rpc_result_end` / `rpc_error` for devrpc.cc. `not_offered` had no row for `stream/` (it fell to "method not found"),
  so none is cut. Both names are in the gate list since P2. Heap: none (one bit per stream, static); heap_peak stays 50,276. Differences from
  the draft: `ip` refused with a character outside `A-Za-z0-9.-` and a bad `port` refused (the draft named neither); the op's messages as
  the code has them (§3.7). Checks: `tests/devrpc` 42 (P2's 6, then the op and its arguments for video and audio, the default port, the
  answers, 14 refusals before the op with no op called, the 36-character edge both ways, the op's refusal with and without a message, a base
  without the ops table, the holder's end stopping exactly the streams started and not stopped, once, and its log line when a stop fails);
  negative controls, not committed, each failed: no stop at the holder's end (3), the ids swapped (7), the refusal as -32602 (4), an unknown
  kind taken as video (5), no `dest` length check (1), the default port without the id (2), an empty `ip` taken (1), a start not remembered
  (3). `ci/lint.sh core:trx64u` green; `pack_cor.sh --emu` (bitstream fw-bit-c64u-2cb4558165227250, 4070f777): 433 lines, none missing
  either way; `emu_ops.py`'s stream check (the host address taken from the busy refusal): ping lists both methods, `kind` "debug" and no
  `ip` -32602; video to a UDP port of the host: 59,501 datagrams in 3 s, all 780 bytes with S24 §3's header (width 384, 4 lines, 4 bits,
  encoding 0, the last of a frame at line 268), 876 frames, 875 of them complete (68 datagrams); `stream/stop`: none 1 to 3 s after; audio:
  3,971 datagrams of 770 bytes in 3 s, the sequence without a gap, none after the stop; both started, then the holder's connection closed:
  none 1 to 3 s after (D9). P1's handshake, P2's ping, U45 and K11 checks pass. Not run: the board (P8's board test), NTSC (60 frames of
  240 lines).
- **2026-12-20: P4 built** (uploads). `devrpc.cc`: `upload/begin`, `upload/chunk`, `upload/end`, `upload/abort` as §3.10 now says, into
  `SvcCtx::core_folder("c64re")` (made at the first upload; no volume in our code), cleaned at each `upload/begin` (every file no medium holds;
  folders stay), the base64 decoded in place (`rpc_request` and `devrpc_req_t` take the text as writable), SHA-256 with the ring library's
  `trx_sha256.c`, the extension by content at `upload/end` (a rename), the open upload removed at the holder's end (D9). trxmon_rpc.c: the four
  rows in `methods[]`; `not_offered` had no `upload/` row. Heap: the open upload 236 bytes on the board (asserted as 232 and a pointer),
  heap_peak 50,512 (`app/toml_b.toml`); the folder's listing (16 x 264 = 4,224) only inside `upload/begin`, freed first. Differences from
  the draft (§3.10 fixed): the folder is named after the `.cor`'s file, not the core (`corefolder.cc`); the state is 236 bytes, not 324;
  `id` is "u<n>"; `n` counts on past the `<n>-` names left in the folder; a long name keeps its extension; a `name` with nothing after its
  last slash, a missing `size` or `data_b64` and bad base64 are -32602; a failed rename is -32013; no memory -32014. Checks: `tests/devrpc`
  107 (P3's 42, then begin's 8 refusals before anything is made and no folder; the folder made, the file, the answer, the listing freed
  before the upload's block; a second begin; chunk's refusals with no write: another id, the offset, max_chunk + 1, bad base64 three ways,
  no data; end before the last byte, the rest, end, the bytes; the cleanup keeping held files (either role, other case) and a folder,
  `n` past the folder's names; abort; every type by content (g64, g71, crt, the 8 disk sizes) and a size that is none; names (either slash,
  48 characters with and without an extension); a hash mismatch, a failed write and a failed rename each removing the file; the holder's
  end removing an open upload and keeping an ended one; a base without `list_long`); negative controls, not committed, each failed: no
  cleanup (3), held files not kept (33), no offset check (41), no max_chunk check (46), no past-size check (5), the holder's end keeping the
  partial file (1), no type by content (13), the hash not checked (2), a failed write keeping its file (1), `n` ignoring the folder (33), a
  long name losing its extension (1). `ci/lint.sh core:trx64u` green; `pack_cor.sh --emu`: 433 lines, none missing either way;
  `emu_ops.py`'s upload check: a PRG (13,002 bytes, 2 chunks) to `/Usb0/cores/trx64u/c64re/1-hello.prg` and a D64 named disk.bin (174,848
  bytes, 15 chunks) to `.../2-disk.d64`, both byte for byte on the host after ue2emu's `usb-sync`, the PRG removed by the D64's begin; a
  second begin -32013, a chunk out of order and one of 11,905 bytes -32602, size 0 and 8,454,145 -32013, a wrong hash -32013 with its file
  removed; drive A holding the D64 (mounted through REST), the later begins kept it; an upload left open at the holder's close removed (D9);
  P3's streams, P1's handshake, P2's ping, U45 and K11 pass. Not run: the board's SD card, an EasyFlash CRT of 8 MiB (P5 with the board
  test), a full medium. Open for P5: whether `plat_media` role 0 names a `.crt` that `crt.run` started from the folder (else the next
  `upload/begin` removes it while it runs).
- **2026-12-20: P1b built** (Alex's change of D8, after P4; a race C64RE measured). `monsrv.cc`: no method list (`monsrv_gated()`,
  `gate_refused` and its 512 tokens gone, `monsrv.h` without the list and `monsrv_json_esc`); `gate_close`: when `net.gated` is on and
  the holder's upgrade carried no accepted token, the poll pass sends the -32012 error (id null) and close 1008 and drops the holder (D9
  runs). `monsrv_poll` reads the holder and drops it when it is dead (close frame, FIN, error, the handshake timeout, the keep-alive, the
  gate) before `accept_one()`: in a pass where the holder's close and a new connection are both waiting, the new one gets the board instead
  of -32001 naming the holder that left. Heap: heap_peak 44,904 (40,036 + 236 + 24 + 4,608; `app/toml_b.toml`). `rpc.h`'s comments of
  -32012 and -32014 follow; -32014's only user is `upload/begin`. Checks: `tests/monsrv` 137 (the per-method tests gone; new: a tokenless
  holder held across polls with the gate off, then -32012 with id null and close 1008 in the next pass without a message, dropped, the
  holder's end once, nothing of it through after, the next client with the token in; a holder with the token stays when the gate comes on;
  without the gate every method through; the holder's close frame and a new connection in one pass: the old one's end once, the new one
  accepted with no refusal and its upgrade holding). Negative controls, not committed, each failed: the old order, accept before the read
  (2), no close when the gate comes on (9), close 1013 (1), -32011 for -32012 (1), a holder with the token closed too (61). `ci/lint.sh
  core:trx64u` green; `pack_cor.sh --emu`: 433 lines, none missing either way; the handshake, ping, stream, upload, U45 and K11 checks pass.
  Not run in the emulator: D8's close (§5: the gate is on before `emu_ops.py` can connect) and the race (the host test makes it).
- **2026-12-20: P5 built** (media and programs). `devrpc.cc`: `media/mount` (the type by content, which the extension must name; a disk by
  `drive.mount("drive_a", path, rw | ro)`, a cartridge by `crt.run(path)`; the SHA-256 in 4 KB pieces before the op), `media/unmount` (the cartridge
  by `c64.remove_cart` for role "cartridge", slot 0, or role "auto" while `plat_media` role 0 names one; else `drive.eject("drive_a")`),
  `runtime/run_prg` (`prg.run`, or `prg.load` with `run`), `session/load_prg` (`prg.load_reset`, `reset: true`); every result ends with `paused`
  and `pc` (trxmon_rpc.c `rpc_where`, new in rpc.h). trxmon_rpc.c: the four rows in `methods[]`; `not_offered`'s REST rows `media/`,
  `session/load_prg`, `runtime/run_prg` cut. The P4 question settled from the code and measured: `plat_media` role 0 names the `.crt` that `crt.run`
  started (§3.10 Cleanup), so the cleanup keeps a running cartridge; nothing in P4 changed. Heap: the hash's piece, 4,096, freed before the answer
  (asserted below `plat_dir`'s listing); heap_peak stays 44,904 (`app/toml_b.toml`'s comment gives 44,392 for the hash). Differences from the draft
  (§3.3 fixed): `bytes_b64` refused by all four methods; a file that cannot be opened -32602 (as the daemon's read errors); `write_protected` must be a
  boolean; the unit as the daemon reads it, compared with drive A's bus ID; a `.p00` read behind its header; a hash read that fails -32013, no memory
  for its piece -32014; `paused` and `pc` also in `runtime/run_prg` and `session/load_prg` (§3's rule). Checks: `tests/devrpc` 198 (P4's 107, then
  91: the op and its arguments for each type and both modes, the unit four ways and on bus ID 9, 13 refusals of `media/mount` with no op called, a
  failed hash read, no memory, the op's refusal; `media/unmount` seven ways and "auto" with a cartridge in; `run_prg` with `run` as a number and five
  texts, the `.p00`, 11 refusals; `load_prg` with the end address wrapping past $FFFF, 6 refusals; nothing held after); negative controls, not
  committed, each failed: no type by content (1), no extension check (1), the unit not compared with the bus ID (5), `write_protected` ignored (1),
  the hash over its first piece only (5), a refused mount as -32602 (2), "auto" without `plat_media` (1), `run` ignored (7), `load_address` not
  checked (1), no `paused`/`pc` (24), `bytes_b64` taken (3), the `.p00` header not skipped (1), `endAddress` without the -1 (2), the piece not freed
  (3). `ci/lint.sh core:trx64u` green; `pack_cor.sh --emu` (bitstream fw-bit-c64u-2cb4558165227250, 4070f777): 433 lines, none missing either way;
  `emu_ops.py`'s media check (test media made by the script, no game data): a BASIC file (10 POKE828,66:POKE829,67) by `runtime/run_prg`, "BASIC
  RUN", $033C reads 66 67 over the RPC; machine code at $C000, "g $c000 (default = load address)", its byte at $033C; the same with `run` "$C006",
  "g $c006", its byte at $033D and `debug/state`'s pc in its loop at $C00B; `session/load_prg`: the file at $0801, $033C 00 00 (not run), READY.,
  RUN typed on the keyboard ran it; a D64 with a directory on drive 8 (the base's `drive.drive_a.path`), LOAD"$",8 and LIST typed show
  `0 "U46 DISK        " U4 2A` and `1    "HELLO"            PRG`, the next `upload/begin` kept it, `media/unmount` emptied the drive; an 8 KiB
  cartridge (`test.bin`, renamed `.crt` by content) by `media/mount`: its cold start wrote "CRT" at $C000, the CPU sees CBM80 at $8004, the next
  `upload/begin` kept its file; `media/unmount` role "auto" took it out (READY., no CBM80), the `upload/begin` after removed the file; the
  refusals (`bytes_b64`, a missing file, unit 9, a PRG mounted, `run` "zz", `load_address` and `run` of `load_prg`) with -32602. Every result
  `paused: false`. Measured: `pc` read right after an op that resets is still the CPU's address before the reset (after `session/load_prg` $C00B,
  the loop of the program before; after the cartridge's `media/unmount` $801F, its loop): the base's hold and release have not run an instruction
  yet. P1-P4's checks, U45 and K11 pass. Not run: the board (P8), an EasyFlash CRT of 8 MiB, a d71/g71/d81 in the emulator (host test only), an
  extension that disagrees with the content in the emulator (`upload/end` names every upload by its content; host test).
- **2026-12-20: P6 built** (drives and machine). `devrpc.cc`: `session/drive_status` (reads the states only), `session/drive_power` (the
  setting "Drive" by `settings.set`; without `on` Disabled then Enabled), `session/drive_reset` (`drive.reset("drive_a")`), `session/reset`
  (`machine.warm_reset` for "soft", `machine.cold_reset` for "cold" and by default), `session/power` ("off" answered, then `machine.power_off`
  from `devrpc_poll` 200 ms later, called by `lib_monitor.cc`'s poll after `mon_serve`, its outcome logged). trxmon_rpc.c: the five rows in
  `methods[]`; `not_offered`'s REST rows `session/reset`, `session/power` and `session/drive` cut. Heap unchanged (44,904): nothing new is held.
  Differences from the draft (§3.4, §3.5 fixed): every result with `paused` and `pc` (§3's rule; `session/power` too, with `c64Cycles` as the
  daemon); `session/reset` refuses a `mode` other than "soft" and "cold" (the daemon takes any as cold); on trx64u both modes are the same reset
  (the core has no warm reset hook, so `boot_warm_reset` runs `boot_cold_reset`: the C64 held and let go, RAM kept), measured; `session/drive_power`
  refuses a non-boolean `on`, and a drive that stays off when switched on (no type: no ROM) with -32013; `session/drive_reset` answers `{device}`
  (no `powered`, `resetHeld`); `kinds` are the present type's; the power off waits 200 ms after its answer (the draft said "the next poll pass"),
  so the answer can leave before the network goes. The daemon's `session/drives`, `drive_stop`, `drive_type`, `drive_unit` are not served
  (§3.4). Checks: `tests/devrpc` 248 (P5's 198, then 50: the status with and without a disk, an image without a file, the three types' kinds, off
  by the setting and by no type, bus ID 10; `drive_power` on, off, the bare press from on and from off, three refusals, no type refused both ways,
  the op's refusal stopping the press at its first call; `drive_reset` and four refusals; `session/reset` four ways, four refusals, the op's
  refusal; `session/power` four refusals, "off" answered with no call, the poll before 200 ms (across the clock's wrap) calls nothing, at 200 ms
  `machine.power_off` once with its log line, a refused power off logged); negative controls, not committed, each failed: `powered` without the
  type (3), the status without the unit check (3), a 1571's kinds as a 1541's (1), the format not lowercased (1), the bare press without the off
  (3), a non-boolean `on` taken (2), a drive that stays off answered (2), `held` ignored (2), soft by `cold_reset` (1), any mode as cold (4), no
  `c64Cycles` (4), "on" as -32602 (1), the power off at once (2), the power off run again (1), the power off in the method (3), the setting's
  refusal as -32602 (1). `ci/lint.sh core:trx64u` green; `pack_cor.sh --emu` (bitstream fw-bit-c64u-2cb4558165227250, 4070f777): 433 lines,
  none missing either way; `emu_ops.py`'s drive and machine check: `session/reset` soft and cold, each after `POKE49152,77` typed: READY. again,
  $C000 still 4D, `c64Cycles` given; drive 8 a 1541 with kinds d64 g64, no disk, then a generated D64 mounted (`disk` its path, "d64");
  `drive_power` off: powered false, the setting "Drive" Disabled, LOAD"$",8 typed gives DEVICE NOT PRESENT; on: Enabled, LOAD"$",8 and LIST
  show the disk still in; the bare press: reinitialized; `drive_reset`: the drive powered with the disk, LOAD"$",8 loads; refusals (`mode`
  "warm", unit 9, `on` 1, `held`, `op` "on" -32013, "cycle"); `session/power` "off" answered, then the log `monitor: session/power off: Power
  off sent to the control module` (ue2emu's control module records it, the machine runs on, ping answers after). P1-P5's checks, U45 and K11
  pass. Not run: the board (P8), a 1571 or 1581 drive type in the emulator (host test only), a real power off (ue2emu's `run` does not act on
  it), the answer of `session/power` reaching the client before the board goes.
- **2026-12-20: held paths over 190 characters refused** (P6's report: a held path the base cannot name would be removed by the next
  `upload/begin`). `devrpc.cc` `HELD_PATH_MAX` 190 (the spec's 200 bytes with the NUL, less a drive spec's `unlinked `): `upload/begin` refuses
  with -32013 when the folder, the name and an extension of 4 pass it, before a file is made. `tests/devrpc` 263 checks (the first name that
  passes is refused, the ones before taken, nothing made); the negative control (no check) fails 35.
- **2026-12-20: SDK 0.6.8 pinned** (B1). `sdk.pin`: the release `sdk-0.6.8` of MultiCore's integration 4efa895a (their #454, T333; base 4.4,
  ABI 4), tarball SHA-256 as the release's SHA256SUMS, `VERSION` as the pin. For trx64u: the seven key and joystick members of `SvcIo`
  (api.md 4.15.20-4.15.25); a reset through `api->ops` lets go of nothing (4.15.20.1), so §3.5's release after `session/reset` is P7's.
  The rest between 2fa7d7f0 and 4efa895a that trx64u links: base 0.3.5, the partial cores gone from the base (T284; c64_basic links no
  `partition`), comments on whose account a linked library's calls go (T333 §6). Heap unchanged. `ci/lint.sh core:trx64u` green (monsrv 137,
  devrpc 263); `pack_cor.sh --emu` (bitstream fw-bit-c64u-2cb4558165227250, 4070f777): 433 lines, none missing either way; ping's
  `firmware_version` "0.3.5-dev+4efa895a"; P1-P6's checks, U45 (50) and K11 (25) pass.
- **2026-12-20: P7 built** (keys and joysticks, on B1). `devrpc.cc`: `session/type`, `session/key_down`, `session/key_up`,
  `session/release_keys`, `session/joystick_set`, `session/joystick_clear` (§3.2) through `SvcIo`'s members of base 4.4; the key ids and
  their matrix bits as the daemon's, at the index of the KERNAL 901227-03's decode tables (`$EB81`, `$EBC2`; read from the ROM); the text
  decoded from the request itself (mjson's `json_str` turns a `\u` escape above U+007F into `?`, so `£` would be lost); `session/reset`
  and the holder's end let go (`input_let_go`). trxmon_rpc.c: the six rows in `methods[]`, `rpc_cycles` for `c64Cycles`; `not_offered`'s
  last REST rows (`session/type`, `key_`, `release_keys`, `joystick_`, `pot_`, `screenshot`, `frame_indices`, `device/`,
  `runtime/swap_disk_and_continue`, `runtime/render_screen`) and their text ("media, machine and input are the Ultimate's REST API") gone.
  Heap: none (`heap_peak` stays 44,904); the taps that wait are static, 3,072 bytes in `.bss` (1,024 x 3) and 79 more of state, and the code
  with them makes the app image 10,304 bytes larger: the app's heap is 9,641,760 bytes (9,652,064 at the pin). Differences from the draft
  (§3.2 fixed): the base's queue holds 127 taps, so the taps that do not fit wait in `devrpc.cc` (1,024 at most, fed by `devrpc_poll`) and
  `session/type` answers when they are kept; more than 1,024 waiting -32015 (the draft named no code); a base without the members, or a host
  without the sources (`input_held` false), -32013 before the params; `joystick_clear` refuses `at_cycle` (§3's rule); a line of
  `joystick_set` that is not a boolean -32602; RESTORE is never in `pressed`; ticks at least 1 (0 would be the base's 2 and 1). D9 and the
  reset let go with `keys_release_all` and `joy_release_all` (only when this connection pressed or queued a key, or holds a line): the sources
  are shared and keep no state per caller (api.md 4.15.20.1), so that also lets go of what REST holds then. Checks: `tests/devrpc` 532 (263
  before, then 269: all 64 key ids pressed and let go with their bits; `PRINT 6*7\n` and the shifted characters with the left SHIFT; lower
  case, `\r`, `^`, `_`, `£` as `\u00a3` and as UTF-8; hold and gap in ticks for PAL and NTSC, 0, the largest; 15 refusals of `type` with
  nothing typed (characters without a key, surrogates, a broken UTF-8 byte, 1,025 characters, the ticks, no text); the queue full: taps held
  back, fed by the poll in order with a RESTORE, -32015 at 1,024 waiting; `pressed` in order without doubles; `release_keys`; the joystick
  bits, both ports, the refusals; a base before 4.4, no `io`, and a host without the sources: -32013, nothing called; the holder's end and
  `session/reset` letting go exactly what was pressed, once, not after a refused reset). Negative controls, not committed, each failed (28):
  row and column swapped (139 checks), no SHIFT (1), hold and gap swapped (2), ticks rounded down (29), a full queue ignored (7), 1,024 never
  refused (2), `keys_release_all` without a key pressed (5), no `joy_release_all` (2), no release at the holder's end (12), none after the
  reset (3), no `SVC_HAS` (10), no sources probe (11), RESTORE without its line (2), `key_up` RESTORE releasing (1), `release_keys` calling
  nothing (1), the joystick bits reversed (3), `joystick_clear` without a port on port 1 only (2), `\r` not RETURN (2), no `\u` decoding
  (4), `at_cycle` taken (2), 1,025 characters taken (1), a bad character typed in part (34), the poll not feeding (8), `pressed` with doubles
  (4), lower case refused (3), `£` not mapped (2), surrogates not joined (1); a first `SVC_HAS` control that dropped one of the seven checks
  passed (the other six still refuse a 4.3 table) and was replaced by dropping all seven. `ci/lint.sh core:trx64u` green; `pack_cor.sh
  --emu` (bitstream fw-bit-c64u-2cb4558165227250, 4070f777): 433 lines, none missing either way; `emu_ops.py`'s input check on the base's
  sources in ue2emu (MATRIX_KEYB and the joystick lines): ping lists the six methods, `session/screenshot` -32601 "method not found";
  `session/type` with the defaults `?CHR$(147)` and `PRINT 6*7`: the screen `PRINT 6*7` / `42` / `READY.`; 138 characters (the 64 whose
  screen codes are $00-$3F, twice, and 0-9, 2 + 1 ticks: more than the base's 127) in screen RAM from the cursor ($0478) as $00-$3F twice and
  $30-$39; a program copying CIA 1 ($DC00 with column 7 driven, $DC01) and counting NMIs: port 2 fire $6F, up and left $7A, port 1 down and
  right $DC01 $F5, cleared $7F/$FF; SPACE $EF, SPACE and Q $AF, Q $BF, `release_keys` $FF; RESTORE one NMI, `key_up` none more; SPACE and
  fire let go by `session/reset` (soft) and Q and down by the holder's end; the refusals (`{`, 10,000,000 cycles, `FOO`, `at_cycle`, port
  3). P1-P6's checks, U45 (50) and K11 (25) pass. Not run: the board (P8), NTSC ticks (host test only), a tap lost while the machine stands
  (api.md 4.15.20.3), REST and the RPC pressing keys at once.
- **2026-12-20: P8 docs.** The manual's chapter 6, section "Connecting C64RE" (`docs/manual/06-monitor.md`), rewritten to what is
  built, read in `monsrv.cc`, `devrpc.cc`, `trxmon_rpc.c` and `rpc.h` at 118e3958: the token (the UI service's, handed out once by `POST
  /v1/ui/grant` and kept in `ui.token` in the core's folder: MultiCore `coreapp/src/uiapp.cc` `token_path`, `uicore/uic_svc.cc` `do_grant`),
  the URL, the one holder, the refusals at the connection (-32010, -32011, -32012, -32001 with their closes) and the errors in answers, the
  holder's end (D9), `ping`, and one table per method group (streams, uploads with the folder, the cleanup and the 190 characters, media and
  programs, drives and machine, input); that C64RE uses this socket alone. The section's old text went: the per-method token refusal
  ("reading memory and registers works without it"), `?t=<token>` without `client=`, "C64RE sends it when `runtime_backend` was given the
  token". The chapter's banner says this section is trx64u's now; the line on media, reset and input points to it. `docs/board-tests-pending.md`
  §1d: 18 steps for Alex and the C64RE session on the board (the core as `/SD/cores/trx64u-u46.cor`), among them the joystick's lag ($DC00
  read at once and 20, 100, 200 ms after `session/joystick_set`); §1c (U24's REST rows) marked replaced by it, and U24's status points here. `software/trx64u/README.md`'s
  `monitor/` row names `devrpc.cc`. Found on the way, not changed (a code question, not docs): `media/unmount` with `role` "auto" and no
  cartridge in reads the unit as 8 (`drive_unit` takes a role that is not "driveN" as 8), so with the setting "Drive Bus ID" at 9-11 it is
  refused (-32602 "no drive there") instead of ejecting drive A as §3.3 says.
- **2026-12-20: `media/unmount` "auto" fixed.** Without a cartridge in, `role` "auto" now ejects drive A whatever its bus ID; it no longer goes
  through `drive_unit`. `tests/devrpc` 533 checks (bus ID 9, "auto", no cartridge: `drive.eject`); the negative control (the old path) fails.
- **2026-12-20: board test** (CI build 118e3958 as `/SD/cores/trx64u-u46.cor`, firmware 0.3.5-dev+4efa895a, PAL; C64RE's workbench on its
  branch for spec 923 held the board, the C64RE session drove §1d through it, Alex watched the screen; media synthetic). Passed:
  - Handshake: no `t=` -32010 and a wrong one -32011, close 1008, the board not held; with the token `ping` named the device (core
    0.4.3-dev+118e3958, canvas 384x272) and the limits. A second WebSocket while held: -32001 naming the holder's `client=` and address,
    close 1013 (the busy check comes before the token).
  - Streams to the socket's local address (no `stream_host`): in about 3 s video 11,689 datagrams, 172 frames, none incomplete or lost; audio
    858 packets, none lost.
  - Media: a D64 uploaded (174,848 B, 2.3 s; `upload/begin` 1.2 s with the cleanup), mounted (2.4 s), `LOAD"$",8` and LIST showed it; a PRG
    run (`BASIC RUN`, the program's border colour set), `load_prg` with `reset: true`; an 8 KiB CRT run (its loop at $800F) and removed
    (BASIC back).
  - Drive and machine: power off (`?DEVICE NOT PRESENT  ERROR` after a reset), on with the disk still in, `drive_reset`, both resets (about
    1 s each, the same reset).
  - Input: `PRINT 6*7` typed, 42 shown; SPACE down and up; joystick port 2 fire read $6F in $DC00 at 0, 20, 100 and 200 ms after the answer
    and $7F after the clear: no lag on the board (the 100-200 ms C64RE saw under ue2emu are the emulator's). Taps typed right after a reset
    are lost because the KERNAL clears its keyboard buffer while it starts (expected; C64RE waits 3 s).
  - Release with SPACE held and both streams running: no datagram on the old ports from 10 ms after, and the key let go.
  Open, C64RE's side: the immediate re-select on the board (the workbench forgot the token at release; Alex decided C64RE fetches it with
  the grant and keeps it per board). The device's half (the holder dropped before accept) is in the host test and in C64RE's emulator runs.
- **2026-12-20: done** (Alex: "U46 ist gut ... wenn dann ist es ein Fix im MCP mit dem Handshake und Auth mit Token. Du bist damit fertig").
  The immediate re-select on the board is left to C64RE (spec 923, its token store; 18 ms under ue2emu).
- **2026-12-21: the emulator check keeps its holder alive.** Integration run 50793005474 (e7e660f, after PR #60) failed in `u46_machine`:
  two typed lines with drive 8 off took more than 50 s of the machine's time without a call, the monitor dropped the silent holder
  (`KEEPALIVE_DEAD_MS`) and `session/drive_power` found the socket closed. `typed()` in `emu_ops.py` now takes the holder's Rpc and sends a
  `ping` every 5 s of the machine's time, as a client that holds the board does. The device was right; only the check changed.
- **2026-12-22:** in release v0.4.4 (`main` 5e9909e4, PR #61).
