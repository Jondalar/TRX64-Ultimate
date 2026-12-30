# 6. Monitor (`trxmon`)

> **Old state, no longer built.** This manual describes release 0.3.1, the stand-alone firmware with Gideon's
> application, installed with its own updater. TRX64 Ultimate now runs only as the core `trx64u` of
> [TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore): its menu is MultiCore's
> ([manual, 11.2](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/11-cores.md#112-trx64-c64)),
> installing and updating are MultiCore's ([INSTALL.md](../../INSTALL.md)).
>
> One exception: the last section, [Connecting C64RE](#connecting-c64re), describes the core `trx64u` as it is
> built now (U46).

`trxmon` is a machine-code monitor for the running C64. It stops the machine in the hardware, so it
never writes into C64 memory to do so: no BRK, no changed vectors. Its commands and output follow
the TRX64 emulator's monitor (VICE style). It needs our bitstream.

It also serves the C64RE debugger over the network, so C64RE connects to the C64 Ultimate as it
would to the TRX64 emulator.

## Starting and leaving

The monitor is part of the firmware; nothing has to be installed. Its service runs from the start,
holds the breakpoints and serves the network port whether a screen is open or not.

- **C= O** in the file browser, or
- **Developer > TRX64 Monitor** in the action menu, or
- **C= O** in Timewarp, which opens it on the frame the scrub bar is on ([7.](07-timewarp.md)).

![trxmon after the start](img/trxmon-start.png)

The machine is paused at the next instruction. With the HDMI overlay the screen has 80 columns and
40 lines; in the Freeze menu on the C64's own screen it has 40 x 23.

| Line | Shows |
|---|---|
| Top | PAUSED at PC, cycle count and raster position, or RUNNING |
| 2 | Registers and flags |
| 3 | `$00`/`$01`, the memory view (lens), the device, the Timewarp ring and the trace |
| Bottom | The command line (`.` prompt) and the keys |

| Command | Leaves how |
|---|---|
| `x` | Runs the machine and closes the menu. The service keeps watching and brings the screen back when a breakpoint or an observer fires |
| `/quit` | Drops the RPC client and closes the screen; the service and the breakpoints stay |

## Keys

| Key | Effect |
|---|---|
| RETURN | Runs the line. An empty line repeats the last step, or continues `m` and `d` |
| Cursor up / down | Command history |
| Cursor left / right, HOME | Move in the line |
| Left arrow | Clears the line |
| Page keys (F1/F7 Ultimate look, F3/F5 Commodore look) | Scroll the output |
| Help key (F3 / F7) | `help` |
| CTRL (C64 keyboard) or TAB (USB) | Completes the word |
| RUN/STOP | Pauses a running machine |

## Numbers

Hexadecimal everywhere, `$` optional. Decimal: frame numbers, `del` numbers, step counts of
`rstep`, the count of `whowrote`.

## Commands

![Registers and disassembly](img/trxmon-disassembly.png)

**Running and stepping**

| Command | Effect |
|---|---|
| `g [addr]` | Run (from addr) |
| `x` | Run and leave the screen |
| `pause` | Stop at the next instruction |
| `z [n]` | Step n instructions |
| `cs [n]` | Step n clock cycles |
| `n` | Step over a JSR |
| `ret` | Run until the current subroutine returns |
| `until <addr>` | Run to an address |
| `rb <line> [x]` | Stop at a raster line (x = position in the line); `rb -` removes it |
| `flow`, `focus [main\|irq\|nmi\|...]`, `sf`, `nf` | Which code is running (main program or an interrupt); step until a chosen one runs |

**Memory and code**

![Memory and I/O](img/trxmon-memory-io.png)

| Command | Effect |
|---|---|
| `m [lens] [a] [b]` | Memory dump |
| `d [lens] [a] [b]` | Disassembly |
| `bank [cpu\|ram\|rom\|io\|cart]` | Which memory `m` and `d` show by default: what the CPU sees, RAM, ROM, I/O, the cartridge |
| `screen` | The text screen as text |
| `io` | VIC-II, SID, CIA1, CIA2 registers |
| `sidefx [on\|off]` | Reads that change I/O state (off by default) |
| `wr [lens] <a> <bytes>` | Write bytes |
| `f <a> <b> <bytes>` | Fill |
| `t <a> <b> <to>` | Copy |
| `c <a> <b> <to>` | Compare |
| `h <a> <b> <bytes>` | Search (`xx` or `*` as wildcard) |
| `a <addr> [instr]` | Assemble one line, or assembly mode until an empty line |
| `asm <addr>` ... `end` | Assemble a block |
| `asm-file <path> [addr]` | Assemble a source file |
| `bt` | Backtrace: return addresses on the stack |
| `reu`, `pot` | REU registers; paddle lines |
| `r` | Registers, `$01`, vectors, cycle count |
| `r a=42 x=.. pc=..` | Set registers (while paused) |

**Reading I/O.** `m`, `d` and `io` show `$D000-$DFFF` as a CPU read would return it at this moment: the
VIC with the turbo registers (`$D030`, `$D031`), the SIDs, the colour RAM, the CIAs, the REU, the cartridge,
Ultimate Audio and the command interface. Reading changes nothing: `$DC0D` keeps its flags, `$D01E` its
collisions, and the machine does not move on. `--` marks what cannot be read without a bus cycle: a SID chip
in a socket and a cartridge on the real port; `sidefx on` reads those with a real bus cycle, side effects
included. Bits no chip drives (the colour RAM's high nibble, unused addresses) show the bus's last value.

**Breakpoints and observers**

| Command | Effect |
|---|---|
| `bk <addr>`, `bk`, `bk -<addr>`, `bk clear` | Set, list, remove execution breakpoints (up to 64) |
| `del [n ...]` | Delete by number |
| `obs <name> when exec\|load\|store\|raster <addr[..end]> [if <cond>] do break\|log [fields]\|cmd "<commands>"` | An observer: stop, log or run commands when the CPU executes, reads or writes an address, or at a raster line. Conditions use `a x y pc sp fl`, `val`, `addr`, comparisons and `&& \|\|` |
| `obs`, `obs <name> on\|off\|del`, `obs log` | List, switch, delete, show the log |
| `ignore <name> [n]` | Skip the next n hits |

At most two observers on loads, stores or raster lines can be on at once (two hardware watch
units).

While an execution breakpoint, an observer, a raster stop or a step is set, the turbo runs at 1 MHz: the
monitor stops at exact points only at normal speed. `bk clear`, `obs <name> del` and `rb -` give the turbo
back; they stay set after `x` and `/quit`.

**Rewind** (the Timewarp ring, [7.](07-timewarp.md))

| Command | Effect |
|---|---|
| `rewind` | The ring's range and position |
| `frame [-N\|+N]` | Move N frames back or forward |
| `goto <frame>`, `goto c<cycle>`, `goto <mark>` | Jump to a frame |
| `rstep [n]` | Step n instructions backwards |
| `mark <name>`, `marks`, `unmark <name>` | Named positions |

**Trace** (the last second of the CPU)

| Command | Effect |
|---|---|
| `trace [on\|off\|status]` | The instruction trace |
| `chis [cycles]` | CPU history: PC, opcode, registers |
| `whowrote <addr> [n]` | The last n instructions that wrote an address |
| `triage [pc]` | How the CPU got to a wild PC |

**Session and files**

| Command | Effect |
|---|---|
| `status`, `model` | State and the machine model |
| `device [c64\|drive8]` | Look at the C64 or drive A's CPU (1541, 1571 or 1581) |
| `pwd`, `cd`, `ls`, `mkdir`, `rmdir` | Folders on the Ultimate's drives |
| `load "f" [a]`, `save "f" a b` | PRG files |
| `bload "f" a`, `bsave "f" a b` | Raw files |
| `help` | All commands |

![Help](img/trxmon-help.png)

Media, reset and input are not `trxmon` commands; use the menu or the REST API (0.3.1). On `trx64u`,
C64RE drives them over the RPC ([Connecting C64RE](#connecting-c64re)).

## Connecting C64RE

This section describes the core `trx64u` as it is built now (U46), not release 0.3.1.

`trxmon` serves JSON-RPC 2.0 over WebSocket on **TCP port 4312**, with the TRX64 emulator's method
names and result shapes. C64RE drives the board through this one socket: the debugger, and also the
streams, uploads, media, programs, drives, the machine and the input. It uses no REST routes, no bridge
daemon, nothing on port 80 and no ident on UDP port 64. It is given the board's address.

### The access key

Once the core's UI service is up, the base gates the network. From then on every connection to port
4312 needs the board's access key (the `t=` below; the messages call it the token).

The board has one key for the MultiCore host and all cores. You make it in the host (MultiCore 0.4.0 or
later): F8, tab Network, row Access key. It is `trx_` and 36 letters and digits. Read it there, or by FTP
in the file `ui.token` beside the host's settings (`/Flash/trx/ui.token`, or the MultiCore folder when the
settings lie there), and give it to C64RE. The core reads the key and never makes one. A `ui.token` in the
core's own folder, from releases before 0.4.5, is not read any more and can be deleted.

A host before 0.4.0 has no such row: there the key is the token that host granted to its own web page. When it
has granted none, port 4312 and the web page stay closed. Update the host first.

Before the gate is on (until the core's UI service is up), a connection needs no token. A holder
that connected then without an accepted token is closed when the gate comes on (-32012 below).

### Connecting

`ws://<board>:4312/?av=0&t=<token>&client=<name>`, then `ping`.

| Query | Meaning |
|---|---|
| `t=` | The token. Checked once, at the upgrade. An empty `t=` counts as none |
| `client=` | The name a refused client is told. URL-decoded; at most 31 characters are kept; a character outside `A-Za-z0-9._-` becomes `_` |
| `av=0` | As the TRX64 runtime's clients send it. The socket carries no picture or sound either way ([Streams](#streams)) |

- **One holder.** The first connection holds the board. It has to finish the WebSocket upgrade
  within 5 s. While it holds the board, every other connection is refused (-32001).
- When the holder leaves in the moment a new connection comes, the new one gets the board.
- An idle holder is pinged after 20 s and dropped after 50 s without a byte from it. A holder that
  stops reading is dropped when a send to it takes 1 s.
- Stops (breakpoints, observers) arrive as notifications.

**Refusals at the connection.** The device accepts the upgrade, sends one JSON-RPC error with id null,
then a close frame with the message as its reason.

| Code | Close | When |
|---|---|---|
| -32010 | 1008 | The base gates and the upgrade has no `t=`. The connection does not hold the board |
| -32011 | 1008 | The upgrade's `t=` is not the board's access key (or the base cannot check one). The connection does not hold the board |
| -32012 | 1008 | The gate came on while a holder without an accepted token held the board. It is dropped; the board is free |
| -32001 | 1013 | The board is held: `port 4312 is held by <client> (<address>) (trxmon serves one RPC connection at a time)`; without a `client=` only the address. Data `{"port":4312}`. A plain HTTP request gets 503 with the same text |

Other closes: 1009 for a message over 16 KB, 1002 for a frame that is broken or not masked, 1011
when the bitstream has no debug block. A plain HTTP request while the port is free gets 426.

**Errors in answers.**

| Code | Meaning |
|---|---|
| -32700 | Parse error |
| -32600 | Invalid request, or a request too large |
| -32601 | Method not found. A method only a local TRX64 sandbox has (`sandbox/`, `vic/`, `recorder/`, `audio/`, ...) says so |
| -32602 | Bad params. The message names the param. A param of the TRX64 runtime that the device cannot serve (`at_cycle`, `held`, `bytes_b64`, `cart_type`) is refused, never ignored in silence |
| -32603 | Internal: the answer does not fit, a step did not stop |
| -32013 | The device refused the request. The reason is in the message: an operation's own message, a full medium, a hash mismatch, no key input on this base |
| -32014 | No memory for the request (`upload/begin`, `media/mount`) |
| -32015 | Not now: a run waits for its stop, no debug block, a frame left the ring, 1,024 taps wait already |

Unknown params are ignored.

### When the holder goes

The holder goes when it closes, when it is dropped (keep-alive, a stalled send, the gate) and on
`trxmon/quit` or `/quit` on the monitor's screen. Then the device:

- lets go of the keys when the connection pressed a key or queued a tap: every key, every tap that
  waits and RESTORE;
- lets go of both joystick ports when the connection set a line;
- stops the streams it started and did not stop;
- removes an upload it did not end.

The machine, its media and the ended uploads stay: a game keeps running after C64RE leaves.

### ping

| Member | Value |
|---|---|
| `runtime_version` | `"trx64-runtime/2"` |
| `backend` | `"c64u"` |
| `version`, `project`, `build` | `"trxmon in-trx64u"`; null; `trxmon_git`, `firmware_git`, `firmware_version` |
| `capabilities` | `methods`: every method served. `notifications`: `debug/breakpoint_hit`, `debug/observer_hit`, `debug/observer_log`, `debug/stopped`, `debug/running`, `debug/paused` |
| `device` | `product` (the board's product name), `core`, `core_version` (the `.cor`'s version), `firmware_version` and `firmware_git` (the base's), `video` (`model`, `videoStandard`, `chip`, `cyclesPerLine`, `linesPerFrame`, `cyclesPerFrame`, `cpuHz`, `frameRate`, `canvas`: 384 x 272, at 60 Hz 384 x 240, the video stream's frame) |
| `limits` | `max_upload` 8454144, `max_chunk` 11904, `max_frame` 16384, `stores` `["ram", "medium"]`, `stream_to_caller` true |

What the base does not tell is null.

### Methods

The debugger's methods are the TRX64 emulator's: `session/create`, `session/list`, `session/close`,
`session/state`, `session/run`, `session/read_memory`, `debug/state`, `debug/pause`, `debug/step`,
`debug/run`, `debug/continue`, `debug/break_add`, `debug/break_del`, `debug/break_list`,
`monitor/exec`, `monitor/state`, `daemon/keep_alive`, `trxmon/quit`, `checkpoint/...`, `mark/...`,
`transport/...`, `runtime/reverse_step`, `runtime/who_wrote`, `runtime/crash_triage`,
`runtime/set_reverse_depth`, `trace/build_from_ring`, `ringbuffer/...`, `snapshot/dump`,
`snapshot/undump`. `ping` lists them all. The device's own methods follow.

The results of the media, program, drive and machine methods also carry `paused` and `pc`, read after
the operation returned.

#### Streams

| Method | Params | Answer |
|---|---|---|
| `stream/start` | `kind` `"video"` or `"audio"`; `port` (default 11000 for video, 11001 for audio) | `{kind, dest, message}` |
| `stream/stop` | `kind` | `{kind, stopped: true}` |

- The FPGA sends the Ultimate's UDP video and audio packets to the computer at the other end of this
  connection, at `port`. C64RE takes its picture from the video stream; the device serves no still and
  no `session/screenshot`.
- `ip` is accepted from older clients and not used. The answer comes at once.
- The streams need the network cable. When the connection ends, the device stops them.
- `stream/stop` also stops a stream the menu started. An operation's refusal (no network link, ...) comes as -32013 with its message.

#### Uploads

| Method | Params | Answer |
|---|---|---|
| `upload/begin` | `name`, `size`, `sha256` (64 hex digits); `store` `"medium"` (default) or `"ram"` | `{id, frame_id, max_chunk}`, `id` `"u<n>"`, `frame_id` `<n>` |
| `upload/chunk` | `id`, `offset`, `data_b64` | `{received}` |
| `upload/end` | `id` | `{path, size, sha256, ms}`, `ms` `{receive, write, hash}` |
| `upload/abort` | `id` | `{ok: true}` |

- One upload at a time: a second `upload/begin` is refused (-32013).
- `size` is 1 to 8,454,144 bytes (an EasyFlash 3 CRT); else -32013.
- Chunks come in order: `offset` is the bytes received so far. A chunk is padded base64 of at most
  11,904 bytes and goes no further than `size`. Else -32602.
- `upload/end` needs every byte and the SHA-256 given at the start; a mismatch removes the file
  (-32013). A disk or a cartridge gets the extension of its content: `g64`, `g71`, `crt` by the
  signature, `d64`, `d71`, `d81` by the size. A PRG and any other file keep their name. `path` is the
  file to mount or run.
- A failed write removes the file and ends the upload (-32013). The space on the medium is not known
  beforehand and is never reported.

**Frames.** Instead of `upload/chunk` a client may send binary WebSocket messages: `frame_id` and the
offset (4 bytes each, little endian), then at most 16,384 bytes of the file. Nothing answers a frame.
`upload/progress` `{id, received}` comes every 32 KB and at the end. A frame that does not fit or a
failed write ends the upload with `upload/failed` `{id, offset, reason}`; `upload/end` then answers the
reason (-32013). Other requests may go between the frames.

**The RAM store.** `store: "ram"` puts the file into 16 MB of the board's memory, folder
`/C64RE-RAM/c64re`. It is gone when another core starts or the power goes, and no file list shows it. A
cartridge needs three times its size there, a disk twice; when that does not fit, the request is refused
(-32013) and the client uses `"medium"`.

**The folder.** Uploads to the medium go to `c64re` in the core's own folder on the medium the `.cor` was started
from: `<folder of the .cor>/<name of the .cor>/c64re`, so `/SD/cores/trx64u/c64re` for
`/SD/cores/trx64u.cor`. The first upload makes it. A core that was not started from a `.cor` has no
folder: uploads are refused. A file is named `<n>-<name>`: `n` counts up, also past the numbers left
in the folder from earlier starts; `name` is the last part of the given name, at most 48 characters, a
character outside `A-Za-z0-9._-` made `_`.

**Cleanup.** Each `upload/begin` first removes every file of the folder that neither drive A nor the
cartridge slot holds; folders stay. Until then the files stay, also over a power-off. A disk the game
writes keeps its writes while it is mounted; once it is unmounted, the next upload removes it. The base
names a held file only by a path of at most 190 characters, so `upload/begin` refuses (-32013) when the
folder, the name and an extension of 4 characters would be longer.

#### Downloads

| Method | Params | Answer |
|---|---|---|
| `download/begin` | `path`; `frames` | `{id, frame_id, size, max_chunk, revision, mount_id}`, `id` `"d<n>"` |
| `download/chunk` | `id`, `offset` | `{offset, bytes, data_b64, last}` |
| `download/end` | `id`, `remove` | `{path, bytes, complete, sha256, removed}` |

- Any file of the device, one at a time: a second `download/begin` is refused (-32013).
- Chunks go in order: `offset` is the bytes answered so far. A chunk has at most 11,904 bytes; `last` is
  true on the final one.
- `sha256` is the hash of the bytes answered. `remove: true` also deletes the file, when all of it was
  answered and neither drive A nor the cartridge slot holds it.
- `frames: true`: the device sends the file by itself, as binary messages like an upload's with at most
  8,192 bytes; `download/chunk` is not used. A failed read ends it with `download/failed`
  `{id, offset, reason}`.
- For the file in drive A or the cartridge slot the answer is its content now, with what the game wrote,
  and the medium stays in. A cartridge's comes from its memory. `revision` and `mount_id` are null for
  any other file.
- `download/end` before the last chunk gives the download up. The end of the connection does too.

#### Media and programs

| Method | Params | Answer |
|---|---|---|
| `media/mount` | `path`; `unit` (else `slot` 8-11, else `role` `"driveN"`; default 8); `write_protected` | Disk: `{mountedPath, type, slot, sha256, revision, mount_id, ms}`, `slot` the unit. Cartridge: the same with `type` `"crt"` and `slot` `"cartridge"` |
| `media/unmount` | `role` `"cartridge"` or `slot` 0: the cartridge; `role` `"auto"`: the cartridge when one is in, else the drive; else the unit as for `media/mount`; `discard` | `{ok, path, revision, mount_id}` |
| `runtime/run_prg` | `prg_path`; `run` (an address: a number, or `0840`, `$0840`, `0x0840`) | `{loadAddress, action}` |
| `session/load_prg` | `prg_path`; `load_address` (only the file's own) | `{loadAddress, endAddress, bytesLoaded, reset: true}` |

- `mount_id` names one mount: the same file mounted again has another. `revision` counts what was written
  since; 0 is nothing. `session/drive_status` has both in `disk`, `session/cart_status` for the cartridge
  (with `type`, `bank`, `activity`, `sourceName`, `path`; null when none is in).
- `media/unmount` of a medium that was written answers `path`: a copy of it, which stays until the next
  upload. When the copy fails, the medium stays in and the request is refused; `discard: true` takes it
  out without a copy.
- Every path is a file on the board, such as the `path` that `upload/end` answered. `bytes_b64` is
  refused ("upload it first").
- `media/mount` types the file by its content and refuses a path whose extension says something else
  (the drive mounts by extension). A disk goes into drive A, read-only with `write_protected: true`. A
  cartridge starts at once, with its cold start; a unit means nothing to it. `sha256` is the file's,
  taken before the mount. A PRG is refused: it goes to `runtime/run_prg`.
- Taking the cartridge out resets the machine (cold), also when the port is empty.
- Both program methods reset the machine first and answer when the program is queued; it runs once
  the machine is at READY. The file is read before the answer, so the next upload may remove it.
- `runtime/run_prg` without `run`: RUN for a program at $0801, else SYS to its load address (`action`
  `"BASIC RUN"` or `"g $xxxx (default = load address)"`). With `run`: started at that address (`action`
  `"g $xxxx"`).
- `session/load_prg`: the file placed with the BASIC pointers set, READY, nothing started.

#### Drives and machine

| Method | Params | Answer |
|---|---|---|
| `session/drive_status` | `unit` | `{device, powered, type, busId, disk, kinds}`; `disk` `{path, format}` or null |
| `session/drive_power` | `unit`, `on` | With `on`: `{device, powered}`. Without: `{device, reinitialized: true}` |
| `session/drive_reset` | `unit` | `{device}` |
| `session/reset` | `mode` `"soft"` or `"cold"` (default cold) | `{mode, c64Cycles}` |
| `session/power` | `op` `"off"` | `{op, powered: false, c64Cycles}` |

- `trx64u` has one drive, drive A, on the bus ID of its setting **Drive Bus ID** (8-11). Another unit
  is refused (-32602).
- `type` is `"1541"`, `"1571"` or `"1581"`, null before a ROM made the drive a type. `kinds` are the
  image types this type mounts.
- `session/drive_power` switches the setting **Drive**, so the menu and the `.cfg` agree. Without `on`
  it switches off and on. The disk stays in. A drive without a type stays off: -32013.
- `session/drive_reset` is one pulse; `held` is refused.
- `session/reset`: on `trx64u` soft and cold are the same reset. The C64 is held in reset and let go;
  RAM stays. Then the keys and joystick lines of this connection go, as when the holder goes.
- `session/power` `"off"` is answered first; the board switches off 200 ms later. `"on"` is refused
  (-32013): the board cannot switch itself on.

#### Input

| Method | Params | Answer |
|---|---|---|
| `session/type` | `text`; `hold_cycles`, `gap_cycles` (80,000 each) | `{c64Cycles, queued}` |
| `session/key_down`, `session/key_up` | `key` | `{ok, pressed}` |
| `session/release_keys` | none | `{ok}` |
| `session/joystick_set` | `port` 1 or 2; `up`, `down`, `left`, `right`, `fire` | `{ok}` |
| `session/joystick_clear` | `port` (none: both) | `{ok}` |

- The key ids are the TRX64 emulator's: `A`-`Z`, `0`-`9`, `F1`, `F3`, `F5`, `F7`, `RETURN`, `SPACE`,
  `DEL`, `HOME`, `CRSR_DN`, `CRSR_RT`, `L_SHIFT`, `R_SHIFT`, `CTRL`, `C_EQ`, `RUN_STOP`, `POUND`,
  `UP_ARROW`, `LARROW`, `+ - . : @ , * ; = /` and `RESTORE`.
- A key stays down until `session/key_up` or `session/release_keys`. `pressed` lists the keys this
  connection holds, in the order they went down. `RESTORE` is a tap: `key_down` taps the line once,
  `key_up` does nothing.
- `session/type` taps one key per character, a shifted character with the left SHIFT. `\n` and `\r`
  are RETURN, `^` UP_ARROW, `_` LARROW, `£` POUND; lower case types as upper case. The whole text is
  checked first: a character without a key types nothing (-32602 names it). At most 1,024 characters
  per call.
- Hold and gap are rounded up to ticks of the base's 20 ms timer (1 to 255 ticks). Taps that the
  base's queue (127) has no room for wait in the device; more than 1,024 waiting: -32015.
- A tap runs on that timer, not on the CPU's cycles: a tap that ends while the machine stands (a
  breakpoint, the menu) is not seen by the C64.
- `session/joystick_set`: the port's five lines become exactly these and stay until changed.
- `at_cycle` is refused: the device has no cycle-timed input.
- A reset by any way, the menu's too, lets go of every key and line this connection holds.
- A base without key input (before base 4.4) or a host without the sources: -32013.

#### Not served

`session/screenshot`, `session/frame_indices`, `session/pot_...`, `session/drives`,
`session/drive_stop`, `session/drive_type`, `session/drive_unit` answer -32601.
