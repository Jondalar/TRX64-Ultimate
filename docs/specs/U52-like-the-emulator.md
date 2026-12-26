# U52: The board is used like the emulator (firmware side)

**Status:** BUILT 2026-12-26, the board test open (`docs/board-tests-pending.md`, U52). Counterpart of C64RE's spec 926.

## 1. Origin

Alex, 2026-12-26: a 1 MB EasyFlash cartridge mounted from C64RE on core `0.4.5-dev+0069519a` takes far too long; it is not released this way.
The board is to behave like the local emulator. The F numbers are those of spec 926, "Asked of the firmware".

Alex, the same day, after the first draft: everything worked with C64RE's wrapper; as a user he wants 100 % of that function, better if possible; nothing in
MultiCore's core is touched for it; the Ultimate's REST API stays gone. So:

- All of it is in trx64u's own sources, on the SDK as it is (0.8.1). The three changes the first draft asked of MultiCore are withdrawn.
- C64RE's wrapper process comes back and speaks this RPC. The device sees one client, as before.

## 2. What happens today (read in the code)

A 1,050,688-byte CRT, from the click to the start:

| Step | Work | Where |
|---|---|---|
| `upload/chunk`, 89 times | about 15.9 KB of JSON each: more than one TCP window (14,600 bytes), so at least two passes of the 5 ms poll, then the answer, then the next one | `monsrv.cc` `client_read`, `lib_monitor.cc` `period_ms`, `lwipopts.h` `TCP_WND` |
| | 11,904 bytes written to the medium: 23.25 sectors, so every write starts or ends inside a sector | `devrpc_upload_chunk` |
| | SHA-256 of the bytes | same |
| `media/mount` | the whole file read from the medium again for its SHA-256, in 4 KB pieces | `file_sha` |
| `crt.run` | the file read a third time into the cartridge's memory | MultiCore `c64_cart.cc` `load_cb` |
| | 1 MB filled with $FF before, and the image copied up to the 4 MB window after (3 MB read and written) | `fill`, `mirror` |

**Not measured:** how the time splits between these. ue2emu does not tell: it has neither the board's SD card nor its processor speed. The `ms` of D8
tell on the board. The last row stays.

## 3. Decisions

### D1 (F1): media go to a RAM volume

- `upload/begin` takes `store`: `"ram"` or `"medium"`. Without it: `"medium"`, as today, so an older C64RE keeps working.
- `"ram"` puts the file in `/C64RE-RAM/c64re`. Everything behind it stays: `upload/end` answers a path, and `media/mount`, `runtime/run_prg`,
  `session/load_prg` and `download/*` take it. The cartridge and the drive libraries only take paths, so a file system is needed, not a buffer.
- **The RAM:** 0x02000000 to 0x02FFFFFF, 16 MB: the window the base's linker script has for its Temp disk, which the base mounts only without the MultiCore host. Our
  gateware has no master there: the REU or CRT image is 0x01000000 to 0x01FFFFFF, the ring starts at 0x05000000, the hand-over page is 0x03EFF000.
  Our own code (`monitor/devboard.cc`) formats it at the first use and adds it to the file manager. When the base has its Temp disk there, ours is refused.
- **Usable size:** the 16 MB less the FAT's own sectors. A file needs room beside itself: a copy to fetch (D2) and, for a cartridge, the base's `.tmp`
  when it saves (its `.bak` is removed at once). So `upload/begin` counts a cartridge three times and a disk twice, the mounted ones too.
  1 MB and 2 MB cartridges can follow each other while the old one is mounted; two of 4 MB cannot, and an EasyFlash 3 of 8 MB never fits. Then
  `upload/begin` answers -32013 with the reason and C64RE sends this one with `store: "medium"`.
- **The end of the connection** removes only an upload that did not end. Ended uploads and mounted files stay, so a reconnect can fetch the saves.
  What removes them: the next `upload/begin` (every file no medium holds, as today), the core's end, power-off.
- **`ping`** lists what there is: `limits.stores` `["ram", "medium"]`, and `limits.max_upload` as today.
- **Behind our RPC only** (Alex 2026-12-26: other programs that remote-control an Ultimate do not get it). The Ultimate's REST routes are off in this core (issue #69), and
  the volume's entry in the root is hidden: the file manager leaves it out of every listing, the menu's and FTP's. Who knows the full path can still open it.
- **The next start:** with "Persist medium mounts" the base stores what is mounted. A path in the RAM volume is gone after a start; our mount hook then leaves the slot empty,
  without a notice.

### D2: a saved game is not lost

A game writes to its disk or flash. In RAM that is gone at power-off or when the core is started again. The emulator writes it back to the host's
file by itself; here C64RE fetches it (926 D9).

