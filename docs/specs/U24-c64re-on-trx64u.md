# U24 — C64RE drives trx64u as it drives trx64g: the Ultimate's REST shape in the base, the keys, the uploads, the token

**Status:** BUILDING 2026-11-29. §6 answered (D4, D5). Built: B1-B9 (MultiCore T268, merged as their #181) with the `/v1/info` fix
(their #184, SDK 0.6.2), T1-T4 (here), C1-C3 (C64RE branch). Pipeline green on 0.6.2 (run 46559760817, 2026-12-01; with U23's 60 Hz sync run 46711523329). Next: the merges
into integration and main (Alex, PR #12), whose pre-release `fw-main-<sha8>` MultiCore pins; the board test.
**Since U46 (2026-12-20):** C64RE drives trx64u over the monitor socket alone, with no REST, no bridge and no UDP ident
([U46](U46-c64re-native-rpc.md) D1, D6); its REST client, spec 922 and the bridge go on C64RE's side, the base's REST stays (U46 §8). The
monitor socket's per-method token refusal of T2 is gone (U46 P1b): under the gate a connection without the token is refused at the handshake.
U24's board rows are replaced by U46's (`docs/board-tests-pending.md` §1d).
**Repo:** TRX64U-MultiCore (the base: REST routes, the body path, the token check for libraries; one `fw/` branch that MultiCore reviews
and pushes, Alex merges); TRX64-Ultimate (the trx64u library: the monitor socket, two operations, the SDK pin, the board test);
C64ReverseEngineeringMCP (the token; its own spec, §4 "C64RE").
**Number:** U24 (registry: the TODO table in `TODO.md`).
**Origin:** Alex, 2026-11-28, after C64RE could not drive Wasteland on trx64u: *"Nachziehen bitte. Du darfst das SDK erweitern."*
(translated: "Catch up on it, please. You may extend the SDK.") The gap belongs to U18 (trx64u's application part on MultiCore's
SDK) and was not written into it.

---

## 1. The problem (read in the code, seen on the board 2026-11-28)

C64RE's `c64u` backend (C64RE spec 889) drives a C64 Ultimate through the device's REST on port 80 and one WebSocket to trxmon
(JSON-RPC, TCP 4312). Against trx64g (our fork of Gideon's firmware, `trx64/main` 0103c585) every call works. Against trx64u the base
(MultiCore's core application, SDK 0.6.0, source ca07a9ef; the REST files are unchanged up to integration 183799adc) answers:

- **every REST call 401.** The token gate of T192.1 sits in front of every route (`coreapp/src/rest.cc:534-539`, `uicore/uic_net.cc:37-45`);
  C64RE sends only `X-Password` (`src/runtime/c64u/rest.ts:47-48`). The base also checks `X-Password` when a network password is set,
  but answers 401 where trx64g answers 403 `{"errors":["Forbidden."]}` (`rest.cc:528-533`; fork `software/api/routes.h:324-335`).
- **`GET /v1/info` without the Ultimate's fields:** `{"api":1,"core":"TRX64U","version":"","app":...,"host":"","ops":...,"state":...,
  "events":...,"unique_id":...}` (`rest.cc:563-586`). No `trx64` block, so C64RE's `classifyIdent` calls it a stock device
  (`src/runtime/c64u/discovery.ts:40-52`). The UDP ident on port 64 is already in the Ultimate's shape with the `trx64` block
  (`coreapp/src/netsvc.cc:49-125`, `trx_io_ident()`, the port from `SvcNet::announce`, which the monitor library calls with 4312).
- **no `machine:input`, `drives`, `streams`, `machine:poweroff`, `runners:run_crt`, `apps` routes:** 404 "No such route". The alias
  table (`rest.cc:18-30`, MultiCore T104.1 Q2) has `machine:reset`, `:reboot`, `:readmem`, `:writemem`, `runners:run_prg`, `:load_prg`
  (PUT with `file=`) and the configs.
- **no upload:** `HTTP_BODY_MAX` is 1024 (`coreapp/src/httpreq.h:7`); a longer body is 413 (`httpreq.cc:133-134`), a chunked one 501
  (`:154-155`). A PRG is up to 64 KB, a disk image up to 800 KB, an EasyFlash CRT about 1 MB.
- **the resets ask first:** `machine.warm_reset` and `machine.cold_reset` are on the UI service's list of destructive operations
  (`coreapp/src/uiapp.cc:146-152`, MultiCore T192.1 Q1/D19a); an alias of one is refused with "asks for a confirmation first"
  (`rest.cc:392-395`), 409.
- **`runners:load_prg` is the wrong operation:** the alias names `prg.load`, which needs the argument `start` (refused without it,
  `coreapp/src/ops.cc:357-359`) and starts the program (`software/trx64u/base/c64core.cc:318-345`). Gideon's `load_prg` resets, loads
  and leaves the machine at READY with the BASIC pointers set (fork `route_runners.cc:94-162`, `c64_subsys.cc:993-1078`).
- **the monitor socket refuses what changes the machine:** while the base's token gate is on (state `net.gated`, `coreapp/src/libsvc.cc:540-545`)
  our monitor library refuses `monitor/exec`, `checkpoint/restore`, `transport/goto`, `mark/goto`, `runtime/reverse_step`,
  `ringbuffer/restore`, `snapshot/undump`, `media/*`, `sandbox/*` (`software/trx64u/monitor/monsrv.h:22-35`, `monsrv.cc:159-210`;
  D19a on the monitor socket, MultiCore T192 M1). The socket has no token. C64RE uses `monitor/exec` (run a loaded program at an address)
  and the checkpoint and transport methods.
- **trxmon itself is fine:** `ping` answers `runtime_version` "trx64-runtime/2" and `backend` "c64u" (`software/trx64u/trxmon/rpc.c:606-608`,
  `rpc.h:23`), which C64RE's `judgePing` asks for. It refuses input, media and machine methods with "media, machine and input are the
  Ultimate's REST API" (`rpc.c:1841-1855`); C64RE sends those to REST (`src/runtime/c64u/routing.ts:32-42`).

What the base already has, so U24 builds routes and not machinery:

- **The REST keyboard and joystick of trx64g.** The base links the vendored `host-app/software/io/usb/keyboard_usb.cc` with the
  T38 REST matrix (`restPress`, `restQueueTap`, `restReleaseAll`, `restSnapshot`, `keyboard_usb.h:135-147`), its 20 ms timer
  (`S_rest_timer` -> `tickRestOverlays`, `keyboard_usb.cc:471-478`) and `JoystickOutput`'s REST sources (`setRestPortNPersistent`,
  `armRestPortNOverlay`, `releaseAllRest`, `joystick_output.h:47-60`); all of them are in `lib/libtrxbase.a` of SDK 0.6.0 (`nm`). The
  USB keyboard merges with the REST matrix there (`keyboard_usb.cc:231-245`: the USB state, then the REST state ORed in); the two
  files differ from the fork's only by the T181 hotkey filter and the T228 R10 pad source (`diff`). `rawkeys.cc` and
  `CoreIo::matrix_keys` are for raw-key cores and `cbm_run`'s typed start, not the C64's USB keyboard.
- **The parser:** `vendor/gideon/software/api/input_api.h` and its host tests (`api/tests/input_api_validation_test.cpp`,
  `input_api_state_test.cpp`), byte for byte the fork's (0103c585), as are `route_input.cc`, `route_drives.cc`, `route_runners.cc`,
  `route_streams.cc`, `route_machine.cc`, `attachment_writer.h` in the same folder (compared 2026-11-28). They are the reference; only
  `input_api.h` is taken as it is.
- **The temp volume:** "Temp", a 16 MB FAT RAM disk the tempdisk library mounts on the monolith (`coreapp/src/tempdisk.cc`,
  `tempdisk_exports.cc:21-27`; linked by trx64u, `software/trx64u/app/toml_b.toml:60-64`), and the vendored FileManager's managed temp
  files (`create_temp_file`, `host-app/software/filemanager/filemanager.h:248`) that trx64g's uploads use (`attachment_writer.h:87,123`).
- **The operations:** `prg.run`, `prg.load`, `c64.run_crt`, `machine.read_mem`, `machine.write_mem`, `u64.power_off` (ours,
  `software/trx64u/base/lib_trx64u.cc:230-243`); `drive.mount(slot, path, mode rw|ro|unlinked)`, `drive.eject`, `drive.reset`,
  `drive.set_power` and the states `drive.drive_a.path|image|mode` (the drive library, `coreapp/cores/cbm1541.cc:68-73, 444-462`);
  `stream.start_to(id, dest "host[:port]", stop_after)` and `stream.stop(id)`, default port 11000 + id (`coreapp/src/netops.cc:230-237, 365-367`).

## 2. Decisions (Alex, 2026-11-28; not reopened)

- **D1 (auth, option 1):** C64RE learns the token. `runtime_backend` takes a `token`, kept in memory only like the password, sent as
  `X-Trx-Token` on every REST call (probe, bridge, streams, start-monitor). The token gate of trx64u stays as built.
- **D2:** the routes in the Ultimate's shape go into the base (the SDK, MultiCore's repository, one `fw/` branch: MultiCore reviews and
  pushes, Alex merges). Each route names an operation as the alias table does; what is core-specific is an operation of our trx64u
  library (as `machine.read_mem` is). Uploads get a body path that streams into a temporary file on the device.
- **D3:** parity. Everything C64RE's `c64u` backend does with trx64g works with trx64u: keys, joystick, PRG/CRT/disk upload and run,
  drives, reset/reboot/poweroff, the video/audio streams for screenshots, ident/probe/select. Done means end to end on the board; a
  part not built is a decision of Alex's, listed here (§6), never left out silently.
- **D4 (Q1, option a):** the token counts as the person's consent. A token holder's Ultimate routes (`machine:reset`, `:reboot`)
  and a monitor connection with a valid token run unasked; `/v1/ops/...` and the menu keep asking (MultiCore D19a). MultiCore
  records it against D19a (T268 D2). It covers every row of the alias table (`configs:reset_to_default` and `machine:reload_roms`
  too): Alex's choice was "REST and the socket without asking".
- **D5 (Q2, option b):** the six things C64RE does not send are built too, as trx64g has them: mouse events in `machine:input`
  (the fork's `rest_mouse_queue.h` path), `multipart/form-data` uploads (the file part and its name, as the fork's routes take them),
  chunked request bodies (as the fork's `httpd/c-version/lib/http_protocol.c`), `GET /v1/version` (`{"version":"0.1"}`), the IEC
  file system (`softiec`) and printer entries of `/v1/drives` from what the core has (as `IecInterface::info` lists them), and the
  image types d64/g64/d71/g71/d81 on a drive as far as the drive library and the bitstream take them (on the same bitstream, the
  same answer as trx64g's).

## 3. The contract, route by route

The client is C64RE as it is (spec 889's code; the fields it reads are the ones named). C64RE treats every status below 400 as
success and builds its error text from `errors` (`rest.ts:61-80`); it special-cases 403 (password), 423 (locked, and "already running"
for start-monitor) and 404 (start-monitor). Every answer of a U24 route carries `"errors":[...]`, empty on success, as trx64g's do
(fork `routes.h:88-106`); the base's own fields may come beside it. Status codes follow the operation's result (`svc_http_status`,
`coreapp/src/svc.cc:85-98`) unless a row names one.

| # | Request (as C64RE sends it) | What C64RE reads | trx64g (fork 0103c585) | trx64u today | Builds |
|---|---|---|---|---|---|
| 1 | UDP 64: `json<nonce>` | the address; `your_string` = nonce (`discovery.ts:85-104`) | `socket_dma.cc:531-668`: product (versioned), firmware/fpga/core version, hostname, menu_header, your_string, password_protected, unique_id, `trx64` | same shape, `trx64` with `rpc` (`netsvc.cc:49-125`) | nothing; board test |
| 2 | `GET /v1/info` | `trx64.core` = "TRX2", `trx64.rpc` number > 0 (monitor), `trx64.board`, `caps`; `product`, `firmware_version`, `git_commit_hash`, `hostname`, `password_protected` (`discovery.ts:40-52`, `c64u-backend.ts:187-204`, `backend.ts:347-351`) | `routes.cc:199-264`: `product` (bare name), `firmware_version`, `git_commit_hash`, `fpga_version`, `core_version`, `hostname`, `unique_id`, `ethernet_mac`, `wifi_mac`, `trx64 {core, caps, board, rpc}`, `errors` | base fields only (`rest.cc:563-586`) | B2 |
| 3 | every REST call: `X-Password` when set; `X-Trx-Token` (D1) | 403 = "wants its password" (`rest.ts:71`, `backend.ts:340`) | 403 `{"errors":["Forbidden."]}` on a wrong password (`routes.h:324-335`); no token | password and token both 401 `{"code","msg","more"}` (`rest.cc:528-539`) | B2 (password 403 with `errors`; token 401 with `errors`), C1, C2 |
| 4 | `POST /v1/machine:input`, `Content-Type: application/json`, `{"events":[1..64]}`; keyboard `{"kind":"keyboard","inputs":[names],"transition":"tap"|"press"|"release"}`, joystick `{"kind":"joystick","port":1|2,"inputs":[up,down,left,right,fire],"transition":...}`; batches sent one after another (`c64u-backend.ts:683-751`, `rest-map.ts:15-114`) | status only | `route_input.cc:821-921` over `input_api.h`: whole batch checked first (400 `events[i]: ...`), then applied in order; taps queued (key 2 ticks of 20 ms down, 1 up); press/release persistent; `restore` only as tap; menu open: keys go to the menu (`route_input_menu.h`); answer 200 with the GET shape; body at most 4096 bytes | 404 | B3 |
| 5 | `GET /v1/machine:input` | never called | `{"keyboard":{"inputs":[]},"joysticks":[{"port":1,"inputs":[]},{"port":2,...}],"mouse":{...},"errors":[]}` (`route_input.cc:745-765`) | 404 | B3 |
| 6 | `PUT /v1/machine:reset` (C64RE's soft reset), `PUT /v1/machine:reboot` (its default); then the streams are started again (`c64u-backend.ts:974-977`) | status only | `route_machine.cc:97-140`: reset, or `start_cartridge(NULL)`; both clear the REST keys, joystick and mouse (`:101-106, :131-136`); 200 after the reset | alias -> `machine.warm_reset` / `machine.cold_reset`, refused as destructive (409) | B7 (Q1) |
| 7 | `PUT /v1/machine:poweroff` | status only | `route_machine.cc:209-215` | 404 | B7, T3 |
| 8 | `POST /v1/runners:run_prg` and `:load_prg`, body = the PRG with its load address, `application/octet-stream`, `Content-Length`; timeout 120 s (`rest.ts:51-56`, `c64u-backend.ts:761-778`) | status only | body into a temp file (`attachment_writer.h`), then `start_prg`: reset, DMA load at the file's address, RUN (`run_prg`) or READY with the BASIC pointers set (`load_prg`); 200 after the load; 404 no file | PUT alias only (`file` -> `path`); POST 413 / 405; `load_prg` -> `prg.load` (wrong, §1) | B1, B4, T3 |
| 9 | `POST /v1/runners:run_crt`, body = the .crt (`c64u-backend.ts:832`) | status only | temp file, `load_crt`, reset into the cartridge; 415 bad signature, 412/501 unsupported (`route_runners.cc:182-221`) | 404 (`c64.run_crt(path)` exists) | B1, B4 |
| 10 | `GET /v1/drives` | `drives[]` of one-key objects; `d.a`/`d.b`: `enabled` (=== true), `bus_id`, `type`, `rom`, `image_file` (non-empty = mounted), `image_path` (`c64u-backend.ts:660-669, 809-813`) | `route_drives.cc:19-54`: `{"drives":[{"a":{...}}, {"IEC Drive":{...}}, {"Printer Emulation":{...}}],"errors":[]}`; no `b` on our bitstream (`CAPAB_DRIVE_1541_2` = 0x4 is not in c64_basic's capability word, `designs/c64_basic/top.v:626`, `28'h5E40202`) | 404 | B5 |
| 11 | `POST /v1/drives/{a,b}:mount?type=d64|g64|d71|g71|d81&mode=readwrite|readonly`, body = the image (`c64u-backend.ts:798-801`; unit 8 = a, 9 = b) | status only | temp file without extension, so `type` decides; `mode` readwrite (default), readonly, unlinked; 400 invalid drive/type (`route_drives.cc:109-156`); a 1541-only drive refuses 1571/1581 types (`drive/c1541.cc:905-911`) | 404 (`drive.mount` exists) | B1, B5 |
| 12 | `PUT /v1/drives/{x}:remove`, `:on`, `:off`, `:reset` (`c64u-backend.ts:892, 962-969`) | status only | `route_drives.cc:163-365`, `{"errors":[]}` | 404 | B5 |
| 13 | `PUT /v1/streams/{video,audio}:start?ip=<host>:<port>` (the colon unescaped; ports 11000/11001), `:stop`; 15 s / 3 s (`c64u-streams/control.ts:91-131`) | status only; then UDP from the device's address: video 780-byte packets (384 wide, 4 lines, 4 bpp), audio 770 bytes (`c64u-streams/wire.ts:21-77`) | `route_streams.cc:38-100`: `ip` required, default port 11000 + id, 404 unknown stream / unresolved host, 500 no interface; packets made by the gateware (`udp_stream.v`, `udp_audio.v`) | 404 (`stream.start_to` and `stream.stop` exist; same gateware) | B6 |
| 14 | `PUT /v1/apps:run_file?app=...&action=serve`, `PUT /v1/apps/trxmon:run?action=serve`: only when `trx64.rpc` is missing (`start-monitor.ts:32-60`) | 2xx started, 423 "already running", 404 not there | `route_apps.cc`: trxmon is a firmware task, no app: `apps/trxmon:run` 404 | 404 | B7 |
| 15 | WebSocket `ws://<host>:<trx64.rpc>/?av=0`, JSON-RPC 2.0 (`rpc-link.ts:46`); `ping`, `debug/*`, `checkpoint/*`, `monitor/exec`, `mark/*`, `transport/*` (`routing.ts:11-22`) | `ping.runtime_version` ".../2", `ping.backend` "c64u", `capabilities` | trxmon, no gate | trxmon's `rpc.c` in the monitor library; machine-changing methods refused while `net.gated` | B8, T2, C1 (Q1) |

Contract points that hold for every row:

- **Bodies.** A body is read by its `Content-Length` or chunked (D5). Uploads are raw (`application/octet-stream` or none) or
  `multipart/form-data` with one file part, as trx64g takes them (D5). trx64g ignores write errors and truncates an upload that does not
  fit (`attachment_writer.h:134-139`); the base does not take that over: a body larger than the free space of Temp is 413 before it is
  read, a failed write is 507 and the file is removed.
- **Temp files.** One managed temp file per upload (`create_temp_file("upload", "upload.<ext>")`, the FileManager's cleanup as on
  trx64g, at most its count of managed files). A mounted image or a cartridge that lives in Temp is gone at power-off, as on trx64g.
- **Input state on reset.** A successful `machine:reset` or `:reboot` releases every REST key, joystick line and mouse button
  (`restReleaseAll`, `releaseAllRest`), as `route_machine.cc` does.
- **The menu.** While the base's menu is open, keyboard events of `machine:input` drive the menu as trx64g's do (`route_input_menu.h`);
  joystick events still go to the lines.
- **Answers after the work.** A run, load, mount or reset answers when the operation has returned (C64RE then reads `debug/state`
  over the socket). `prg.run` and `prg.load` queue a job (`c64core.cc:318-350`); their answer comes when the job is queued, the RUN
  follows. trx64g answers once the file is in RAM and the machine resumed; its boot cartridge types RUN after the answer
  (fork `c64_subsys.cc:993-1078`), so C64RE already copes with a program that starts after the 200.

## 4. Parts

Each part is one commit. Order: B1-B9 (one `fw/` branch, B9 the SDK release), then T1-T4 here and C1-C3 in C64RE, then the board test.

### Base (TRX64U-MultiCore, branch `fw/u24-ultimate-rest` from `integration`)

The MultiCore specs the branch references: **T104.1** (D3, Q2, Q8: the REST adapter, the alias table, `rest.*`, `restsrv.*`, `svc.*`;
done), **T192.1** (D-G, S2, S16: the token gate `uic_gate`; Q1 / D19a: destructive operations over REST; done), **T192 M1** (D19a on the
monitor socket), **T228 R21** (trx64u does what TRX64-Ultimate's firmware does, "never asked again"), **T239.3** (the SDK, `api.md`,
`base_api`). MultiCore records the work under its own number on its side.

- **B1 — the body path.** After the head, the transport asks the application where the body goes: nowhere (today, every route but
  the ones below), into a heap buffer up to a cap the route names (`machine:input`: 4096 bytes and 400 above it, trx64g's cap and answer; the
  review of 2026-11-28 took it back from 16 KB / 413), or into a managed temp file on Temp (the upload routes of B4, B5). 413 when
  `Content-Length` is above the cap or the free space; 507 and the file removed on a write error; the per-`recv` timeout stays 5 s;
  the start gate and the host application (`hostapp/webnet.cc`, which gets no sink) unchanged. Chunked bodies and
  `multipart/form-data` (one file part, its file name) as trx64g takes them (D5). `HttpReq` keeps its 1024-byte inline body
  for everything else. Files: `coreapp/src/httpreq.h/.cc`, `nettransport.h/.cc`, `restsrv.cc`, `rest.h/.cc`.
- **B2 — `/v1/info`, `/v1/version` (D5) and the refusals in the Ultimate's shape.** One builder of the identity fields for UDP 64 and `/v1/info`
  (out of `netsvc.cc`'s ident task): `/v1/info` adds `product` (the bare name, `getProductString`), `firmware_version`,
  `git_commit_hash`, `fpga_version`, `core_version`, `hostname`, `ethernet_mac`/`wifi_mac` as trx64g, `trx64` (`trx_io_ident()`),
  `errors` to its own fields (none collides). The password refusal is 403 `{"errors":["Forbidden."]}` as trx64g's (T228 R21); the token
  refusal stays 401 and carries `errors` beside `msg`. Files: `rest.cc`, `netsvc.cc/.h`.
- **B3 — `machine:input`.** POST and GET as row 4/5: `input_api.h` parses (taken unchanged), the apply part of `route_input.cc` is
  ported onto `system_usb_keyboard`'s `rest*` calls and `JoystickOutput`'s REST sources under one mutex (provenance row: derived from
  the fork's `route_input.cc`, GPL-3.0); the menu path as `route_input_menu.h`. Mouse events per D5. Files: new
  `coreapp/src/restinput.cc/.h`, `rest.cc`, `PROVENANCE.md`; the two vendored host tests join `tests/coreapp`.
- **B4 — runners.** `POST` (body to temp file, its path as `path`) and `PUT` (`file` -> `path`) for `run_prg` -> `prg.run`, `load_prg` ->
  `prg.load_reset` (T3; the row naming `prg.load` goes), `run_crt` -> `crt.run` (a generic name as `prg.run`, registered by trx64u in T3: no D24 ledger exception for a C64 name in the
  base). The alias row learns the body kind. Files:
  `rest.cc` (table, `serve_alias`), `rest.h` (`RestAlias`).
- **B5 — drives.** `GET /v1/drives`: one `{"<letter>":{...}}` per drive slot of the core, all six fields from the drive library's states
  and settings (`enabled`, `bus_id`, `type` "1541", `rom`, `image_file`, `image_path`; a value not known is `""` or false, a field is never
  left out). `POST`/`PUT {letter}:mount` -> `drive.mount(slot, path, mode)` (`readwrite`->`rw`, `readonly`->`ro`, `unlinked`; `type` is the
  temp file's extension; a type the drive library does not take is refused with its reason, ≥ 400 as trx64g's 1541-only drive);
  `:remove` -> `drive.eject`, `:on`/`:off` -> `drive.set_power(1|0)`, `:reset` -> `drive.reset`. A letter without a drive: 400
  "Invalid Drive". The `softiec` and printer entries and the d71/g71/d81 image types per D5. `RestAlias` learns fixed arguments and
  value maps. Files: `rest.cc/.h`.
- **B6 — streams.** `PUT /v1/streams/{video,audio,debug}:start?ip=` -> `stream.start_to(0|1|2, ip, 0)`, `:stop` -> `stream.stop`; 404
  for another name. Files: `rest.cc`.
- **B7 — machine and apps.** `PUT /v1/machine:poweroff` -> `machine.power_off` (T3). `machine:reset` and `:reboot` per D4 (every alias row runs unasked for a token holder), and
  they release the REST input on success. `PUT /v1/apps:run_file` and `/v1/apps/{id}:run`: 423 `{"errors":["the runtime service
  runs already (part of the core)"]}` while a runtime port is announced, else 404. The comment above the alias table (`rest.cc:13-17`:
  readmem/writemem have no registering core "yet") is stale: trx64u registers both (`lib_trx64u.cc:234-235`); fixed here. Files: `rest.cc`.
- **B8 — the token for libraries.** `SvcNet::token_ok(const char *t)` (appended; base API 4.1): true when `t` is the UI service's token
  (`uic` `token_matches`), false otherwise. Files: `coreapp/src/svctab.h`, `libsvc.cc`, `uicore/uic.h/uic_net.cc`, `libfmt.h`
  (`U2A_BASE_MINOR`), `version.toml` (`base_api`), `api_lock.toml`, `app/sdkpkg/api.md`.
- **B9 — the SDK release.** `api.md` and the README's "What is new" name the routes and `token_ok`; MultiCore's TODO/spec rows by their
  rules; the release published (`sdk-<x.y.z>-<sha8>`).

### trx64u (this repository, branch `u24-c64re`)

- **T1 — SDK pin** to B9's release (`software/trx64u/sdk.pin`, `fetch_sdk.sh --release`, `build.sh`'s checks). If the pin crosses base
  4.0 here, the monitor's port goes through `SvcNet::announce` (`monsrv.cc:509`; U23's branch has it already).
- **T2 — the monitor socket's token.** `monsrv.cc` reads `t=<token>` from the upgrade's query (`trxmon/ws.h:18`, the path keeps it),
  checks it once with `token_ok` and keeps the answer for the connection; `gate_refused` lets a connection with a valid token through
  (Q1). The refusal text names `t=`. Comments of `monsrv.h:22-24` and `monsrv.cc:159-160` follow. A host test of the gate (none exists).
- **T3 — three operations.** `crt.run(path)`: the function of `c64.run_crt` under the generic name the base's `runners:run_crt` names. `prg.load_reset(path)`: reset, DMA load at the file's address, BASIC pointers as after LOAD, READY, no run
  (Gideon's `RUNCODE_DMALOAD`); `machine.power_off`: the function of `u64.power_off`. Files: `base/lib_trx64u.cc`, `base/c64core.cc`.
- **T4 — docs.** This spec's status, the TODO row, `docs/board-tests-pending.md`, `BOUNDARY.md` where it lists base calls.

### C64RE (C64ReverseEngineeringMCP; not written from here)

Spec 889 ("A second backend: the C64 Ultimate") is BUILT and says the RPC port has no auth (889:92-93); the token is new work, so C64RE
needs a new spec (next free number 922 on 2026-11-28, `specs/README.md:8-9`).

- **C1 — the token.** `runtime_backend` input `token` (`src/server-tools/runtime-backend.ts:20-33`), kept in memory beside the password
  (`rememberPassword`, the bridge's stdin, `launch.ts:26-31, 210-226`); `X-Trx-Token` in `UltimateRest.request` (`rest.ts:47-48`, which
  covers probe, info, bridge and streams) and in `httpRestCaller` (`c64u-streams/control.ts:150-160`); `t=<token>` in the WebSocket URL
  (`rpc-link.ts:46`). A token given to `select` reaches a bridge that runs already (today `setPassword` has no caller, `launch.ts:183-191`).
- **C2 — 401.** "The device wants its token (X-Trx-Token)" in `rest.ts` and as the probe's outcome (`backend.ts:337-342`); 403 stays the
  password.
- **C3 — benches.** `scripts/lib/fake-ultimate.mjs` learns a token mode (401 without it, the WebSocket refuses gated methods without
  `t=`); `smoke:889` gets a group for it. One `machine:input` request stays under 4096 bytes (trx64g's cap, `route_input.cc:36`):
  64 events with long names exceed it today.

## 5. Tests

- **Host benches (MultiCore):** `tests/coreapp/run.sh`: `test_rest.cc` grows by every row of §3 (status, `errors`, the operation and
  arguments each route calls); a new body bench (the head and the body split at every byte, the caps, 413, 507 on a full Temp, chunked
  501, multipart 415); the input route against `input_api.h`'s two vendored tests and a route test (whole batch refused on one bad event,
  reset releases). `tests/uicore/run.sh`: `token_ok`. `tests/hostapp/run.sh` (`test_webnet.cc`): the host application unchanged by B1.
- **Here:** the monitor gate's host test (T2); lint and apptests as for every trx64u change; `pack_cor.sh --emu` (ue2emu READY).
- **C64RE:** `npm run smoke:889`, `smoke:889-bridge`, `smoke:889-streams` with the token mode; `e2e:889-ue2emu` against trx64u's image
  where ue2emu serves its network.
- **Board (trx64u `.cor`, Alex):** in C64RE `runtime_backend list` finds the board (ident), `probe` without the token says it wants one,
  `select` with it classifies "monitor"; type `PRINT 1+1` into BASIC; upload and run a PRG; `load_prg` leaves READY; run an EasyFlash
  CRT from upload; mount a D64 from upload and `LOAD"$",8`; joystick port 2 in a game; a screenshot from the video stream; reset and
  reboot; power off. Then Wasteland: SPACE in the intro, S and R on the title screen, a new save is created. The same list once on
  trx64g after C1-C3 (the token is not sent there).

## 6. Open questions for Alex (one at a time)

1. **Answered (D4, option a).** **Does the token count as the person's consent?** MultiCore's D19a asks on the screen before a destructive operation runs over REST,
   and the monitor socket refuses machine-changing methods while the gate is on. trx64g asks nothing. (a) A token holder's Ultimate
   routes (`machine:reset`, `:reboot`) and a monitor connection with a valid token run unasked; `/v1/ops/...` and the menu keep asking.
   (b) Only the monitor socket; the resets ask (C64RE's reset waits for a key on the board). (c) Neither (C64RE cannot restore a
   checkpoint or run at an address on trx64u). Recommendation: (a), it is what parity needs; MultiCore records it against D19a.
2. **Answered (D5, option b).** **What stays out of U24?** C64RE sends none of these: mouse events in `machine:input`, multipart uploads, chunked bodies,
   `GET /v1/version`, the IEC and printer entries of `/v1/drives`, a 1571 on drive A. (a) Out, each answered with a ≥ 400 that names
   it, listed in the TODO row. (b) In, as trx64g. Recommendation: (a).

## 7. Status and history

- **2026-11-28: spec written.** The gap was found that day: C64RE could not select trx64u to drive Wasteland (401 on every call, no
  `trx64` in `/v1/info`, no input or upload routes). U18 moved trx64u onto MultiCore's SDK without C64RE's REST contract. Read: the
  base at SDK 0.6.0 (ca07a9ef) and MultiCore integration 183799adc, the fork at 0103c585, C64RE's `c64u` backend, our monitor library.
  Found on the way: the REST keyboard and joystick of trx64g are in the base already; `runners:load_prg` names the wrong operation;
  the monitor socket's gate; trx64g's own 4096-byte input cap; the trx64g tap timing is 40 ms down / 20 ms up (the 60/40 ms constants
  of `route_input.cc:170-172` are only used by `tap_live_keyboard_matrix`, which nothing calls).
- **2026-11-28: T3 built.** `crt.run` and `machine.power_off` are second names of `c64.run_crt` and `u64.power_off`;
  `prg.load_reset` is a new job kind `J_PLACE` in `c64core.cc`: reset, the file placed as "Run PRG" places it (BASIC at $0801
  relinked, pointers set), the device id poked, READY, nothing typed. `ops_trx64u.txt` lists the three. Local build against SDK
  0.6.0 (bbf383ec): app links, `trx64u.cor` packs and passes cor_pack's checks; the emulator's operation check (`--emu`) runs in CI.
  C64RE's side (C1-C3) is spec 922 there, built on its own branch with its smokes green. The base (MultiCore T268): B1 body path,
  B2 info/version/refusals, B4 runners built on `fw/u24-ultimate-rest`; D4 covers every alias row, `runners:run_crt` names `crt.run`
  (no D24 ledger exception).
- **2026-11-28: the base built (T268 B3, B5-B9) and reviewed; T2 and T4 built.** MultiCore's branch has B5 drives, B6 streams, B8
  `SvcNet::token_ok` (base API 4.1), B3 `machine:input` (keyboard, joystick, mouse; the base had never pointed `Keyboard_USB` at the key
  matrix, the first request does), B7 (the token is the consent for every alias row, `machine:poweroff`, reset and reboot release the
  REST input, the apps rows 423/404), B9 (api.md 5.7, SDK 0.6.1). The review matched two answers to trx64g: the `machine:input` cap
  (4096, 400 `JSON body is too large.`) and the stream names without case. Kept and listed in T268 §5: `PUT drives/a:mount` with a
  `type` that is not the file's extension is 400 (the drive library reads by extension; D5's "as far as the drive library takes
  them"; an upload is named after `type`); a stream start without `ip` is 400 naming `dest` (trx64g's route does not check `ip`); a
  typed script (`c64.type_script`, the matrix) and REST keys at the same time: the last writer wins (the runners type through the
  keyboard buffer, not the matrix). T2: `monsrv.cc` takes `t=` of the upgrade's query, asks `token_ok` once per connection
  (`SVC_HAS`: a base before 4.1 has no `token_ok`, the gate stays shut), `gate_refused` lets that connection through, the refusal
  names `t=<token>`; host test `tests/monsrv` (41 checks; both negative controls, no `c->tok` in the gate and a token taken without
  asking, fail as they must), run by `ci/lint.sh core:trx64u`. T2 needs T1: SDK 0.6.0's `SvcNet` has no `token_ok`, so this branch
  builds only on 0.6.1. Built here against a local SDK 0.6.1 packed from MultiCore's branch (bd3d3c67, `make sdkbase`,
  `sdk_pack.sh`) with a temporary pin in a scratch copy: `trx64u.cor` 3913363 bytes, cor_pack's checks pass. T4: this file, the TODO
  row, `docs/board-tests-pending.md` (1c), the manual's monitor chapter (the token on 4312); `BOUNDARY.md` is the measurement of
  2026-11-22 and lists no `SvcNet` call by name: unchanged.
- **2026-11-29: T1, the pin.** MultiCore's #181 merged (integration 6802cbfd, green), SDK 0.6.1 released as `sdk-0.6.1-6802cbfd` in
  their builds repository. `sdk.pin` takes it (base 4.1, ABI major 4; tarball sha256 6b0ce1b8...). The branch is rebased onto our
  integration (U20 F-b, no conflicts); it carries U18's base 4 and U23. Here: `fetch_sdk.sh` and `build.sh --check` pass, `build.sh`
  builds `trex_crt.u2a`, `ci/lint.sh core:trx64u` passes (reverse lint, rtl_check, the monitor gate 41 checks). The `.cor` comes from
  the pipeline of the push (artifact `deliver-trx64u`); its sha256 and size go to MultiCore's `release/imports/trx64u.pin`.
  The first pipeline (7f1ceeb) stopped in pack_cor: SDK 0.6.1 carries MultiCore's T273 (#182), whose D4 gives every core's Input tab the
  same task names, and `descrec.py` refused ours (`menu.pad_map_port` labelled "Map USB controller buttons"). The label is now "Map
  buttons, port 2" (`base/menu.toml`); record 6 compiles and `pack_cor.sh` packs and checks the .cor here (3,904,582 bytes) with that
  run's bitstream.
- **2026-11-29: T1, SDK 0.6.2.** The second pipeline (2809c14) stopped in the emulator's operation check: the body of `GET /v1/info`
  was no JSON (`Expecting ',' delimiter`). B2's `rest_ident` cut the closing brace of the last member (`trx64`) together with the
  object's own. MultiCore's #184 (`rest_object_members`, a host test of the render's shape) merged as integration 64bc8486 and was
  released as `sdk-0.6.2-64bc8486`; `sdk.pin` takes it (API headers as 0.6.1, base archive 7f4b791b...). Here: `fetch_sdk.sh`,
  `build.sh`, `ci/lint.sh core:trx64u` (the monitor gate 41 checks), record 6 (62,060 bytes) and `pack_cor.sh` with the same bitstream
  (3,904,798 bytes, checked) pass. MultiCore's pin takes the GitHub pre-release of our main (`RELEASE=fw-main-<sha8>`, the asset
  `trx64u.cor`, its sha256 and size): `ci/imports.py` reads RELEASE before PACKAGE, and no workflow sets the URL the PACKAGE form needs.
- **2026-11-29: the monitor's heap budget.** The pipeline on 0.6.2 (0bc824b) passed `/v1/info` and stopped at the ping on TCP 4312: the
  base refused the monitor's gate tokens (`10240 bytes asked with 40004 held, over its declared heap peak of 50240`). T2's `tok` made
  `Client` 4 bytes longer; the TOML B's `heap_peak` was exactly the old holder plus the gate's tokens. It is now 50244, with what it is
  made of beside it. The host test of the gate does not run against the base's budget, so it could not see this.
  The next pipeline (cda910a) passed the ping and stopped at the list of operations: the base of 0.6.1/0.6.2 (MultiCore's T259 P5 /
  T235 D4) has `picture.apply` 0-10 (was 0-9) and the new `analog.apply` 0-3. `base/ops_trx64u.txt` takes both (418 lines, the same set
  as the running app's list).
- **2026-12-01: green with sims.** Run 46302101566 (8438e6f) was green without the benches. Two fixes came from U26's runs on top:
  U23's `pixlayer` (red since `e1976fc`: the A/V pair as two fetch jobs, e50aee6) and the sims timeouts on GitHub's runner
  (`CI_SIMS_TMO_PCT` 150, text_geom alone; fef6947, 7ae6396). Run 46559760817 green with sims tier 2: c64_basic WNS +0.005 ns,
  28,504 LUT (87.4 %).
- **2026-12-01: U23's six vsync lines at 60 Hz** (f286b9e, MultiCore T259 D27) and the placement fallback (5b39924). The bitstream
  came from U27's Hetzner run 46702376841 (same gateware key `c64u-3db636b51bf15e4f`: c64_basic WNS +0.050 ns, 28,605 LUT); run
  46711523329 fetched it and went green (benches on demand, not requested; `avout` passed locally).