**The cartridge's file is not the source.** The base writes a changed cartridge into its file only as "Save changed cartridge" says, and the menu's default
is Ask. So the device takes the content from the cartridge's memory, whatever the setting.

- **`revision`** in `session/cart_status` and `session/drive_status`: a counter, 0 at the mount, higher after every write. C64RE remembers the one it fetched; it never
  goes back to 0 while the medium is mounted. The cartridge's comes from the gateware's write counter (`WR_COUNT`, one per flash operation and EEPROM write),
  added up in the poll. The disk's comes from two things: the drive library's "something to write" going away, and once a second the file's time. That time has
  steps of 2 s, so a new time counts once more 2.5 s later. C64RE may so fetch a disk once more than needed, but misses no write.
- **`mount_id`** beside it, also in the answers of `media/mount`, `media/unmount` and `download/begin`: another number after every mount, of the same path too, whoever
  mounted (RPC, menu, a loaded state). C64RE only compares it for equality. The first one after the core's start is taken from the clock, so a restart does not give an old one again.
  A cartridge's mounts all pass our own code and are counted. A disk's are counted for the RPC, the slot hook and a loaded state; the menu's own "mount" runs in the base, so
  there the changed path tells. **Not told apart:** the same disk file mounted again in the menu within a second. It is then the same file with the
  same content, and its revision goes on.
- **`download/begin` of a mounted file makes a copy first** and sends the copy, so the game can write on. The answer has the copy's `revision`.
  - Cartridge: written as a `.crt` with the header and chips of the uploaded file, the data from the cartridge's memory, a GMod2's EEPROM included
    (the base's `c64cart.save` leaves that out, so we append it). The write counter is read before and after; when it moved, the copy is made again, at most four times.
  - Disk: the file is copied while the drive's service stands still, after `media_flush`.
  - It still changes, or the drive is still writing: -32013 "the game is writing", C64RE tries again later. A copy is needed: the base replaces the file by a rename, and FatFs here
    does not protect an open file (`FF_FS_LOCK` 0).
  - The copy lies in the RAM volume when it has room there, whatever store the medium came from: a mounted 8 MB EasyFlash 3 from the medium fits, since only its copy is in RAM.
    Without room there it goes to the `c64re` folder on the core's medium, which takes longer. Neither has room: -32013 with the reason.
  - The copy goes at `download/end` or at the end of the connection.
- **`media/unmount`** makes that copy itself when `revision` is not 0, before the medium goes, and answers `{ok, path, revision, mount_id}` (`path` null: nothing written). The path is fetched with `download/*`;
  this copy stays like an ended upload (D1). **When the copy fails** (no room, the game is writing, a write error) it refuses with -32013 and the medium stays mounted.
  `discard: true` unmounts without a copy.
- **Before `media/mount` of the next one** C64RE unmounts or fetches; the mount does not do it.
- **Lost:** what was written after the last fetch, when the power goes or somebody takes the cartridge out in the board's menu. C64RE's fetch some seconds after the
  last write keeps this small.

### D3 (F2): binary frames, no answer per piece, both ways

**Up.** `upload/begin` answers `{id, frame_id, max_chunk}`; `frame_id` is the number for the frames.

- Frame: `u32 LE` frame_id, `u32 LE` offset, then the bytes. At most `limits.max_frame` = 16,384 bytes of data; all but the last are a multiple of 512, so
  writes fall on whole sectors.
- No answer per frame; TCP holds the sender back. `upload/end` is the confirmation.
- **Text requests are served between the frames** and do not end the upload, in the order they arrive. One connection is one queue: a request waits for the
  frames sent before it. So C64RE keeps at most 64 KB unsent or on the way, by `upload/progress`; then status polls, keys and joystick stay quick.
- The notification `upload/progress {id, received}` comes every 32 KB. Received, not sent: a sent figure runs ahead by the buffers.
- A frame that does not fit (wrong number, offset, too long, write failed) ends the upload: one notification `upload/failed {id, offset, reason}`. Later frames of
  that number are dropped silently and `upload/end` answers -32013 with the same reason.

**Down.** `download/begin {path, frames: true}` answers `{id, frame_id, size, max_chunk, revision, mount_id}` (the last two null for a file that is not mounted) and the device sends frames of the same layout, at most 8,192 bytes of data, without
being asked. One per pass of the poll, after the requests that wait, so the connection stays usable. `download/end` confirms with the SHA-256; before the last frame it ends the download. A read that fails
ends it with the notification `download/failed {id, offset, reason}`.

**The poll.** `monitor.serve` reports `more` while a transfer moved bytes within the last 20 ms, so the base runs it again without the 5 ms pause, for as long as its burst limit allows. Each pass reads the socket
once and gives the core lock back.

`upload/chunk` and `download/chunk` stay. `ping.limits.max_frame` says that frames are taken.

### D4: the file is read once, not three times

- `upload/end` keeps the hash it checked. The first `media/mount` of that file uses it and does not read the file; a later one reads it.
- `crt.run` still reads it once, from RAM.

### D5 (F3): `session/cart_status`

`null` without a cartridge in the core's port, else TRX64's members (`cart_status_json`):

| Member | Source |
|---|---|
| `type` | `crt_<n>` for a type TRX64 has no name for, else TRX64's names (`mapper_type_str`: `easyflash`, `gmod2`, `magicdesk`, ...) from the CRT type |
| `bank` | the cartridge's bank register, without its other bits |
| `activity` | `write` for 1.2 s after the write counter moved, else `read` when EXROM or GAME is low, else `idle` |
| `booted` | `false`, as TRX64 always answers |
| `sourceName` | the file's name without the `<n>-` of the upload |
| `revision`, `mount_id`, `path` | ours (D2); a disk's are in `session/drive_status`'s `disk` |

Not in it, because the device has no such function over the RPC: `buttons`, `freezer`, `ef3Mode`. A real cartridge in the module port answers `null` too.

### D6 (F2b, F4): the board is the server for picture and sound

Alex, 2026-12-26: C64RE connects to the board and gets the stream there; as simple and fast as possible, no access control on the picture.

- **`stream/start {kind, port}`** over the RPC connection C64RE already has. The board sends to the computer at the other end of that connection, whatever `ip` an older
  C64RE gives. `port` is the UDP port C64RE receives on.
- **Nothing is searched and nothing is asked:** the connection stands, so the board knows where its answers go. The packets take the same way. `stream/start` answers at once.
- **The connection is the sign-on:** when it ends, the board stops both streams.
- The FPGA makes and sends the packets, as today; the processor does not touch the picture. Sending it through the RPC connection itself would be 2.6 MB/s through the processor;
  whether it can do that beside the rest is not measured.
- The FPGA sends through the LAN socket. That also works when C64RE reached the board over WiFi, as long as the cable is in; without the cable the start is refused with that reason.
- `ping.limits.stream_to_caller` true says that `ip` may be left out.

The start of before ran the base's `stream.start_to`, which could refuse after 2.5 s ("The MAC of ... could not be found", seen on 2026-12-26). It is no longer used; our own
code (`devboard_stream`) writes the packets' header and switches the stream on. Why it refused that day is not proven.

### D7 (F5): the token

No change here. Alex deals with the token in MultiCore and the cores himself. The RPC asks the base whether a token is needed; the wire format does not
change. Nothing better than 926's D6 is offered: while there is a token, FTP is the way that needs nobody at the board.

### D8: the times are in the answers

`upload/end` answers `ms {receive, write, hash}` and `media/mount` `ms {hash, start}`. They stay in, so a slow board can be told apart from a slow network.

## 4. Where it is

| What | Where |
|---|---|
| streams, RAM volume, the cartridge's copy with its EEPROM | `software/trx64u/monitor/devboard.cc` |
| the methods, frames, revisions, copies | `monitor/devrpc.cc` |
| binary frames on the socket | `monitor/monsrv.cc` |
| the counts of the mounts | `ring/ringmachine.cc`, `base/c64core.cc`, `base/trx64u_ops.cc` |

## 5. Checks

- Host tests (`tests/devrpc`, `tests/monsrv`; `ci/lint.sh core:trx64u`): the refusals of D1 and D3, a frame split over reads, a failed write in the middle, an unmount whose
  copy fails keeps the medium, the holder gone in the middle, requests between the frames; `media/mount` does not read a file just uploaded.
- ue2emu (`tools/emu_ops.py` `u52_checks`, `u46_streams`): 1 MB into RAM and back; a file on the medium; a cartridge run from RAM, its status, mounted again another
  `mount_id`; a disk in RAM the C64 saves to, fetched while mounted, found by a new connection, in the copy of `media/unmount`; nothing of it on the stick; the streams without `ip`.
- **Only on the board** (ue2emu has no cartridge flash, no WiFi and not its speed): `docs/board-tests-pending.md`, U52.

## 6. Open

- How long 1 MB may take: Alex, once the board test has measured it.
- With "Save changed cartridge" on Ask the board's menu asks whether to save, although C64RE fetches the change anyway. Harmless, but it may confuse; Alex decides whether
  the question stays for cartridges from C64RE.
