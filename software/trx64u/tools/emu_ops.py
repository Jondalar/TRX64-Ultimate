#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The operations and states trx64u's application registers, read from the running application in ue2emu (U18).

    python3 -I software/trx64u/tools/emu_ops.py --cor <trx64u.cor> --app <app.elf | app.bin> [--check <golden>]
        [--out <file>] [--ue2emu <path>] [--roms <dir>] [--work <dir>] [--timeout <s>] [--keep]

base/ops_trx64u.txt is the list pack_cor.sh hands cor_pack.py (--ops): every operation and binding of record 6 is checked against
it. Since MultiCore T239.3 D31 each core's app is linked with everything it uses, ours by pack_cor.sh, so the list has to come from
that app (T239.3 P2-5: our emu run and our --ops check are its proof). The SDK's link step writes no such list (app_build.py generates
appsizes.h, the driver table, libtab_table.cc and io.ld; the operations are registered at run time by the base and the libraries
linked into the app, the catalog's and ours), so it is read from the running app. This tool writes it as MultiCore's tests/ui/export.py
(8ff28ba9) does: GET /v1/ops and GET /v1/state,
paged by "next"; a line per operation, `op<TAB>name<TAB>arg:type:lo:hi:maxlen:label|label...` (int: min and max; bool: 0 and 1;
enum: 0, the number of labels less one, the labels; string, path, slot: maxlen; others 0), then a line per state, `state<TAB>name`,
each in the server's order.

The run, in a work directory made for it (--work: a new or empty directory, else a temporary one; removed at the end unless --keep):
 - The .cor's manifest (record 1) gives the core's name, id and version. The app has to be record 3 byte for byte, except the heap
   word (word 0 of the TRXHEAP: record), which cor_pack.py sets in its copy (pack_cor.sh: --heap 0). ue2emu's --firmware takes an
   ELF as it is (load address, entry, symbols; the symbols arm its fault hooks, which halt the run at vAssertCalled,
   C_exception_handler, crt0's trap handler or get_mem's panic loop) or an .app record file, but not the raw app.bin. So an ELF
   runs as a copy with record 3's heap word and an app.bin as an .app of record 3 (no symbols, no hooks): the emulator runs the
   image the bundle carries.
 - The stick: cores/<id>.cor, and the core folder's ROMs cores/<id>/roms/{basic,kernal,chars,1541-ii}.bin from the emulator's ROM
   folder (copied into the work directory), with the three JiffyDOS test ROMs beside them (U45: a bare name is read there); k11/ holds
   the test ROMs, files of a wrong size or reset vector, two long folders and three .cfg files of the ROM row checks (U45). The SD
   card: an empty FAT volume, built by a first short ue2emu run with --usb-dir (ue2emu builds a volume from a directory only for a
   stick; --sd takes an image).
 - ue2emu headless at full speed, the hand-over page naming /Usb0/cores/<id>.cor: the application reads records 6, 7 and 8 from
   there. The control port (docs/specs/S08) and the forwards of the guest's TCP 80 (REST) and 4312 (the monitor library's TRX64
   runtime server) are on free ports of 127.0.0.1.
 - It waits for READY. from the C64 the application started (wait_ready: ue2emu's C64 shows READY. before the core's start) and
   prints the screen with the times of the steps; exports the list (when the service asks for a token, as it does when the core
   folder exists, POST /v1/ui/grant gets one); sends a JSON-RPC ping over WebSocket to TCP 4312 with that token (t=) and client=emu,
   prints the answer and checks its "device" and "limits" (U46 P2, u46_ping: the core's name and version are the .cor's, the firmware's
   the same as "build" says, the video's canvas the stream's frame); checks the handshake (U46 P1, u46_handshake: under the gate an upgrade without t= is refused with -32010 and one
   with a wrong t= with -32011, both close 1008 and hold nothing; with t= and client=emu the ping answers, and a second connection
   meanwhile is refused with -32001 naming "emu", close 1013); checks the streams (U46 P3, u46_streams: stream/start of the picture and of the
   sound to the address the guest sees this script come from, which ue2emu's user-mode network hands to a UDP port of 127.0.0.1 here; the
   datagrams as ue2emu's stream generators send them (its spec S24 §3), stream/stop ends them, the holder's end ends what it started); checks the
   uploads (U46 P4, u46_uploads: a PRG and a D64 in the core's folder on the stick, read on the host after ue2emu's usb-sync; the cleanup, the
   refusals, the holder's end); checks the media and programs (U46 P5, u46_media: test media made here, uploaded over TCP 4312: runtime/run_prg and
   session/load_prg proved by the C64's memory read over the RPC, a D64 on drive 8 proved by LOAD"$",8 and LIST typed, a cartridge run and taken out,
   its file kept by the upload cleanup while it runs); checks the drive and the machine (U46 P6, u46_machine: session/reset soft and cold to READY.,
   drive 8's status, its power off and on proved by LOAD"$",8, the bare press, drive_reset, session/power off answered and then logged); checks the
   keys and joysticks (U46 P7, u46_input: session/type of PRINT 6*7 to 42 on the screen and of 138 characters into screen RAM, the joystick lines
   and keys read back from CIA 1 by a program, a RESTORE tap's NMI, session/reset and the holder's end letting go); runs the ROM
   row checks (U45 step 2, u45_checks: the six file rows set by path through REST, a wrong file refused, "" back to the built-in
   ROM, a bare name read in the core's own roms folder, F3 is the row's operation) and the JiffyDOS checks (U42, k11_checks: test ROMs
   made from the emulator's own on the stick's k11/ and in the roms folder, the ROM set across menu Resets, the C64 reading the KERNAL
   and the drive's ROM back); a failure is exit 2; ends ue2emu (control `quit`, then its process group) and prints the lines of its log
   that show the start: the image, the hand-over, the core identified, the libraries loaded, the menu's refusals, the files written,
   the monitor's server, a halt, the time emulated.
 - It writes the list to --out (else stdout). --check compares the list with the golden as sets of lines (blank and # lines of the
   golden left out, as descrec.py's load_ops does).
Everything but the list goes to stderr. Exit 0: done (and the list equals the golden); 1: the list differs from the golden; 2: no
list, no ping answer, a handshake, stream, upload, media, drive, machine, input, ROM row or JiffyDOS check failed (the reason, and the end of ue2emu's log).
Defaults: --ue2emu $UE2EMU, else ~/Development/u64-emulator/target/release/ue2emu; --roms $UE2EMU_ROMS, else
~/Development/u64-emulator/firmware/1541ultimate/roms; --timeout 300, the seconds from ue2emu's start to the ping's answer (ue2emu
gets --max-seconds of that plus 60, so it ends by itself when this script cannot end it).
The module is also the .cor reader of ci/lane.sh (step deliver) and tools/release_trx64u.sh: read_cor, and for the sub-apps the fw-
pre-release ships beside the .cor (U20 D22) cor_files and check_subapps.
"""
import argparse
import base64
import hashlib
import http.client
import json
import os
import re
import shlex
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import traceback
import urllib.error
import urllib.parse
import urllib.request

HOME = os.path.expanduser("~")
UE2EMU = os.environ.get("UE2EMU", os.path.join(HOME, "Development", "u64-emulator", "target", "release", "ue2emu"))
ROMS = os.environ.get("UE2EMU_ROMS", os.path.join(HOME, "Development", "u64-emulator", "firmware", "1541ultimate", "roms"))
# the ROM folder's C64 and 1541 ROMs and the names the core folder holds them under (names of desc.toml's [[rom]] tables); the
# folder's own chars.bin is not the character ROM but the 2 KiB font ue2emu draws the overlay with
CORE_ROMS = (("basic.901226-01.bin", "basic.bin"), ("kernal.901227-03.bin", "kernal.bin"),
             ("characters.901225-01.bin", "chars.bin"), ("1541-ii.bin", "1541-ii.bin"))
BOARD = ["--board", "c64u", "--caps", "25E40202", "--trx-io", "on"]
COR_MAGIC = b"TRXCOR01"
HEAP_MAGIC = b"TRXHEAP:"
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
# ue2emu's log lines that show the start (ue2emu's own first, then the application's console), without the file system's seeks
KEY_LINES = re.compile(r"^(flash|c64-roms|trx-io|handover|c64|net|control|halted|trace): |App image|: TRX update|"
                       r"\[t\+\d+ ms\] phase |\[(core|lib|app|menu|rest|TRX)\] |\binstructions, .* s emulated|% of realtime")
NOT_KEY = re.compile(r"\[core\] fast seek: ")


class Failed(Exception):
    pass


def say(*a):
    print(*a, file=sys.stderr, flush=True)


# ---- the bundle and the app ---------------------------------------------------------------------------------------------------------
def read_cor(path):
    """The manifest, the records and the bytes of a .cor ("TRXCOR01", u32 length of the rest, then u32 type, u32 length, value;
    cor_pack.py)."""
    data = open(path, "rb").read()
    if data[:8] != COR_MAGIC or len(data) < 12 or struct.unpack_from("<I", data, 8)[0] != len(data) - 12:
        raise Failed("%s: not a .cor (header %r, %d bytes)" % (path, data[:8], len(data)))
    recs, p = {}, 12
    while p < len(data):
        if p + 8 > len(data):
            raise Failed("%s: a record header is cut off at %d" % (path, p))
        t, n = struct.unpack_from("<II", data, p)
        if p + 8 + n > len(data):
            raise Failed("%s: record %d at %d is cut off" % (path, t, p))
        recs[t] = data[p + 8:p + 8 + n]
        p += 8 + n
    if 1 not in recs or 3 not in recs:
        raise Failed("%s: no manifest (record 1) or no app (record 3)" % path)
    man = json.loads(recs[1].decode("utf-8"))
    for k in ("id", "name", "version", "app_load", "app_entry"):
        if k not in man:
            raise Failed("%s: the manifest has no %s" % (path, k))
    for k in ("id", "name", "version"):
        if "," in man[k]:
            raise Failed("%s: the manifest's %s %r has a comma, which ue2emu's --handover cannot carry" % (path, k, man[k]))
    return man, recs, data


# The sub-app the fw- pre-release ships beside the .cor (U20 D22, MultiCore T261 D7) and where pack_cor.sh puts the same file into the .cor: the file
# apps/trex_crt.u2a of record 8. Base 4.0 (MultiCore T239.3 D58) has no library file: the online search is linked into the app, not a .u2a.
SUBAPPS = {"trex_crt.u2a": (8, "apps/trex_crt.u2a")}


def cor_files(rec):
    """{path: bytes} of record 8: "TRXF", u32 version 1, u32 count, then per file u32 length of the entry, u16 path length, u16 count of earlier
    versions, u32 size, 12 bytes per earlier version, the path, the bytes, zeros to a multiple of 4 (cor_pack.py pack_files)."""
    if len(rec) < 12 or rec[:4] != b"TRXF" or struct.unpack_from("<I", rec, 4)[0] != 1:
        raise Failed("record 8 is not a file set of version 1")
    p, out = 12, {}
    for _ in range(struct.unpack_from("<I", rec, 8)[0]):
        if p + 12 > len(rec):
            raise Failed("record 8: cut off")
        n, plen, nold, size = struct.unpack_from("<IHHI", rec, p)
        q = p + 12 + 12 * nold
        if n < 8 or q + plen + size > p + 4 + n or p + 4 + n > len(rec):
            raise Failed("record 8: an entry runs past its end")
        out[rec[q:q + plen].decode("ascii")] = rec[q + plen:q + plen + size]
        p += 4 + n
    if p != len(rec):
        raise Failed("record 8: %d bytes behind the last file" % (len(rec) - p))
    return out


def check_subapps(recs, files):
    """files: {name: bytes} of every name of SUBAPPS. Fails unless each is byte for byte the file the .cor carries."""
    for name, (t, where) in sorted(SUBAPPS.items()):
        if name not in files:
            raise Failed("no %s" % name)
        if t not in recs:
            raise Failed("the .cor has no record %d, which carries %s" % (t, name))
        ok = cor_files(recs[t]).get(where) == files[name]
        if not ok:
            raise Failed("%s (%d bytes) is not the %s the .cor's record %d carries" % (name, len(files[name]), where, t))


def elf_loads(data, path):
    """Entry and PT_LOAD segments (file offset, address, file size) of an ELF32 little-endian RISC-V file."""
    if len(data) < 52 or data[4] != 1 or data[5] != 1 or struct.unpack_from("<H", data, 18)[0] != 243:
        raise Failed("%s: not an ELF32 little-endian RISC-V file" % path)
    entry, phoff = struct.unpack_from("<II", data, 24)
    phentsize, phnum = struct.unpack_from("<HH", data, 42)
    segs = []
    for i in range(phnum):
        p_type, off, vaddr, _, filesz, memsz = struct.unpack_from("<6I", data, phoff + i * phentsize)
        if p_type == 1 and memsz:
            segs.append((off, vaddr, filesz))
    return entry, segs


def run_image(app, man, rec3, work):
    """The image ue2emu runs: the app with record 3's heap word, as an ELF (symbols kept) or as an .app record file."""
    data = open(app, "rb").read()
    load, entry = man["app_load"], man["app_entry"]
    elf = data[:4] == b"\x7fELF"
    if elf:
        e_entry, segs = elf_loads(data, app)
        if len(segs) != 1 or segs[0][1] != load or e_entry != entry:
            raise Failed("%s: entry 0x%x, loadable segments %s; the .cor's app loads at 0x%x and starts at 0x%x, one segment"
                         % (app, e_entry, ["0x%x+0x%x" % (v, n) for _, v, n in segs], load, entry))
        off = segs[0][0]
        image = data[off:off + segs[0][2]]
    else:
        image = data
    heap = rec3.find(HEAP_MAGIC)
    if heap >= 0 and rec3.find(HEAP_MAGIC, heap + 1) >= 0:
        raise Failed("the .cor's app holds more than one %s record" % HEAP_MAGIC.decode())
    word = heap + len(HEAP_MAGIC) if heap >= 0 else None
    same = len(image) == len(rec3) and (image == rec3 if word is None else image[:word] == rec3[:word] and image[word + 4:] == rec3[word + 4:])
    if not same:
        first = next((i for i in range(min(len(image), len(rec3))) if image[i] != rec3[i] and not (word is not None and word <= i < word + 4)),
                     min(len(image), len(rec3)))
        raise Failed("%s is not the .cor's app (record 3): %d against %d bytes, the first difference at +0x%x (0x%x)"
                     % (app, len(image), len(rec3), first, load + first))
    what = "%s (sha256 %s): %s, %d bytes at 0x%x, entry 0x%x; the .cor's record 3 " % (
        app, hashlib.sha256(data).hexdigest(), "ELF with symbols" if elf else "raw image", len(image), load, entry)
    if word is None or image[word:word + 4] == rec3[word:word + 4]:
        what += "byte for byte"
    else:
        what += "except the heap word (%s word 0: 0x%x in the app, 0x%x in the .cor), which the run takes from the .cor" % (
            HEAP_MAGIC.decode(), struct.unpack_from("<I", image, word)[0], struct.unpack_from("<I", rec3, word)[0])
    if elf:
        out = os.path.join(work, "app.elf")
        patched = data if word is None else data[:off + word] + rec3[word:word + 4] + data[off + word + 4:]
    else:
        out = os.path.join(work, "app.app")
        patched = struct.pack("<III", load, len(rec3), entry) + rec3 + b"\0" * (-len(rec3) % 4)
    with open(out, "wb") as f:
        f.write(patched)
    say("app:", what)
    say("app: ue2emu runs %s" % out)
    return out


# ---- the machine --------------------------------------------------------------------------------------------------------------------
def free_ports(n):
    socks = []
    try:
        for _ in range(n):
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.bind(("127.0.0.1", 0))
            socks.append(s)
        return [s.getsockname()[1] for s in socks]
    finally:
        for s in socks:
            s.close()


def log_tail(path, n=40):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()[-n:]
    except OSError:
        return []


def stop_group(proc, wait_s):
    """Waits for ue2emu to end, then ends its process group (this script started it in a session of its own)."""
    try:
        return proc.wait(timeout=wait_s)
    except subprocess.TimeoutExpired:
        pass
    for sig, t in ((signal.SIGTERM, 10), (signal.SIGKILL, 10)):
        try:
            os.killpg(proc.pid, sig)
        except ProcessLookupError:
            pass
        try:
            return proc.wait(timeout=t)
        except subprocess.TimeoutExpired:
            continue
    return proc.poll()


def make_sd(base, work):
    """An empty FAT volume for the SD card: ue2emu builds it from a directory for a stick; the image is taken once that run ends."""
    src, mk = os.path.join(work, "sd_src"), os.path.join(work, "mk_sd")
    os.makedirs(src)
    os.makedirs(mk)
    script = os.path.join(mk, "quit.txt")
    with open(script, "w") as f:
        f.write("wait 1000\nquit\n")
    cmd = base + ["--flash", os.path.join(mk, "flash.bin"), "--usb-dir", src, "--usb-dir-work", os.path.join(mk, "usbwork"),
                  "--headless", "--speed", "max", "--script", script]
    say("ue2emu (the SD card's volume):", shlex.join(cmd))
    log = os.path.join(mk, "emu.log")
    with open(log, "w") as f:
        proc = subprocess.Popen(cmd, stdout=f, stderr=subprocess.STDOUT, cwd=mk, start_new_session=True)
    rc = stop_group(proc, 120)
    made = sorted(os.path.join(d, n) for d, _, ns in os.walk(os.path.join(mk, "usbwork")) for n in ns if n == "image-1.img")
    if not made:
        raise Failed("the SD volume run (exit %s) made no image-1.img; its log ends:\n%s" % (rc, "\n".join(log_tail(log))))
    sd = os.path.join(work, "sd.img")
    os.replace(made[0], sd)
    say("sd: %s, %d bytes (that run's exit %s)" % (sd, os.path.getsize(sd), rc))
    return sd


class Control:
    """ue2emu's control protocol (S08): a command per line; result lines, then `ok` or `error ...`. A `--- x ---` block (screen,
    c64screen) is read whole, so a screen line that reads ok cannot end the answer."""

    def __init__(self, port, deadline, proc):
        last = None
        while True:
            if proc.poll() is not None:
                raise Failed("ue2emu ended at start (exit %s)" % proc.returncode)
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
                break
            except OSError as e:
                last = e
            if time.time() > deadline:
                raise Failed("the control port 127.0.0.1:%d did not open: %s" % (port, last))
            time.sleep(0.2)
        self.sock.settimeout(120)
        self.f = self.sock.makefile("rw", encoding="utf-8", errors="replace", newline="\n")

    def cmd(self, line):
        self.f.write(line + "\n")
        self.f.flush()
        out, block = [], None
        while True:
            got = self.f.readline()
            if not got:
                raise Failed("the control port closed (after %r)" % line)
            got = got.rstrip("\n")
            if block is not None:
                out.append(got)
                if got == block:
                    block = None
            elif re.fullmatch(r"--- \S+ ---", got):
                out.append(got)
                block = got
            elif got == "ok":
                return out
            elif got.startswith("error"):
                raise Failed("control %r: %s" % (line, got))
            else:
                out.append(got)

    def c64_screen(self):
        out = self.cmd("c64screen")
        return out[1:-1] if len(out) >= 2 and out[0] == "--- c64 ---" and out[-1] == "--- c64 ---" else out

    def close(self):
        try:
            self.cmd("quit")
        except (Failed, OSError):
            pass
        try:
            self.sock.close()
        except OSError:
            pass


class Log:
    """ue2emu's log as it grows: poll() gives the lines completed since the last call."""

    def __init__(self, path):
        self.path, self.pos, self.part = path, 0, b""

    def poll(self):
        try:
            with open(self.path, "rb") as f:
                f.seek(self.pos)
                data = f.read()
        except OSError:
            return []
        self.pos += len(data)
        *done, self.part = (self.part + data).split(b"\n")
        return [l.decode("utf-8", "replace").strip() for l in done]


def wait_ready(ctl, proc, log, name, t0, deadline):
    """READY. from the C64 the application started. ue2emu's C64 shows READY. before the application starts the core (measured
    on trx64u.cor of 2026-11-24: READY. while the application still waits for its medium), so a READY. alone proves nothing. Taken
    is a READY. after three things: the base's line of the core's start (run.cc cs_step 3, "phase ROM files, then the core" or
    "phase Starting the core"); a screen without READY., sampled after that line (the application's ROM load and reset); the
    base's "[core] <name> released" (run.cc: boot_start returned running). The log is read before each screen, so a screen counts
    only for lines already written. The screen is sampled every 200 ms emulated (control `c64screen`, `wait 200`)."""
    released = "[core] %s released" % name
    seen = {}

    def mark(k, what):
        if k not in seen:
            seen[k] = (time.time() - t0, what)

    said = time.time()
    while True:
        try:
            for l in log.poll():
                if re.search(r"\] phase (ROM files, then the core|Starting the core)$", l):
                    mark("start", l)
                if released in l:
                    mark("released", l)
            screen = ctl.c64_screen()
            ready = "READY." in screen
            if ready and "start" not in seen:
                mark("ready0", "READY. on the screen before the core's start: the C64 of the power-up")
            if not ready and "start" in seen:
                mark("lost", "the screen without READY. (after the core's start)")
            if ready and "lost" in seen and "released" in seen:
                break
            if time.time() > deadline:
                raise Failed("no READY. from the core the application started, %d s after ue2emu's start (seen: %s); the screen:\n%s"
                             % (time.time() - t0, "; ".join("%.1f s %s" % v for _, v in sorted(seen.items(), key=lambda kv: kv[1][0])) or "nothing",
                                "\n".join("  |" + l for l in screen if l.strip())))
            if time.time() - said >= 30:
                say("waiting for READY: %d s" % (time.time() - t0))
                said = time.time()
            ctl.cmd("wait 200")
        except (Failed, OSError) as e:
            if proc.poll() is None:
                raise
            raise Failed("ue2emu ended before READY (exit %s; control: %s)" % (proc.returncode, e))
    mark("ready", "READY. on the screen:")
    say("READY. from the core the application started, %.1f s after ue2emu's start (wall clock):" % seen["ready"][0])
    for _, (t, what) in sorted(seen.items(), key=lambda kv: kv[1][0]):
        say("  %5.1f s  %s" % (t, what))
    for l in screen:
        if l.strip():
            say("           |" + l)


# ---- REST -----------------------------------------------------------------------------------------------------------------------------
class Rest:
    """The application's REST service on the forwarded TCP 80. No connection yet and 503 "starting" (rest.cc's start gate) are
    waited out until the deadline; a 401 is answered with a token from POST /v1/ui/grant (busy: 503, waited out too), which the
    service hands out while no token file exists."""

    def __init__(self, port, deadline):
        self.base = "http://127.0.0.1:%d" % port
        self.deadline = deadline
        self.token = None
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def _call(self, method, path):
        url = self.base + path + ((("&" if "?" in path else "?") + "t=" + self.token) if self.token else "")
        req = urllib.request.Request(url, data=b"" if method in ("POST", "PUT") else None, method=method)
        try:
            with self.opener.open(req, timeout=20) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()
        except (OSError, http.client.HTTPException) as e:
            return None, str(e).encode()

    def _until(self, method, path):
        while True:
            status, body = self._call(method, path)
            starting = status == 503 and (method == "POST" or b'"starting":true' in body)
            if (status is not None and not starting) or time.time() > self.deadline:
                return status, body
            time.sleep(0.5)

    def get(self, path):
        status, body = self._until("GET", path)
        if status == 401 and self.token is None:
            g, gbody = self._until("POST", "/v1/ui/grant")
            if g != 200:
                raise Failed("GET %s asks for a token; POST /v1/ui/grant: %s %s" % (path, g, gbody[:300].decode("utf-8", "replace")))
            self.token = json.loads(gbody.decode("utf-8"))["token"]
            say("rest: the service asks for a token; POST /v1/ui/grant gave one")
            status, body = self._until("GET", path)
        if status != 200:
            raise Failed("GET %s: %s %s" % (path, status, body[:300].decode("utf-8", "replace")))
        return json.loads(body.decode("utf-8"))

    def post(self, path, method="POST"):
        """POST (or PUT) path (the arguments in its query); the answer as JSON, whatever the status (an operation's failure is its "code")."""
        status, body = self._until(method, path)
        try:
            return json.loads(body.decode("utf-8"))
        except ValueError:
            raise Failed("%s %s: %s %s" % (method, path, status, body[:300].decode("utf-8", "replace")))

    def paged(self, path, key):
        """All entries of a paged list: from=0, then the page's "next" until it is null; every page's count the same, all of it."""
        out, frm, counts, pages = [], 0, set(), 0
        while frm is not None:
            d = self.get("%s?from=%d" % (path, frm))
            out += d[key]
            counts.add(d["count"])
            frm = d["next"]
            pages += 1
        if len(counts) != 1 or len(out) != counts.pop():
            raise Failed("GET %s: %d entries in %d pages, counts %s" % (path, len(out), pages, sorted(counts)))
        return out, pages


def arg_text(a):
    t = a["type"]
    lo = hi = ml = 0
    labels = ""
    if t == "int":
        lo, hi = a["min"], a["max"]
    elif t == "bool":
        hi = 1
    elif t == "enum":
        hi = len(a["labels"]) - 1
        labels = "|".join(a["labels"])
    elif t in ("string", "path", "slot"):
        ml = a["maxlen"]
    return "%s:%s:%d:%d:%d:%s" % (a["name"], t, lo, hi, ml, labels)


def export(rest):
    info = rest.get("/v1/info")
    say("rest: /v1/info: core %s %s, app %s, host %r: %d ops, %d states, %d events"
        % (info.get("core"), info.get("version"), info.get("app"), info.get("host"), info.get("ops"), info.get("state"), info.get("events")))
    ops, op_pages = rest.paged("/v1/ops", "ops")
    states, st_pages = rest.paged("/v1/state", "state")
    lines = ["\t".join(["op", o["name"]] + [arg_text(a) for a in o["args"]]) for o in ops]
    lines += ["state\t%s" % s["name"] for s in states]
    say("rest: %d ops (%d page(s) of /v1/ops), %d states (%d page(s) of /v1/state)" % (len(ops), op_pages, len(states), st_pages))
    return lines, len(ops), len(states)


# ---- TCP 4312 -------------------------------------------------------------------------------------------------------------------------
def ws_send(sock, opcode, payload):
    mask = os.urandom(4)
    n = len(payload)
    head = bytes([0x80 | opcode])
    if n < 126:
        head += bytes([0x80 | n])
    elif n < 65536:
        head += bytes([0x80 | 126]) + struct.pack(">H", n)
    else:
        head += bytes([0x80 | 127]) + struct.pack(">Q", n)
    sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


def ws_read(f, n):
    b = f.read(n)
    if len(b) != n:
        raise EOFError("closed after %d of %d bytes" % (len(b), n))
    return b


class WsClosed(EOFError):
    """The server's close frame: its code and reason."""

    def __init__(self, code, reason):
        EOFError.__init__(self, "the server closed the socket (%s%s)" % (code if code is not None else "no code", ": " + reason if reason else ""))
        self.code, self.reason = code, reason


def ws_message(f, sock):
    """The next text or binary message; a ping is answered, a close ends it (WsClosed)."""
    parts = []
    while True:
        b0, b1 = ws_read(f, 2)
        n = b1 & 0x7F
        if n == 126:
            n = struct.unpack(">H", ws_read(f, 2))[0]
        elif n == 127:
            n = struct.unpack(">Q", ws_read(f, 8))[0]
        mask = ws_read(f, 4) if b1 & 0x80 else None
        data = ws_read(f, n)
        if mask:
            data = bytes(c ^ mask[i % 4] for i, c in enumerate(data))
        op = b0 & 0x0F
        if op == 9:
            ws_send(sock, 10, data)
        elif op == 8:
            raise WsClosed(struct.unpack(">H", data[:2])[0] if len(data) >= 2 else None, data[2:].decode("utf-8", "replace"))
        elif op != 10:
            parts.append(data)
            if b0 & 0x80:
                return b"".join(parts)


def ws_open(port, target):
    """A WebSocket to TCP 4312 upgraded with the request target `target` (its query: av=, t=, client=): the socket and its reader."""
    sock = socket.create_connection(("127.0.0.1", port), timeout=20)
    try:
        f = sock.makefile("rb")
        key = base64.b64encode(os.urandom(16)).decode()
        sock.sendall(("GET %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                      "Sec-WebSocket-Version: 13\r\n\r\n" % (target, port, key)).encode())
        head = []
        while True:
            line = f.readline()
            if not line:
                raise EOFError("closed during the handshake")
            if line in (b"\r\n", b"\n"):
                break
            head.append(line.decode("latin-1").strip())
        want = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        accept = [h.split(":", 1)[1].strip() for h in head[1:] if h.lower().startswith("sec-websocket-accept:")]
        if not head or " 101 " not in head[0] + " " or accept != [want]:
            raise EOFError("no WebSocket upgrade: %s" % " / ".join(head))
        return sock, f
    except BaseException:
        sock.close()
        raise


def ws_call(sock, f, method, rid=1, params=None):
    """One JSON-RPC 2.0 call on an open WebSocket; the answer to it, as text (messages that answer something else are passed over)."""
    req = {"jsonrpc": "2.0", "id": rid, "method": method}
    if params is not None:
        req["params"] = params
    ws_send(sock, 1, json.dumps(req).encode())
    while True:
        text = ws_message(f, sock).decode("utf-8", "replace")
        try:
            if json.loads(text).get("id") == rid:
                return text
        except ValueError:
            continue


def ws_refused(port, target):
    """The refusal a connection upgraded with `target` gets before it says anything: the first id-null error (as JSON, None when there was none)
    and the close frame's code and reason."""
    sock, f = ws_open(port, target)
    try:
        err = None
        while True:
            try:
                text = ws_message(f, sock).decode("utf-8", "replace")
            except WsClosed as c:
                return err, c.code, c.reason
            try:
                j = json.loads(text)
            except ValueError:
                continue
            if "error" in j and j.get("id") is None and err is None:
                err = j
    finally:
        sock.close()


def rpc_once(port, method, target="/?av=0"):
    """One JSON-RPC 2.0 call over the WebSocket of TCP 4312, upgraded with `target`; the answer to it, as text."""
    sock, f = ws_open(port, target)
    try:
        text = ws_call(sock, f, method)
        try:
            ws_send(sock, 8, struct.pack(">H", 1000))
        except OSError:
            pass
        return text
    finally:
        sock.close()


def holder_target(token, client="emu"):
    """The request target of a client that drives the board (U46 D2): av=0, the UI service's token, its name."""
    return "/?av=0&t=%s&client=%s" % (urllib.parse.quote(token, safe=""), urllib.parse.quote(client, safe=""))


def ping(port, deadline, target):
    """The answer to ping on a connection upgraded with `target`. No server yet, no upgrade, or a refusal (an id-null error, then a close)
    are tried again until the deadline; an error answer to the ping itself is not."""
    last = None
    while True:
        try:
            text = rpc_once(port, "ping", target)
            if "result" not in json.loads(text):
                raise Failed("TCP 4312 (127.0.0.1:%d) answered ping with: %s" % (port, text))
            return text
        except (OSError, EOFError, ValueError) as e:
            last = str(e)
        if time.time() > deadline:
            raise Failed("TCP 4312 (127.0.0.1:%d) gave no ping result; last: %s" % (port, last))
        time.sleep(1)


# ---- U46: ping's device and limits (P2), the handshake (P1) (docs/specs/U46-c64re-native-rpc.md §3.1, §3.9, D7) -----------------------------
VIDEO_KEYS = ("model", "videoStandard", "chip", "cyclesPerLine", "linesPerFrame", "cyclesPerFrame", "cpuHz", "frameRate", "canvas")


def u46_ping(answer, man):
    """ping's "device" and "limits" (§3.9): product a name, core and core_version the .cor's (the hand-over names the core; pack_cor.sh's
    --version is the manifest's and the app's), firmware_version and firmware_git what "build" says, video trxmon's identity with the canvas of
    the stream's frame (384 x 272, 384 x 240 at 60 Hz); limits max_upload 8454144 and max_chunk 11904."""
    r = json.loads(answer)["result"]
    d, lim, b = r.get("device"), r.get("limits"), r.get("build", {})
    bad = []
    if lim != {"max_upload": 8454144, "max_chunk": 11904}:
        bad.append("limits %s" % json.dumps(lim))
    if not isinstance(d, dict) or sorted(d) != sorted(["product", "core", "core_version", "firmware_version", "firmware_git", "video"]):
        raise Failed("u46: ping's device is not the six members of §3.9: %s" % json.dumps(d))
    if not isinstance(d["product"], str) or not d["product"]:
        bad.append("product %r" % d["product"])
    if d["core"] != man["name"]:
        bad.append("core %r, the .cor's name %r" % (d["core"], man["name"]))
    if d["core_version"] != man["version"]:
        bad.append("core_version %r, the .cor's version %r" % (d["core_version"], man["version"]))
    for k in ("firmware_version", "firmware_git"):
        if d[k] != b.get(k) or not d[k]:
            bad.append("%s %r, build's %r" % (k, d[k], b.get(k)))
    v = d["video"]
    if not isinstance(v, dict) or tuple(v) != VIDEO_KEYS:
        bad.append("video's members %s" % (list(v) if isinstance(v, dict) else v))
    else:
        want = {"width": 384, "height": 240 if v["videoStandard"] == "NTSC" else 272}
        if v["canvas"] != want:
            bad.append("canvas %s at %s, the stream's frame is %s" % (v["canvas"], v["videoStandard"], want))
    if bad:
        raise Failed("u46: ping: " + "; ".join(bad))
    say("u46: ping's device and limits: %s" % json.dumps({"device": d, "limits": lim}))


def u46_handshake(port, token, deadline):
    """Under the base's gate (the REST service asked for a token): no t= refused with -32010 and a wrong t= with -32011, both id null and close
    1008 with the message as the reason, and neither holds the board (the holder gets in right after); with t= and client=emu the ping answers;
    a second connection meanwhile is refused with -32001, data {port: 4312}, close 1013, its reason naming "emu". A busy refusal while the
    connection before is still being dropped is tried again (at most 10 s)."""
    def refusal(what, target, code, close):
        t_end = min(deadline, time.time() + 10)
        while True:
            err, ccode, reason = ws_refused(port, target)
            if code != -32001 and err and err["error"].get("code") == -32001 and time.time() < t_end:
                time.sleep(0.2)                                    # the connection before is still the holder
                continue
            break
        e = (err or {}).get("error", {})
        ok = e.get("code") == code and ccode == close and bool(reason) and e.get("message") == reason
        say("u46: %s: %s, close %s -> %s" % (what, json.dumps(err), ccode, "ok" if ok else "WRONG"))
        if not ok:
            raise Failed("u46: %s: want error %d with id null and close %d with the message as its reason; got %s, close %s %r"
                         % (what, code, close, json.dumps(err), ccode, reason))
        return e

    refusal("no t=", "/?av=0&client=emu", -32010, 1008)
    wrong = "0" * 32 if token != "0" * 32 else "1" * 32
    refusal("a wrong t=", "/?av=0&t=%s&client=emu" % wrong, -32011, 1008)
    sock, f = holder(port, token, deadline)
    try:
        say("u46: t= and client=emu: ping answers; the board is held")
        e = refusal("a second connection while emu holds", "/?av=0", -32001, 1013)
        m = re.search(r"held by emu \(([0-9.]+):[0-9]+\)", e.get("message", ""))
        if not m or e.get("data") != {"port": 4312}:
            raise Failed("u46: the busy refusal does not name emu with its address or lacks data {port: 4312}: %s" % json.dumps(e))
        return m.group(1)
    finally:
        ws_close(sock)


def holder(port, token, deadline):
    """A connection that holds the board (t= and client=emu) and has had its ping answered: the socket and its reader. A refusal while the connection
    before is still being dropped is tried again (at most 10 s)."""
    t_end = min(deadline, time.time() + 10)
    while True:
        sock, f = ws_open(port, holder_target(token))
        try:
            text = ws_call(sock, f, "ping")
            break
        except WsClosed as c:                                      # the connection before is still being dropped
            sock.close()
            if time.time() > t_end:
                raise Failed("u46: t= and client=emu: refused (%s %r)" % (c.code, c.reason))
            time.sleep(0.2)
    if "result" not in json.loads(text):
        sock.close()
        raise Failed("u46: t= and client=emu: ping answered %s" % text)
    return sock, f


def ws_close(sock):
    try:
        ws_send(sock, 8, struct.pack(">H", 1000))
    except OSError:
        pass
    sock.close()


# ---- U46 P3: the streams (§3.7, D5, D9; the FPGA's generators as ue2emu models them, its spec S24) -------------------------------------------------
VIC_DGRAM, AUDIO_DGRAM = 780, 770                                  # S24 §3: 12 + 768 (4 lines of 384 pixels, 4 bits), 2 + 192 stereo s16le frames


def udp_listener():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8 << 20)
    s.bind(("127.0.0.1", 0))
    return s


def udp_take(s, seconds):
    """Every datagram that reaches s within `seconds`."""
    out, t_end = [], time.time() + seconds
    while True:
        left = t_end - time.time()
        if left <= 0:
            return out
        s.settimeout(left)
        try:
            out.append(s.recv(2048))
        except socket.timeout:
            return out


def vic_check(dgrams):
    """The VIC datagrams as S24 §3 (and the receiver it names) reads them: 780 bytes, "<HHHHBBH" seq, frame, line (bit 15: the frame's last), width 384,
    4 lines, 4 bits, encoding 0; a PAL frame is 68 of them, lines 0 to 268. The count, the frames seen, the complete ones."""
    frames, bad = {}, []
    for d in dgrams:
        if len(d) != VIC_DGRAM:
            bad.append("a datagram of %d bytes" % len(d))
            continue
        seq, frame, line, width, lines, bits, enc = struct.unpack_from("<HHHHBBH", d)
        if (width, lines, bits, enc) != (384, 4, 4, 0) or (line & 0x7FFF) % 4 or (line & 0x7FFF) > 268 or bool(line & 0x8000) != ((line & 0x7FFF) == 268):
            bad.append("header seq %d frame %d line 0x%04x width %d lines %d bits %d encoding %d" % (seq, frame, line, width, lines, bits, enc))
            continue
        frames.setdefault(frame, set()).add(line & 0x7FFF)
    complete = sum(1 for ls in frames.values() if ls == set(range(0, 272, 4)))
    return len(dgrams), len(frames), complete, bad[:5]


def audio_check(dgrams):
    """The audio datagrams (S24 §3): 770 bytes, a 16-bit sequence and 192 stereo s16le frames. The count, the sequence steps that are not +1, the bad sizes."""
    sizes = [len(d) for d in dgrams if len(d) != AUDIO_DGRAM]
    seqs = [struct.unpack_from("<H", d)[0] for d in dgrams if len(d) == AUDIO_DGRAM]
    gaps = sum(1 for a, b in zip(seqs, seqs[1:]) if (b - a) & 0xFFFF != 1)
    return len(dgrams), gaps, sizes[:5]


def u46_streams(port, token, host, deadline):
    """stream/start sends the FPGA's picture and sound (in ue2emu its stream generators, S24) to `host`, the address the guest sees this script's
    connections come from (the busy refusal names it): ue2emu's user-mode network hands a datagram to that address to this machine's 127.0.0.1. Each
    kind: started, the datagrams arrive as S24 §3 lays them out, stream/stop answers and they stop; ping lists both methods; a kind of its own and no ip
    are refused with -32602; then both started and the holder's connection closed: its end stops them (D9). The two-byte datagrams the base's
    stream.start_to sends while it asks ARP for the address are not stream datagrams and are left out."""
    def call(sock, f, method, params):
        a = json.loads(ws_call(sock, f, method, params=params))
        if "result" not in a:
            raise Failed("u46: %s %s: %s" % (method, json.dumps(params), json.dumps(a)))
        return a["result"]

    def data(s, seconds):
        return [d for d in udp_take(s, seconds) if len(d) != 2]

    def silent(s, what):
        data(s, 1.0)                                               # what was on its way when the stream stopped
        late = data(s, 2.0)
        if late:
            raise Failed("u46: %s: %d datagrams still came 1 to 3 s after it" % (what, len(late)))

    lv, la = udp_listener(), udp_listener()
    try:
        ports = {"video": lv.getsockname()[1], "audio": la.getsockname()[1]}
        sock, f = holder(port, token, deadline)
        try:
            methods = json.loads(ws_call(sock, f, "ping"))["result"]["capabilities"]["methods"]
            if "stream/start" not in methods or "stream/stop" not in methods:
                raise Failed("u46: ping's methods lack stream/start or stream/stop: %s" % methods)
            for params, want in (({"kind": "debug", "ip": host}, "kind must be"), ({"kind": "video"}, "ip is needed")):
                a = json.loads(ws_call(sock, f, "stream/start", params=params))
                if a.get("error", {}).get("code") != -32602 or want not in a["error"].get("message", ""):
                    raise Failed("u46: stream/start %s: want -32602 (%s), got %s" % (json.dumps(params), want, json.dumps(a)))
            say("u46: streams: ping lists stream/start and stream/stop; kind \"debug\" and no ip refused with -32602")
            for kind, s, check in (("video", lv, vic_check), ("audio", la, audio_check)):
                dest = "%s:%d" % (host, ports[kind])
                r = call(sock, f, "stream/start", {"kind": kind, "ip": host, "port": ports[kind]})
                if r != {"kind": kind, "dest": dest, "message": "Streaming to %s" % dest}:
                    raise Failed("u46: stream/start %s: %s" % (kind, json.dumps(r)))
                got = data(s, 3.0)
                res = check(got)
                say("u46: stream/start %s -> %s; 3 s at 127.0.0.1:%d: %s" % (kind, json.dumps(r), ports[kind], json.dumps(res)))
                if not got or res[-1] or (kind == "video" and not res[2]):
                    raise Failed("u46: the %s stream: %s" % (kind, json.dumps(res)))
                r = call(sock, f, "stream/stop", {"kind": kind})
                if r != {"kind": kind, "stopped": True}:
                    raise Failed("u46: stream/stop %s: %s" % (kind, json.dumps(r)))
                silent(s, "stream/stop %s" % kind)
                say("u46: stream/stop %s -> %s; none came 1 to 3 s after it" % (kind, json.dumps(r)))
            for kind in ("video", "audio"):
                call(sock, f, "stream/start", {"kind": kind, "ip": host, "port": ports[kind]})
            n = (len(data(lv, 1.0)), len(data(la, 1.0)))
            if not all(n):
                raise Failed("u46: both streams started: video %d, audio %d datagrams in 1 s" % n)
        finally:
            ws_close(sock)
        silent(lv, "the holder's end (D9), video")
        silent(la, "the holder's end (D9), audio")
        say("u46: both streams started (%d video, %d audio datagrams in 1 s), the holder closed: none came 1 to 3 s after (D9)" % n)
    finally:
        lv.close()
        la.close()


# ---- U46 P4: uploads into the core's own folder (§3.10, D13) --------------------------------------------------------------------------------------------
def u46_uploads(port, token, deadline, rest, ctl, stick, cid):
    """A PRG and a D64 uploaded over TCP 4312 land in the core's own folder on the stick (/Usb0/cores/<id>/c64re, the .cor's medium), byte for byte on
    the host after ue2emu's usb-sync; the PRG keeps its name, the D64 named disk.bin gets the extension of its content; the next upload/begin removed
    the PRG (no medium holds it) and keeps the D64 while drive A holds it (mounted through REST); a second upload/begin, a chunk out of order, one over
    max_chunk, size 0 and one over the maximum are refused with their codes; a hash that differs is refused and its file removed; an upload the
    holder leaves open is removed at its end (D9)."""
    folder, host = "/Usb0/cores/%s/c64re" % cid, os.path.join(stick, "cores", cid, "c64re")
    b = Bench(rest, ctl, "u46")

    def answer(sock, f, method, params):
        return json.loads(ws_call(sock, f, method, params=params))

    def result(sock, f, method, params):
        a = answer(sock, f, method, params)
        if "result" not in a:
            raise Failed("u46: %s %s: %s" % (method, json.dumps({k: (v if k != "data_b64" else "...") for k, v in params.items()}), json.dumps(a)))
        return a["result"]

    def refused(sock, f, method, params, code, words):
        a = answer(sock, f, method, params)
        e = a.get("error", {})
        if e.get("code") != code or words not in e.get("message", ""):
            raise Failed("u46: %s: want %d (%s), got %s" % (method, code, words, json.dumps(a)))
        return e["message"]

    def chunks(sock, f, uid, data, start=0):
        for o in range(start, len(data), 11904):
            r = result(sock, f, "upload/chunk", {"id": uid, "offset": o, "data_b64": base64.b64encode(data[o:o + 11904]).decode()})
            if r != {"received": min(o + 11904, len(data))}:
                raise Failed("u46: upload/chunk at %d: %s" % (o, r))

    def begin(sock, f, name, data, sha=None):
        r = result(sock, f, "upload/begin", {"name": name, "size": len(data), "sha256": sha or hashlib.sha256(data).hexdigest()})
        if set(r) != {"id", "max_chunk"} or r["max_chunk"] != 11904:
            raise Failed("u46: upload/begin %s: %s" % (name, r))
        return r["id"]

    def on_stick():
        ctl.cmd("usb-sync")
        return sorted(os.listdir(host)) if os.path.isdir(host) else []

    prg = b"\x01\x08" + bytes((i * 7) & 0xFF for i in range(13000))
    d64 = bytes((i // 256 + i) & 0xFF for i in range(174848))
    sock, f = holder(port, token, deadline)
    try:
        methods = json.loads(ws_call(sock, f, "ping"))["result"]["capabilities"]["methods"]
        missing = [m for m in ("upload/begin", "upload/chunk", "upload/end", "upload/abort") if m not in methods]
        if missing:
            raise Failed("u46: ping's methods lack %s" % missing)
        uid = begin(sock, f, "hello.prg", prg)
        refused(sock, f, "upload/begin", {"name": "x.prg", "size": 1, "sha256": "0" * 64}, -32013, "end or abort " + uid)
        refused(sock, f, "upload/chunk", {"id": uid, "offset": 5, "data_b64": "AAAA"}, -32602, "chunks come in order")
        refused(sock, f, "upload/chunk", {"id": uid, "offset": 0, "data_b64": base64.b64encode(b"\0" * 11905).decode()}, -32602, "at most 11904")
        chunks(sock, f, uid, prg)
        r = result(sock, f, "upload/end", {"id": uid})
        if r != {"path": "%s/%s-hello.prg" % (folder, uid[1:]), "size": len(prg), "sha256": hashlib.sha256(prg).hexdigest()}:
            raise Failed("u46: upload/end of the PRG: %s" % r)
        name = os.path.basename(r["path"])
        have = on_stick()
        if have != [name] or open(os.path.join(host, name), "rb").read() != prg:
            raise Failed("u46: the stick's %s after the PRG: %s" % (folder, have))
        say("u46: uploads: the PRG (%d bytes, 2 chunks) -> %s, on the stick byte for byte; a second begin, a chunk out of order and one over max_chunk "
            "refused" % (len(prg), r["path"]))
        uid = begin(sock, f, "disk.bin", d64)
        chunks(sock, f, uid, d64)
        r = result(sock, f, "upload/end", {"id": uid})
        if r != {"path": "%s/%s-disk.d64" % (folder, uid[1:]), "size": len(d64), "sha256": hashlib.sha256(d64).hexdigest()}:
            raise Failed("u46: upload/end of the D64: %s" % r)
        dname = os.path.basename(r["path"])
        have = on_stick()
        if have != [dname] or open(os.path.join(host, dname), "rb").read() != d64:
            raise Failed("u46: the stick's %s after the D64 (the PRG removed by its begin): %s" % (folder, have))
        say("u46: uploads: the D64 as disk.bin (%d bytes, %d chunks) -> %s, on the stick byte for byte; the PRG removed by its begin"
            % (len(d64), (len(d64) + 11903) // 11904, r["path"]))
        b.op("drive.mount", slot="iec:drive_a", path=r["path"], mode="ro")
        if b.state("drive.drive_a.path") != r["path"]:
            raise Failed("u46: drive A does not hold %s: %r" % (r["path"], b.state("drive.drive_a.path")))
        for size in (0, 8454145):
            refused(sock, f, "upload/begin", {"name": "x.prg", "size": size, "sha256": "0" * 64}, -32013, "1 to 8454144 bytes")
        uid = begin(sock, f, "bad.prg", b"abc", hashlib.sha256(b"abd").hexdigest())
        chunks(sock, f, uid, b"abc")
        refused(sock, f, "upload/end", {"id": uid}, -32013, "the file is removed")
        uid = begin(sock, f, "gone.prg", prg)
        chunks(sock, f, uid, prg[:11904])
    finally:
        ws_close(sock)
    sock, f = holder(port, token, deadline)                           # in once the one before is dropped
    ws_close(sock)
    have = on_stick()
    if have != [dname]:
        raise Failed("u46: the stick's %s at the end: %s (want the mounted %s only)" % (folder, have, dname))
    b.op("drive.eject", slot="iec:drive_a")
    say("u46: uploads: drive A holding the D64, the next begins kept it; size 0 and 8454145 refused (-32013); a wrong hash refused, its file "
        "removed; an upload left open removed at the holder's end (D9): the stick holds %s only" % dname)


# ---- U46 P5: media and programs (§3.3) ---------------------------------------------------------------------------------------------------------------
# The test media are made here, none of them game data: a BASIC line that pokes two bytes into the cassette buffer, a machine-code routine at $C000 with
# two entries, a D64 with a directory and that BASIC file in it, an 8 KiB cartridge whose cold start writes three bytes into RAM at $C000 and then
# cycles the border colour. RAMTAS clears pages 0, 2 and 3 at every reset, so a byte in the cassette buffer is the program's own.
MARK = 0x033C
CART_MARK = b"CRT"


def u46_basic():
    """10 POKE828,66:POKE829,67 at $0801 (the tokens: POKE $97)."""
    body = b"\x97" + b"828,66:" + b"\x97" + b"829,67" + b"\x00"
    nxt = 0x0801 + 4 + len(body)
    return b"\x01\x08" + struct.pack("<HH", nxt, 10) + body + b"\x00\x00"


def u46_code():
    """At $C000: LDA #$41, STA $033C, RTS; at $C006: LDA #$5A, STA $033D, JMP $C00B (it stays there)."""
    return b"\x00\xc0" + bytes([0xA9, 0x41, 0x8D, 0x3C, 0x03, 0x60, 0xA9, 0x5A, 0x8D, 0x3D, 0x03, 0x4C, 0x0B, 0xC0])


def u46_d64(name, files):
    """A 35-track D64: the BAM at 18/0 (disk name `name`, id "U4"), one directory block at 18/1, each file's bytes from track 17 on in one block (a file
    here is less than 254 bytes)."""
    secs = [21] * 17 + [19] * 7 + [18] * 6 + [17] * 5
    img = bytearray(174848)

    def off(t, s):
        return (sum(secs[:t - 1]) + s) * 256

    used = {(18, 0), (18, 1)} | {(17, i) for i in range(len(files))}
    bam = bytearray(256)
    bam[0:4] = bytes([18, 1, 0x41, 0])
    for t in range(1, 36):
        free = [s for s in range(secs[t - 1]) if (t, s) not in used]
        bits = sum(1 << s for s in free)
        bam[4 * t:4 * t + 4] = bytes([len(free), bits & 0xFF, (bits >> 8) & 0xFF, (bits >> 16) & 0xFF])
    bam[0x90:0xAB] = name.encode().ljust(16, b"\xa0") + b"\xa0\xa0U4\xa02A\xa0\xa0\xa0\xa0"
    img[off(18, 0):off(18, 0) + 256] = bam
    d = bytearray(256)
    d[0:2] = bytes([0, 0xFF])
    for i, (fname, data) in enumerate(files):
        if len(data) > 254:
            raise ValueError("u46_d64: one block per file")
        e = bytearray(30)
        e[0], e[1], e[2] = 0x82, 17, i
        e[3:19] = fname.encode().ljust(16, b"\xa0")
        e[28:30] = struct.pack("<H", 1)
        d[2 + 32 * i:32 + 32 * i] = e
        blk = bytearray(256)
        blk[0:2] = bytes([0, len(data) + 1])
        blk[2:2 + len(data)] = data
        img[off(17, i):off(17, i) + 256] = blk
    img[off(18, 1):off(18, 1) + 256] = d
    return bytes(img)


def u46_crt():
    """A normal 8 KiB cartridge (CRT type 0, EXROM low, GAME high): CBM80 at $8004; its cold start at $8009 writes "CRT" to $C000-$C002, then counts the
    border colour up for ever."""
    rom = bytearray(b"\xff" * 0x2000)
    rom[0:9] = bytes([0x09, 0x80, 0x09, 0x80, 0xC3, 0xC2, 0xCD, 0x38, 0x30])
    code = [0x78, 0xA2, 0xFF, 0x9A]
    for i, ch in enumerate(CART_MARK):
        code += [0xA9, ch, 0x8D, i, 0xC0]
    loop = 0x8009 + len(code)
    code += [0xEE, 0x20, 0xD0, 0x4C, loop & 0xFF, loop >> 8]
    rom[9:9 + len(code)] = bytes(code)
    head = b"C64 CARTRIDGE   " + struct.pack(">IHHBB", 0x40, 0x0100, 0, 0, 1) + bytes(6) + b"U46 TEST".ljust(32, b"\0")
    return head + b"CHIP" + struct.pack(">IHHHH", 0x10 + len(rom), 0, 0, 0x8000, len(rom)) + bytes(rom)


class Rpc:
    """One connection that holds the board, for the checks of a part: calls with their answers checked, uploads, the C64's memory read over the RPC."""

    def __init__(self, port, token, deadline, ctl, tag):
        self.sock, self.f = holder(port, token, deadline)
        self.ctl, self.tag = ctl, tag

    def answer(self, method, params=None):
        return json.loads(ws_call(self.sock, self.f, method, params=params))

    def ok(self, method, params=None):
        a = self.answer(method, params)
        if "result" not in a:
            raise Failed("%s: %s %s: %s" % (self.tag, method, json.dumps(params), json.dumps(a)))
        return a["result"]

    def refused(self, method, params, code, words):
        a = self.answer(method, params)
        e = a.get("error", {})
        if e.get("code") != code or words not in e.get("message", ""):
            raise Failed("%s: %s %s: want %d (%s), got %s" % (self.tag, method, json.dumps(params), code, words, json.dumps(a)))
        return e["message"]

    def upload(self, name, data):
        r = self.ok("upload/begin", {"name": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
        for o in range(0, len(data), 11904):
            self.ok("upload/chunk", {"id": r["id"], "offset": o, "data_b64": base64.b64encode(data[o:o + 11904]).decode()})
        return self.ok("upload/end", {"id": r["id"]})["path"]

    def mem(self, addr, n, lens="ram"):
        return bytes(self.ok("session/read_memory", {"addr": addr, "length": n, "lens": lens})["bytes"])

    def wait_mem(self, addr, want, what, lens="ram", seconds=30):
        """Until the C64's memory at addr holds `want` (read over the RPC every 200 ms of the machine's time)."""
        for _ in range(seconds * 5):
            got = self.mem(addr, len(want), lens)
            if got == want:
                return
            self.ctl.cmd("wait 200")
        raise Failed("%s: %s: $%04X holds %s, not %s; the screen:\n%s" % (self.tag, what, addr, got.hex(), want.hex(),
                                                                          "\n".join("  |" + l for l in self.ctl.c64_screen() if l.strip())))

    def where(self, method, r, want):
        """A result of a media, program, drive or machine method: `want`'s members as given, then "paused" false and a "pc" (§3)."""
        rest = {k: v for k, v in r.items() if k not in ("paused", "pc")}
        if rest != want or r.get("paused") is not False or not isinstance(r.get("pc"), int):
            raise Failed("%s: %s: %s, want %s and paused false, a pc" % (self.tag, method, json.dumps(r), json.dumps(want)))
        say("%s: %s -> %s" % (self.tag, method, json.dumps(r)))

    def close(self):
        ws_close(self.sock)


def typed(ctl, line, done, what, seconds=60):
    """A line typed on the C64's keyboard (ue2emu's control), RETURN, then until done(screen) (sampled every 500 ms of the machine's time)."""
    ctl.cmd("type " + line)
    ctl.cmd("key return")
    for _ in range(seconds * 2):
        ctl.cmd("wait 500")
        screen = ctl.c64_screen()
        if done(screen):
            return screen
    raise Failed("u46: %s: %r; the screen:\n%s" % (what, line, "\n".join("  |" + l for l in screen if l.strip())))


def ready_last(screen):
    lines = [l.strip() for l in screen if l.strip()]
    return bool(lines) and lines[-1] == "READY."


def u46_media(port, token, deadline, rest, ctl, stick, cid):
    """§3.3 against the core in ue2emu. Programs uploaded over the RPC: runtime/run_prg runs a BASIC file (BASIC RUN: its bytes poked), the machine code
    at its load address (SYS) and at a `run` address (it stays in its loop there); session/load_prg leaves the BASIC file placed, not run, with READY.:
    RUN typed on the keyboard runs it. A D64 with a directory: media/mount on drive 8 (the drive's path in the base's state), LOAD"$",8 and LIST typed show
    its name and its file; media/unmount empties the drive. A cartridge: media/mount runs it (its cold start writes RAM, CBM80 at $8004 through the CPU's
    view); the next upload/begin keeps its file while it runs (plat_media's role 0 names it: the P4 cleanup), media/unmount role "auto" takes it out,
    and the upload/begin after that removes the file. The results carry paused false and a pc; the refusals with their codes."""
    host = os.path.join(stick, "cores", cid, "c64re")
    b = Bench(rest, ctl, "u46")
    x = Rpc(port, token, deadline, ctl, "u46")

    def on_stick():
        ctl.cmd("usb-sync")
        return sorted(os.listdir(host)) if os.path.isdir(host) else []

    try:
        methods = x.ok("ping")["capabilities"]["methods"]
        missing = [m for m in ("media/mount", "media/unmount", "runtime/run_prg", "session/load_prg") if m not in methods]
        if missing:
            raise Failed("u46: ping's methods lack %s" % missing)
        x.refused("runtime/run_prg", {"bytes_b64": "AQhh"}, -32602, "upload it first")
        x.refused("media/mount", {"path": "/Usb0/none.d64"}, -32602, "cannot open /Usb0/none.d64")

        basic, code = u46_basic(), u46_code()
        p = x.upload("basic.prg", basic)
        x.where("runtime/run_prg", x.ok("runtime/run_prg", {"prg_path": p}), {"loadAddress": 0x0801, "action": "BASIC RUN"})
        x.wait_mem(MARK, b"\x42\x43", "the BASIC file run")
        q = x.upload("code.prg", code)
        x.where("runtime/run_prg", x.ok("runtime/run_prg", {"prg_path": q}), {"loadAddress": 0xC000, "action": "g $c000 (default = load address)"})
        x.wait_mem(MARK, b"\x41\x00", "the machine code run at its load address")
        x.refused("runtime/run_prg", {"prg_path": q, "run": "zz"}, -32602, "run must be an address")
        x.where("runtime/run_prg", x.ok("runtime/run_prg", {"prg_path": q, "run": "$C006"}), {"loadAddress": 0xC000, "action": "g $c006"})
        x.wait_mem(MARK, b"\x00\x5a", "the machine code run at $C006")
        pc = x.ok("debug/state")["pc"]
        if pc not in (0xC00B, 0xC00C, 0xC00D):
            raise Failed("u46: after run $C006 the CPU is at $%04X, not in the loop at $C00B" % pc)
        say("u46: run_prg: the BASIC file poked 66 67, the code at $C000 poked $41, at $C006 $5A and stays in its loop ($%04X)" % pc)

        p = x.upload("basic.prg", basic)
        x.refused("session/load_prg", {"prg_path": p, "load_address": 0x1000}, -32602, "load_address must be the file's own")
        x.refused("session/load_prg", {"prg_path": p, "run": 2049}, -32602, "runtime/run_prg does it")
        x.where("session/load_prg", x.ok("session/load_prg", {"prg_path": p, "load_address": 0x0801}),
                {"loadAddress": 0x0801, "endAddress": 0x0801 + len(basic) - 3, "bytesLoaded": len(basic) - 2, "reset": True})
        x.wait_mem(0x0801, basic[2:], "the BASIC file placed")
        if x.mem(MARK, 2) != b"\0\0":
            raise Failed("u46: session/load_prg ran the program: $033C holds %s" % x.mem(MARK, 2).hex())
        typed(ctl, "run", ready_last, "RUN after session/load_prg")
        x.wait_mem(MARK, b"\x42\x43", "RUN typed after session/load_prg")
        say("u46: load_prg: the file placed at $0801, not run ($033C 00 00), RUN typed ran it")

        disk = u46_d64("U46 DISK", [("HELLO", basic)])
        d = x.upload("disk.bin", disk)
        x.refused("media/mount", {"path": d, "unit": 9}, -32602, "unit 9: no drive there; drive A answers to 8")
        x.where("media/mount", x.ok("media/mount", {"path": d, "unit": 8}),
                {"mountedPath": d, "type": "d64", "slot": 8, "sha256": hashlib.sha256(disk).hexdigest()})
        if b.state("drive.drive_a.path") != d:
            raise Failed("u46: drive A does not hold %s: %r" % (d, b.state("drive.drive_a.path")))
        typed(ctl, 'load"$",8', lambda s: ready_last(s) and any("LOADING" in l for l in s), 'LOAD"$",8')
        screen = typed(ctl, "list", ready_last, "LIST")
        if not any('"U46 DISK' in l for l in screen) or not any('"HELLO"' in l for l in screen):
            raise Failed("u46: LIST of the mounted D64 lacks its name or its file:\n%s" % "\n".join("  |" + l for l in screen if l.strip()))
        say("u46: the D64 on drive 8: LOAD\"$\",8 and LIST show %s" % " / ".join(l.strip() for l in screen if "U46 DISK" in l or "HELLO" in l))
        p = x.upload("basic.prg", basic)
        x.refused("media/mount", {"path": p}, -32602, "a PRG goes to runtime/run_prg")
        if os.path.basename(d) not in on_stick():
            raise Failed("u46: the mounted D64 was removed by the next upload/begin")
        x.where("media/unmount", x.ok("media/unmount", {"unit": 8}), {"ok": True})
        if b.state("drive.drive_a.path"):
            raise Failed("u46: media/unmount left drive A holding %r" % b.state("drive.drive_a.path"))

        cart = u46_crt()
        c = x.upload("test.bin", cart)
        x.where("media/mount", x.ok("media/mount", {"path": c}),
                {"mountedPath": c, "type": "crt", "slot": "cartridge", "sha256": hashlib.sha256(cart).hexdigest()})
        x.wait_mem(0xC000, CART_MARK, "the cartridge's cold start")
        sig = x.mem(0x8004, 5, "cpu")
        if sig != b"\xc3\xc2\xcd\x38\x30":
            raise Failed("u46: the CPU sees %s at $8004, not the cartridge's CBM80" % sig.hex())
        x.ok("upload/abort", {"id": x.ok("upload/begin", {"name": "x.prg", "size": 1, "sha256": "0" * 64})["id"]})
        if os.path.basename(c) not in on_stick():
            raise Failed("u46: the running cartridge's file was removed by the next upload/begin (plat_media role 0 did not name it)")
        say("u46: the cartridge %s runs (RAM $C000 \"CRT\", CBM80 at $8004 through the CPU); the next upload/begin kept its file" % c)
        x.where("media/unmount", x.ok("media/unmount", {"role": "auto"}), {"ok": True})
        for _ in range(100):
            ctl.cmd("wait 200")
            if ready_last(ctl.c64_screen()) and x.mem(0x8004, 5, "cpu") != sig:
                break
        else:
            raise Failed("u46: after media/unmount role auto: no READY. or the cartridge still seen at $8004")
        x.ok("upload/abort", {"id": x.ok("upload/begin", {"name": "y.prg", "size": 1, "sha256": "0" * 64})["id"]})
        if os.path.basename(c) in on_stick():
            raise Failed("u46: the cartridge's file stayed after it was taken out and the next upload/begin ran")
        say("u46: media/unmount role auto took the cartridge out (READY., no CBM80 at $8004); the next upload/begin removed its file")
    finally:
        x.close()


# ---- U46 P6: drives and machine (§3.4, §3.5) -------------------------------------------------------------------------------------------------------
KINDS = {"1541": ["d64", "g64"], "1571": ["d64", "g64", "d71", "g71"], "1581": ["d81"]}


def u46_machine(port, token, deadline, rest, ctl, log):
    """§3.4 and §3.5 against the core in ue2emu. session/reset soft and cold: READY. again, a byte poked at $C000 still there (trx64u's core has no
    warm reset of its own, so both are the base's reset of the C64: held and let go, RAM kept). session/drive_status of drive 8 (its type, its kinds,
    the disk mounted for it); session/drive_power off: the status follows and LOAD"$",8 answers DEVICE NOT PRESENT; on: the disk is still in, LOAD"$",8
    and LIST show it; the bare press reinitializes it; session/drive_reset pulses it. session/power "on" refused (-32013); "off" answered first, then the
    log shows machine.power_off's answer (ue2emu's control module records it, the machine runs on). Each result with paused false and a pc."""
    x = Rpc(port, token, deadline, ctl, "u46")
    b = Bench(rest, ctl, "u46")
    try:
        methods = x.ok("ping")["capabilities"]["methods"]
        missing = [m for m in ("session/drive_status", "session/drive_power", "session/drive_reset", "session/reset", "session/power") if m not in methods]
        if missing:
            raise Failed("u46: ping's methods lack %s" % missing)

        for mode in ("soft", "cold"):
            typed(ctl, "poke49152,77", ready_last, "POKE before session/reset")
            r = x.ok("session/reset", {"mode": mode})
            if not isinstance(r.get("c64Cycles"), int):
                raise Failed("u46: session/reset %s: no c64Cycles: %s" % (mode, json.dumps(r)))
            x.where("session/reset", r, {"mode": mode, "c64Cycles": r["c64Cycles"]})
            for _ in range(100):
                ctl.cmd("wait 200")
                if ready_last(ctl.c64_screen()) and not any("POKE" in l.upper() for l in ctl.c64_screen()):
                    break
            else:
                raise Failed("u46: no READY. after session/reset %s:\n%s" % (mode, "\n".join("  |" + l for l in ctl.c64_screen() if l.strip())))
            if x.mem(0xC000, 1) != b"\x4d":
                raise Failed("u46: session/reset %s: $C000 holds %s, not the 4D poked before" % (mode, x.mem(0xC000, 1).hex()))
        x.refused("session/reset", {"mode": "warm"}, -32602, 'mode must be "soft" or "cold"')
        say("u46: session/reset soft and cold: READY. again, $C000 kept (4D)")

        s = x.ok("session/drive_status", {"unit": 8})
        dtype = s.get("type")
        if dtype not in KINDS:
            raise Failed("u46: drive 8 has no type: %s" % json.dumps(s))
        x.where("session/drive_status", s, {"device": 8, "powered": True, "type": dtype, "busId": 8, "disk": None, "kinds": KINDS[dtype]})
        disk = u46_d64("U46 DRIVE", [("PROBE", u46_basic())])
        d = x.upload("drive.bin", disk)
        x.ok("media/mount", {"path": d, "unit": 8})
        x.where("session/drive_status", x.ok("session/drive_status", {}),
                {"device": 8, "powered": True, "type": dtype, "busId": 8, "disk": {"path": d, "format": "d64"}, "kinds": KINDS[dtype]})
        x.refused("session/drive_status", {"unit": 9}, -32602, "unit 9: no drive there; drive A answers to 8")

        x.where("session/drive_power", x.ok("session/drive_power", {"unit": 8, "on": False}), {"device": 8, "powered": False})
        if x.ok("session/drive_status", {})["powered"] is not False or b.setting("Drive") != "Disabled":
            raise Failed("u46: drive_power off: the status or the setting Drive did not follow")
        typed(ctl, "?chr$(147)", ready_last, "the screen cleared")
        typed(ctl, 'load"$",8', lambda sc: ready_last(sc) and any("DEVICE NOT PRESENT" in l for l in sc), 'LOAD"$",8 with drive 8 off')
        x.where("session/drive_power", x.ok("session/drive_power", {"unit": 8, "on": True}), {"device": 8, "powered": True})
        if b.setting("Drive") != "Enabled":
            raise Failed("u46: drive_power on: the setting Drive is %r" % b.setting("Drive"))
        typed(ctl, "?chr$(147)", ready_last, "the screen cleared")
        typed(ctl, 'load"$",8', lambda sc: ready_last(sc) and any("LOADING" in l for l in sc), 'LOAD"$",8 with drive 8 on again')
        screen = typed(ctl, "list", ready_last, "LIST")
        if not any('"U46 DRIVE' in l for l in screen) or not any('"PROBE"' in l for l in screen):
            raise Failed("u46: after drive_power off and on the disk is not listed:\n%s" % "\n".join("  |" + l for l in screen if l.strip()))
        say("u46: drive_power off: status powered false, setting Disabled, LOAD\"$\",8 DEVICE NOT PRESENT; on: the disk still in, listed")
        x.where("session/drive_power", x.ok("session/drive_power", {}), {"device": 8, "reinitialized": True})
        x.refused("session/drive_power", {"on": 1}, -32602, "on must be true or false")
        x.where("session/drive_reset", x.ok("session/drive_reset", {"unit": 8}), {"device": 8})
        x.refused("session/drive_reset", {"held": True}, -32602, "cannot hold the line")
        s = x.ok("session/drive_status", {})
        if s["powered"] is not True or (s["disk"] or {}).get("path") != d:
            raise Failed("u46: after the bare press and drive_reset: %s" % json.dumps(s))
        typed(ctl, "?chr$(147)", ready_last, "the screen cleared")
        typed(ctl, 'load"$",8', lambda sc: ready_last(sc) and any("LOADING" in l for l in sc), 'LOAD"$",8 after drive_reset')
        x.ok("media/unmount", {"unit": 8})
        say("u46: drive_power bare press: reinitialized, powered; drive_reset: powered, the disk in, LOAD\"$\",8 loads")

        x.refused("session/power", {"op": "on"}, -32013, "the board cannot switch itself on")
        x.refused("session/power", {"op": "cycle"}, -32602, 'op must be "off"')
        lines = Log(log)
        lines.poll()
        r = x.ok("session/power", {"op": "off"})
        x.where("session/power", r, {"op": "off", "powered": False, "c64Cycles": r.get("c64Cycles")})
        want = "monitor: session/power off: Power off sent to the control module"
        for _ in range(50):
            ctl.cmd("wait 200")
            got = [l for l in lines.poll() if "session/power off" in l]
            if got:
                if not any(want in l for l in got):
                    raise Failed("u46: session/power off: the log says %s" % got)
                break
        else:
            raise Failed("u46: session/power off: no log line of machine.power_off in 10 s of the machine's time")
        x.ok("ping")
        say("u46: session/power off answered %s, then the log: %s (ue2emu's control module recorded it; the machine runs on)" % (json.dumps(r), want))
    finally:
        x.close()

# ---- U46 P7: the C64's keys and joysticks (§3.2) ---------------------------------------------------------------------------------------------------
# The 64 screen codes $00-$3F as the KERNAL's editor prints them for these characters, each typed with its key (and the left SHIFT for a shifted one):
# "@" $00, "A"-"Z" $01-$1A, "[" $1B, the pound sign $1C, "]" $1D, "^" (UP_ARROW) $1E, "_" (LARROW) $1F, the space $20, "!"-"?" $21-$3F.
U46_SET = "@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\u00a3]^_ !\"#$%&'()*+,-./0123456789:;<=>?"
U46_IN = 0x0340


def u46_inprg():
    """At $C000: $0342 = 0 and the NMI vector ($0318) on $C023 (INC $0342, RTI: each RESTORE counts); then for ever $DC00 = $7F (the keyboard's column 7
    driven, as the KERNAL's scan leaves it), $DC00 to $0340 (port 2's lines in bits 0-4) and $DC01 to $0341 (column 7's keys and port 1's lines)."""
    c = [0xA9, 0x00, 0x8D, 0x42, 0x03,                                  # LDA #0, STA $0342
         0xA9, 0x23, 0x8D, 0x18, 0x03, 0xA9, 0xC0, 0x8D, 0x19, 0x03,    # the NMI vector: $C023
         0xA9, 0x7F, 0x8D, 0x00, 0xDC,                                  # $C00F: LDA #$7F, STA $DC00
         0xAD, 0x00, 0xDC, 0x8D, 0x40, 0x03,                            # LDA $DC00, STA $0340
         0xAD, 0x01, 0xDC, 0x8D, 0x41, 0x03,                            # LDA $DC01, STA $0341
         0x4C, 0x0F, 0xC0,                                              # JMP $C00F
         0xEE, 0x42, 0x03, 0x40]                                        # $C023: INC $0342, RTI
    assert len(c) == 0x27 and c[0x0F] == 0xA9 and c[0x23] == 0xEE
    return b"\x00\xc0" + bytes(c)


def u46_ready(ctl, what):
    for _ in range(100):
        ctl.cmd("wait 200")
        if ready_last(ctl.c64_screen()):
            return
    raise Failed("u46: no READY. %s:\n%s" % (what, "\n".join("  |" + l for l in ctl.c64_screen() if l.strip())))


def u46_input(port, token, deadline, ctl):
    """§3.2 against the core in ue2emu, on the base's sources (MATRIX_KEYB and the joystick lines ue2emu feeds the C64 from). session/type with its
    defaults types ?CHR$(147) and PRINT 6*7 and RETURN: 42 on the screen, READY.; 64 characters twice and ten digits (138 taps: more than the base's
    queue of 127, the rest handed on by the poll) land in screen RAM as the editor's codes $00-$3F. A program copies CIA 1's ports: joystick_set and
    joystick_clear on port 2 ($DC00 bits 0-4) and port 1 ($DC01), key_down and key_up of SPACE and Q ($DC01 with column 7 driven), release_keys, a
    RESTORE tap (its NMI counted); session/reset and the holder's end let go of what was held. The refusals with their codes."""
    x = Rpc(port, token, deadline, ctl, "u46")
    try:
        methods = x.ok("ping")["capabilities"]["methods"]
        mine = ("session/type", "session/key_down", "session/key_up", "session/release_keys", "session/joystick_set", "session/joystick_clear")
        missing = [m for m in mine if m not in methods]
        if missing:
            raise Failed("u46: ping's methods lack %s" % missing)
        x.refused("session/screenshot", {}, -32601, "method not found: session/screenshot")
        x.refused("session/type", {"text": "A{"}, -32602, "character 2 (U+007B '{') has no key of the C64; nothing was typed")
        x.refused("session/type", {"text": "A", "hold_cycles": 10 ** 7}, -32602, "hold_cycles: at most")
        x.refused("session/key_down", {"key": "FOO"}, -32602, 'no key "FOO"')
        x.refused("session/key_down", {"key": "A", "at_cycle": 1}, -32602, "at_cycle is not taken")
        x.refused("session/joystick_set", {"port": 3, "fire": True}, -32602, "port must be 1 or 2")

        r = x.ok("session/type", {"text": "?CHR$(147)\n"})
        if r.get("queued") != 11 or not isinstance(r.get("c64Cycles"), int):
            raise Failed("u46: session/type: %s" % json.dumps(r))
        r = x.ok("session/type", {"text": "PRINT 6*7\n"})
        for _ in range(150):
            ctl.cmd("wait 200")
            screen = [l.strip() for l in ctl.c64_screen() if l.strip()]
            if screen[-3:] == ["PRINT 6*7", "42", "READY."]:
                break
        else:
            raise Failed("u46: session/type ?CHR$(147), PRINT 6*7: the screen:\n%s" % "\n".join("  |" + l for l in ctl.c64_screen() if l.strip()))
        say("u46: session/type (hold and gap 80,000 cycles) ?CHR$(147) and PRINT 6*7: the screen %s (%s)" % (" / ".join(screen), json.dumps(r)))

        x.ok("session/type", {"text": "?CHR$(147)\n"})
        u46_ready(ctl, "after ?CHR$(147)")
        pnt = x.mem(0xD1, 3)                                    # the editor's line ($D1/$D2) and column ($D3): where the next character goes
        at = pnt[0] + 256 * pnt[1] + pnt[2]
        if not 0x0400 <= at < 0x0400 + 1000 - 138:
            raise Failed("u46: the cursor's place after ?CHR$(147) is $%04X ($D1-$D3 %s)" % (at, pnt.hex()))
        text = U46_SET * 2 + "0123456789"
        r = x.ok("session/type", {"text": text, "hold_cycles": 39000, "gap_cycles": 19000})
        if r.get("queued") != 138:
            raise Failed("u46: session/type of 138 characters: %s" % json.dumps(r))
        x.wait_mem(at, bytes(range(64)) * 2 + bytes(range(0x30, 0x3A)), "138 characters typed (2 and 1 ticks)", seconds=60)
        x.ok("session/type", {"text": "\n"})
        u46_ready(ctl, "after the 138 characters")
        say("u46: session/type of 138 characters (the 64 of the screen codes $00-$3F twice, 0-9; 2 + 1 ticks each): screen RAM from $%04X (the cursor) "
            "holds them" % at)

        prg = x.upload("input.prg", u46_inprg())
        x.ok("runtime/run_prg", {"prg_path": prg})
        x.wait_mem(U46_IN, b"\x7f\xff\x00", "the CIA 1 copy with nothing held")
        for params, want, what in (({"port": 2, "fire": True}, b"\x6f\xff", "port 2 fire"),
                                   ({"port": 2, "up": True, "left": True}, b"\x7a\xff", "port 2 up and left"),
                                   ({"port": 1, "down": True, "right": True}, b"\x7a\xf5", "port 1 down and right, port 2 as it was")):
            if x.ok("session/joystick_set", params) != {"ok": True}:
                raise Failed("u46: session/joystick_set %s" % json.dumps(params))
            x.wait_mem(U46_IN, want, "joystick_set " + what)
        x.ok("session/joystick_clear", {"port": 2})
        x.wait_mem(U46_IN, b"\x7f\xf5", "joystick_clear port 2 (port 1 stays)")
        x.ok("session/joystick_clear", {})
        x.wait_mem(U46_IN, b"\x7f\xff", "joystick_clear both")
        say("u46: joystick_set/_clear: $DC00 7F -> 6F (port 2 fire) -> 7A (up, left); $DC01 F5 (port 1 down, right); cleared 7F FF")

        for method, key, want, held in (("session/key_down", "SPACE", b"\xef", ["SPACE"]), ("session/key_down", "Q", b"\xaf", ["SPACE", "Q"]),
                                        ("session/key_up", "SPACE", b"\xbf", ["Q"])):
            r = x.ok(method, {"key": key})
            if r != {"ok": True, "pressed": held}:
                raise Failed("u46: %s %s: %s, want pressed %s" % (method, key, json.dumps(r), held))
            x.wait_mem(U46_IN + 1, want, "%s %s" % (method, key))
        if x.ok("session/release_keys", {}) != {"ok": True}:
            raise Failed("u46: session/release_keys")
        x.wait_mem(U46_IN + 1, b"\xff", "release_keys")
        r = x.ok("session/key_down", {"key": "RESTORE"})
        if r != {"ok": True, "pressed": []}:
            raise Failed("u46: session/key_down RESTORE: %s" % json.dumps(r))
        x.wait_mem(U46_IN + 2, b"\x01", "one NMI of the RESTORE tap")
        x.ok("session/key_up", {"key": "RESTORE"})
        ctl.cmd("wait 500")
        if x.mem(U46_IN + 2, 1) != b"\x01":
            raise Failed("u46: RESTORE: %s NMIs after key_up, not 1" % x.mem(U46_IN + 2, 1).hex())
        say("u46: key_down SPACE, Q: $DC01 EF, AF; key_up SPACE: BF; release_keys: FF; key_down RESTORE: one NMI, key_up nothing more")

        x.ok("session/key_down", {"key": "SPACE"})
        x.ok("session/joystick_set", {"port": 2, "fire": True})
        x.wait_mem(U46_IN, b"\x6f\xef", "SPACE and port 2 fire before session/reset")
        x.ok("session/reset", {"mode": "soft"})
        u46_ready(ctl, "after session/reset")
        x.ok("runtime/run_prg", {"prg_path": x.upload("input.prg", u46_inprg())})
        x.wait_mem(U46_IN, b"\x7f\xff", "after session/reset: SPACE and port 2 let go")
        if x.ok("session/key_up", {"key": "Z"})["pressed"] != []:
            raise Failed("u46: session/reset left SPACE in this connection's pressed")
        say("u46: session/reset let go of SPACE and port 2's fire ($DC00 7F, $DC01 FF with the program run again)")

        x.ok("session/key_down", {"key": "Q"})
        x.ok("session/joystick_set", {"port": 2, "down": True})
        x.wait_mem(U46_IN, b"\x7d\xbf", "Q and port 2 down before the holder goes")
    finally:
        x.close()
    y = Rpc(port, token, deadline, ctl, "u46")
    try:
        y.wait_mem(U46_IN, b"\x7f\xff", "after the holder's end: Q and port 2 let go")
        say("u46: the holder's end let go of Q and port 2's down (the next holder reads $DC00 7F, $DC01 FF)")
        y.ok("session/reset", {"mode": "cold"})
        u46_ready(ctl, "after the last session/reset")
    finally:
        y.close()


# ---- U42: JiffyDOS, the ROM set (docs/specs/U42-jiffydos.md S1-S4; Kawari's K11 test, the names kept) ----------------------------------------------
# No JiffyDOS file may be in CI, so the test makes its ROMs from the emulator's own: the KERNAL 901227-03 and the 1541-II ROM with a marker in filler
# bytes (28 bytes $AA from $E4B7 in the KERNAL, 108 from $FF79 in the 1541-II ROM: never run), and the KERNAL with its reset vector zeroed (refused).
# The 1541 sums its ROM at power-on and stays off the bus when the sum is wrong (measured: DEVICE NOT PRESENT after the marker alone), so the drive
# ROM's marker is paid back in the filler after it: the byte sum and the ADC chain over the image stay the stock ROM's (k11_sum checks both).
# The C64 reads them back itself: PEEK of the KERNAL, the drive's own "M-R" over the serial bus (a BASIC program: GET# is no direct command), each
# into RAM at $033C/$0340 that machine.read_mem reads.
K11_DIR = "k11"
K11_KAT, K11_KMARK = 0xE4B7, b"K11J"
K11_DAT, K11_DMARK = 0xFF80, b"K11D"


def k11_sum(data):
    """The byte sum and an ADC chain (carry in from the byte before) over the image: equal for two images, the 1541's own sum is equal too."""
    a = c = 0
    for b in data:
        a += b + c
        c, a = a >> 8, a & 0xFF
    return sum(data), a, c


def k11_files(roms, stick, own):
    """The test ROMs on the stick (/Usb0/k11/) and the same three in the core's own roms folder `own` (U45: a bare name is read there); the stock bytes
    at the two marker places."""
    k = open(os.path.join(roms, "kernal.901227-03.bin"), "rb").read()
    d = open(os.path.join(roms, "1541-ii.bin"), "rb").read()
    ko, do = K11_KAT - 0xE000, K11_DAT - (0x10000 - len(d))
    if len(k) != 8192 or len(d) not in (16384, 32768) or k[ko:ko + 4] != b"\xaa" * 4 or d[do:do + 16] != b"\xaa" * 16:
        raise Failed("k11: the marker places are no filler in the emulator's KERNAL and 1541-II ROM")
    owe = 4 * 0xAA - sum(K11_DMARK)                                 # what the marker takes from the sum, paid back in the 12 filler bytes after it
    pay = bytearray(b"\xaa" * 12)
    for i in range(12):
        step = min(owe, 0xFF - 0xAA)
        pay[i] += step
        owe -= step
    dj = d[:do] + K11_DMARK + bytes(pay) + d[do + 16:]
    if owe or k11_sum(dj) != k11_sum(d):
        raise Failed("k11: the marked 1541 ROM does not keep the stock ROM's sum (%r, %r)" % (k11_sum(dj), k11_sum(d)))
    long_dir = os.path.join(stick, K11_DIR, U45_LONG)
    os.makedirs(long_dir)
    for name, data in (("jk.bin", k[:ko] + K11_KMARK + k[ko + 4:]), ("jkbad.bin", k[:0x1FFC] + b"\0\0" + k[0x1FFE:]),
                       ("jd1541.bin", dj)):
        for where in (os.path.join(stick, K11_DIR), own):
            with open(os.path.join(where, name), "wb") as f:
                f.write(data)
    with open(os.path.join(long_dir, "jd1541.bin"), "wb") as f:
        f.write(dj)
    return k[ko:ko + 4], d[do:do + 4]


class Bench:
    """The application and the C64 as the checks drive them: operations through REST, BASIC lines typed, memory read, the bytes at the two marker places,
    the menu's Reset. `tag` heads every line and failure."""

    def __init__(self, rest, ctl, tag):
        self.rest, self.ctl, self.tag = rest, ctl, tag

    def op(self, name, want_ok=True, **a):
        j = self.rest.post("/v1/ops/%s?%s" % (name, urllib.parse.urlencode(a)))
        if bool(j.get("code", 0) == 0) != want_ok:
            raise Failed("%s: %s %s: %s (wanted %s)" % (self.tag, name, a, j, "success" if want_ok else "a refusal"))
        return j

    def setting(self, key):
        return self.op("settings.get", key=key).get("msg", "")

    def state(self, name):
        return self.rest.get("/v1/state/%s" % name).get("value") or ""

    def basic(self, line):
        self.ctl.cmd("type " + line)
        self.ctl.cmd("key return")
        self.ctl.cmd("wait 1500")
        screen = self.ctl.c64_screen()
        if any("ERROR" in l for l in screen):
            raise Failed("%s: %r gave an error:\n%s" % (self.tag, line, "\n".join("  |" + l for l in screen if l.strip())))

    def mem(self, addr):
        j = self.op("machine.read_mem", address=addr, length=4)
        return base64.b64decode(j.get("data", ""))

    def kernal(self):
        self.basic("fori=0to3:poke828+i,peek(%d+i):next" % K11_KAT)
        return self.mem(828)

    def drive(self):                                                # GET# is no direct command: a program of two lines
        self.basic('1open15,8,15,"m-r"+chr$(%d)+chr$(%d)+chr$(4)' % (K11_DAT & 0xFF, K11_DAT >> 8))
        self.basic("2fori=0to3:get#15,a$:poke832+i,asc(a$+chr$(0)):next:close15")
        self.basic("run")
        return self.mem(832)

    def basic_rom(self):
        self.basic("fori=0to3:poke828+i,peek(%d+i):next" % U45_BAT)
        return self.mem(828)

    def char_rom(self):
        """The character ROM lies under the I/O area: a program banks it in with the CIA's timer interrupt stopped and out again (lines 1 and 3)."""
        self.basic("new")
        self.basic("1poke56334,peek(56334)and254:poke1,peek(1)and251")
        self.basic("2fori=0to3:poke828+i,peek(%d+i):next" % U45_CAT)
        self.basic("3poke1,peek(1)or4:poke56334,peek(56334)or1")
        self.basic("run")
        return self.mem(828)

    def note(self):
        return self.state("c64.jiffy")

    def expect(self, what, got, want):
        say("%s: %-62s %s" % (self.tag, what, "ok" if got == want else "WRONG: %r, wanted %r" % (got, want)))
        if got != want:
            raise Failed("%s: %s: %r, wanted %r (the row In use: %r)" % (self.tag, what, got, want, self.note()))

    def drive_reset(self):
        """ue2emu takes a new drive ROM only at a drive reset that begins after the ROM went in (c64-bridge drive.rs `update`: the power cycle on the
        rising reset edge with `rom_pending`); the board's drive runs from the DDR window and needs none (U42 S5). One drive reset, as the drive's own task
        "Reset Drive"."""
        self.op("drive.reset", slot="iec:drive_a")
        self.ctl.cmd("wait 2000")

    def reset(self):
        """The menu's Reset (task "Reset": machine.cold_reset), then the C64's start screen: the banner's BYTES FREE and READY., none of our lines.
        Through the alias PUT /v1/machine:reboot with the token: POST /v1/ops/machine.cold_reset asks in the menu first (rest.cc D18), the alias
        takes the token as the person's consent (serve_alias, T268 D2)."""
        j = self.rest.post("/v1/machine:reboot", "PUT")
        if j.get("code", 0) != 0 or j.get("errors"):
            raise Failed("%s: PUT /v1/machine:reboot: %s" % (self.tag, j))
        for _ in range(100):
            self.ctl.cmd("wait 200")
            screen = self.ctl.c64_screen()
            if any("BYTES FREE" in l for l in screen) and "READY." in screen and not any(l.startswith(("RUN", "FORI", "1OPEN")) for l in screen):
                # the menu's Reset holds the drive in reset ("Resets when C64 resets") from before the put to the release, so ue2emu's edge never comes
                self.drive_reset()
                return
        raise Failed("%s: no start screen after the reset:\n%s" % (self.tag, "\n".join("  |" + l for l in screen if l.strip())))


# ---- U45: the ROM rows (docs/specs/U45-rom-rows-own-folder.md S3; step 1 D1, D4; step 2 D2, D3, D4) ------------------------------------------------
# The emulator starts the core from its .cor (the hand-over names /Usb0/cores/<id>.cor), so the core has its own roms folder, /Usb0/cores/<id>/roms: the
# start's four ROMs and k11's three test files. A core without a .cor (no roms folder) is not started by this test. The stick's k11/ holds, beside k11's
# files: a BASIC and a character ROM with a marker (the BASIC's filler at $BF53, the last glyph rows of the character ROM), a 1541 ROM without its reset
# vector, jd1541.bin in a folder whose path is longer than REST settings.set takes (63) and in one below it longer than a row keeps (127), and three .cfg.
U45_LONG = "a-folder-whose-name-makes-the-path-longer-than-a-row"                   # k11/<this>/jd1541.bin: 73 characters
U45_LONGER = "and-a-second-folder-whose-name-takes-the-path-past-what-a-row-keeps"   # k11/<long>/<this>/jd1541.bin: 141 characters
U45_BAT, U45_BMARK = 0xBF53, b"U45B"
U45_CAT, U45_CMARK = 0xDFFC, b"U45C"
U45_CFG = {"old.cfg": "ROM for 1541 mode=jd1541.bin\nKernal ROM=jk.bin\n",       # bare names, as a .cfg from before step 2 holds them
           "std.cfg": "ROM for 1541 mode=1541.rom\n",                             # the 1541 row's default before step 2
           "bad.cfg": "JiffyDOS Kernal=/Usb0/k11/jkbad.bin\n"}                     # a KERNAL without reset vector (k11_checks S4)


def u45_files(roms, stick):
    """The files of the ROM row checks in the stick's k11/ (after k11_files); the stock BASIC and character ROM bytes at the two marker places."""
    b = open(os.path.join(roms, "basic.901226-01.bin"), "rb").read()
    c = open(os.path.join(roms, "characters.901225-01.bin"), "rb").read()
    d = open(os.path.join(roms, "1541-ii.bin"), "rb").read()
    bo, co = U45_BAT - 0xA000, U45_CAT - 0xD000
    if len(b) != 8192 or len(c) != 4096 or b[bo:bo + 4] != b"\xaa" * 4:
        raise Failed("u45: the BASIC's marker place is no filler, or the character ROM is not 4 KB")
    k11 = os.path.join(stick, K11_DIR)
    longer = os.path.join(k11, U45_LONG, U45_LONGER)
    os.makedirs(longer)
    for where, data in ((os.path.join(k11, "u45b.bin"), b[:bo] + U45_BMARK + b[bo + 4:]), (os.path.join(k11, "u45c.bin"), c[:co] + U45_CMARK + c[co + 4:]),
                        (os.path.join(k11, "jd1541bad.bin"), d[:-4] + b"\0\0" + d[-2:]),
                        (os.path.join(longer, "jd1541.bin"), open(os.path.join(k11, "jd1541.bin"), "rb").read())):
        with open(where, "wb") as f:
            f.write(data)
    for name, text in U45_CFG.items():
        with open(os.path.join(k11, name), "w") as f:
            f.write("[C64 Settings]\n" + text)
    return b[bo:bo + 4], c[co:co + 4]


# the six rows: key, operation (F3's "Set as ..." too), a file of the wrong size; then the files of a bad reset vector
U45_ROWS = (("Kernal ROM", "c64.set_kernal_rom", "u45c.bin"), ("Basic ROM", "c64.set_basic_rom", "u45c.bin"), ("Char ROM", "c64.set_char_rom", "jk.bin"),
            ("ROM for 1541 mode", "drive.set_1541_rom", "jk.bin"), ("JiffyDOS Kernal", "c64.set_jiffy_kernal", "jd1541.bin"),
            ("JiffyDOS 1541 ROM", "drive.set_jiffy_rom", "jk.bin"))
U45_NOVEC = (("Kernal ROM", "jkbad.bin"), ("ROM for 1541 mode", "jd1541bad.bin"), ("JiffyDOS Kernal", "jkbad.bin"), ("JiffyDOS 1541 ROM", "jd1541bad.bin"))


def u45_checks(rest, ctl, stock):
    """S3 (step 2): the six rows are file rows, empty at the start; each set by path through REST settings.set (the row's operation) is kept and reads
    back as the path, a file of the wrong size or (KERNAL, drive ROM) without reset vector is refused with the row unchanged; Kernal, Basic and Char
    act at once, the 1541 at the drive's next reset (ue2emu's drive takes a ROM only then), the JiffyDOS rows at the next reset (k11_checks); "" (No
    file) clears a row and the built-in ROM runs again. D1: a bare name, through the operation and from a .cfg ("Load settings" keeps the text without
    the operation), is read in the own roms folder. D4: F3's operation is the row's, which keeps up to 127 characters (REST settings.set 63).
    stock: the stock bytes at the markers: KERNAL, drive ROM, BASIC, character ROM."""
    b = Bench(rest, ctl, "u45")
    stock_k, stock_d, stock_b, stock_c = stock
    usb = "/Usb0/%s/" % K11_DIR
    for key, _, _ in U45_ROWS:
        b.expect("D2 %s: empty at the start (a file row has no default)" % key, b.setting(key), "")
    for key, _, wrong in U45_ROWS:
        msg = b.op("settings.set", want_ok=False, key=key, value=usb + wrong).get("msg", "")
        b.expect("D3 %s: %s (wrong size) refused, the row unchanged" % (key, wrong), (b.setting(key), "bytes, not" in msg), ("", True))
    for key, bad in U45_NOVEC:
        msg = b.op("settings.set", want_ok=False, key=key, value=usb + bad).get("msg", "")
        b.expect("D3 %s: %s (no reset vector) refused, the row unchanged" % (key, bad), (b.setting(key), "reset vector" in msg), ("", True))
    for key, name in (("Kernal ROM", "jk.bin"), ("Basic ROM", "u45b.bin"), ("Char ROM", "u45c.bin"), ("ROM for 1541 mode", "jd1541.bin"),
                      ("JiffyDOS Kernal", "jk.bin"), ("JiffyDOS 1541 ROM", "jd1541.bin")):
        msg = b.op("settings.set", key=key, value=usb + name).get("msg", "")
        b.expect("D3 %s set by path: kept, the text is the path" % key, (b.setting(key), msg.startswith("%s is the %s" % (name, key))), (usb + name, True))
    b.expect("D3 Kernal ROM: its marker at once", b.kernal(), K11_KMARK)
    b.expect("D3 Basic ROM: its marker at once", b.basic_rom(), U45_BMARK)
    b.expect("D3 Char ROM: its marker at once", b.char_rom(), U45_CMARK)
    b.drive_reset()
    b.expect("D3 ROM for 1541 mode: its marker (the drive's next reset)", b.drive(), K11_DMARK)
    for key, _, _ in U45_ROWS:
        b.op("settings.set", key=key, value="")
        b.expect("D2 %s: \"\" (No file) clears the row" % key, b.setting(key), "")
    b.expect("D2 Kernal ROM empty: the built-in KERNAL at once", b.kernal(), stock_k)
    b.expect("D2 Basic ROM empty: the built-in BASIC at once", b.basic_rom(), stock_b)
    b.expect("D2 Char ROM empty: the built-in character ROM at once", b.char_rom(), stock_c)
    b.drive_reset()
    b.expect("D2 ROM for 1541 mode empty: the built-in drive ROM", b.drive(), stock_d)
    b.op("settings.set", key="Kernal ROM", value="jk.bin")
    b.expect("D1 Kernal ROM jk.bin (a bare name, the operation): kept as it is, its marker", (b.setting("Kernal ROM"), b.kernal()), ("jk.bin", K11_KMARK))
    b.op("settings.set", key="Kernal ROM", value="")
    b.op("settings.load_file", path=usb + "old.cfg")
    b.expect("D1 old.cfg (Load settings): the rows hold the bare names", (b.setting("ROM for 1541 mode"), b.setting("Kernal ROM")), ("jd1541.bin", "jk.bin"))
    b.drive_reset()
    b.expect("D1 old.cfg: ROM for 1541 mode jd1541.bin read in the roms folder", b.drive(), K11_DMARK)
    b.expect("D1 old.cfg: Kernal ROM before the reset (no operation ran)", b.kernal(), stock_k)
    b.reset()
    b.expect("D1 old.cfg: Kernal ROM jk.bin read in the roms folder at the reset", b.kernal(), K11_KMARK)
    b.op("settings.load_file", path=usb + "std.cfg")
    b.drive_reset()
    b.expect("D1 std.cfg: ROM for 1541 mode 1541.rom (the old default) is the built-in ROM", (b.setting("ROM for 1541 mode"), b.drive()), ("1541.rom", stock_d))
    b.op("settings.set", key="Kernal ROM", value="")
    b.op("settings.set", key="ROM for 1541 mode", value="")
    b.expect("D1 Kernal ROM empty again: the built-in KERNAL", b.kernal(), stock_k)
    b.op("drive.set_1541_rom", want_ok=False, path=usb + "jk.bin")
    b.expect("D4 F3 Set as 1541 ROM refuses an 8 KB file, the row unchanged", b.setting("ROM for 1541 mode"), "")
    long_path, longer_path = usb + U45_LONG + "/jd1541.bin", usb + U45_LONG + "/" + U45_LONGER + "/jd1541.bin"
    msg = b.op("settings.set", want_ok=False, key="ROM for 1541 mode", value=long_path).get("msg", "")
    b.expect("D4 REST settings.set refuses a path of %d characters (63)" % len(long_path), (b.setting("ROM for 1541 mode"), "too long" in msg), ("", True))
    msg = b.op("drive.set_1541_rom", path=long_path).get("msg", "")
    b.expect("D4 F3 Set as 1541 ROM keeps a path of %d characters" % len(long_path), (b.setting("ROM for 1541 mode"), msg), (long_path, "jd1541.bin is the ROM for 1541 mode"))
    msg = b.op("drive.set_1541_rom", want_ok=False, path=longer_path).get("msg", "")
    b.expect("D4 F3 refuses a path of %d characters, the row unchanged" % len(longer_path), (b.setting("ROM for 1541 mode"), "127 characters" in msg),
             (long_path, True))
    b.drive_reset()
    b.expect("D4 F3 Set as 1541 ROM: the file's marker", b.drive(), K11_DMARK)
    b.op("c64.set_kernal_rom", path=usb + "jk.bin")
    b.expect("D4 F3 Set as Kernal ROM: the row holds the path, the marker at once", (b.setting("Kernal ROM"), b.kernal()), (usb + "jk.bin", K11_KMARK))
    b.op("c64.set_kernal_rom", path="")
    b.op("drive.set_1541_rom", path="")
    b.drive_reset()
    b.expect("D4 both rows empty again: the built-in ROMs", (b.kernal(), b.drive()), (stock_k, stock_d))


# ---- U42: JiffyDOS, the ROM set (continued) -----------------------------------------------------------------------------------------------------
def k11_checks(rest, ctl, stock_k, stock_d):
    """S1-S4 and the moment (Alex 2026-12-16, T185 D3): a choice changes nothing until the menu's Reset (machine.cold_reset), not even when another
    row's live apply runs in between; after it the set runs. Standard runs the stock ROMs, JiffyDOS both files, a refused KERNAL leaves the stock
    one with the note, F3's operation refuses it, back to Standard (at the reset) the stock ROMs again. U45: the KERNAL file by its bare name in the
    core's own roms folder, the 1541 file by its path on the stick; F3 stores the path. Since step 2 the row's operation refuses a KERNAL without reset
    vector, so it reaches the row from a .cfg ("Load settings" keeps the text without the operation), and the reset's check refuses it."""
    b = Bench(rest, ctl, "k11")
    op, kernal, drive, note, expect, reset = b.op, b.kernal, b.drive, b.note, b.expect, b.reset
    usb = "/Usb0/%s/" % K11_DIR
    expect("S1 Standard: KERNAL $%04X" % K11_KAT, kernal(), stock_k)
    expect("S1 Standard: drive ROM $%04X (M-R)" % K11_DAT, drive(), stock_d)
    op("settings.set", key="JiffyDOS Kernal", value="jk.bin")
    op("settings.set", key="JiffyDOS 1541 ROM", value=usb + "jd1541.bin")
    msg = op("settings.set", key="ROM Set", value="JiffyDOS").get("msg", "")
    expect("D3 ROM set JiffyDOS: the message names the reset", msg.endswith("(takes effect at the next reset)"), True)
    expect("D3 before the reset: KERNAL stock", kernal(), stock_k)
    op("settings.set", key="Kernal ROM", value="")                  # the operation of "Kernal ROM" (U45 D3: it puts the machine's ROMs)
    op("drive.fx_misc", value=0)                                    # and the live apply of the drive rows
    expect("D3 another row's apply before the reset: KERNAL stock", kernal(), stock_k)
    expect("D3 before the reset: drive ROM stock (M-R)", drive(), stock_d)
    expect("D3 before the reset: the row In use", note(), "JiffyDOS at the next reset")
    reset()
    expect("S2 JiffyDOS after the reset: the KERNAL marker (by bare name)", kernal(), K11_KMARK)
    expect("S3 JiffyDOS after the reset: the 1541 file's marker (M-R)", drive(), K11_DMARK)
    expect("S3 the row In use", note(), "Kernal JiffyDOS, 1541 JiffyDOS")
    op("settings.set", want_ok=False, key="JiffyDOS Kernal", value=usb + "jkbad.bin")
    expect("U45 D3 the row's operation refuses a KERNAL without reset vector", b.setting("JiffyDOS Kernal"), "jk.bin")
    op("settings.load_file", path=usb + "bad.cfg")
    expect("U45 bad.cfg (Load settings): the row holds the file", b.setting("JiffyDOS Kernal"), usb + "jkbad.bin")
    expect("D3 another KERNAL file, before the reset: the marker still", kernal(), K11_KMARK)
    expect("D3 the row In use: new files at the next reset", note().endswith("; new files at the next reset"), True)
    reset()
    expect("S4 a KERNAL without reset vector: the stock one runs", kernal(), stock_k)
    expect("S4 the row In use says so", note().split(",")[0], "Kernal stock (refused)")
    op("c64.set_jiffy_kernal", want_ok=False, path=usb + "jkbad.bin")
    say("k11: %-62s ok" % "S4 F3 Set as JiffyDOS Kernal refuses it")
    msg = op("c64.set_jiffy_kernal", path=usb + "jk.bin").get("msg", "")
    expect("U45 D4 F3 Set as JiffyDOS Kernal: the row holds the path", b.setting("JiffyDOS Kernal"), usb + "jk.bin")
    expect("U45 D4 F3 Set as JiffyDOS Kernal: nothing copied (the message)", msg, "jk.bin is the JiffyDOS Kernal (at the next reset)")
    reset()
    expect("S2 F3 Set as JiffyDOS Kernal, the reset: the marker", kernal(), K11_KMARK)
    op("settings.set", key="ROM Set", value="Standard")
    expect("D3 Standard chosen, before the reset: the marker still", kernal(), K11_KMARK)
    expect("D3 the row In use: Standard at the next reset", note().endswith("; Standard at the next reset"), True)
    reset()
    expect("S1 back to Standard after the reset: KERNAL", kernal(), stock_k)
    expect("S1 back to Standard after the reset: drive ROM (M-R)", drive(), stock_d)
    expect("S1 back to Standard: the row In use is empty", note(), "")


# ---- the run --------------------------------------------------------------------------------------------------------------------------
def run(args, work, state):
    """The run; `state` gets the log, the process and the control connection as they come, for finish() whatever happens."""
    man, recs, cor = read_cor(args.cor)
    cid, name, version = man["id"], man["name"], man["version"]
    say("cor: %s: %s (id %s, version %s), %d bytes, sha256 %s; records %s; record 6 %s, 7 %s, 8 %s"
        % (args.cor, name, cid, version, len(cor), hashlib.sha256(cor).hexdigest(), " ".join(str(t) for t in sorted(recs)),
           *("%d bytes" % len(recs[t]) if t in recs else "none" for t in (6, 7, 8))))
    say("work:", work)
    image = run_image(args.app, man, recs[3], work)

    roms = os.path.join(work, "roms")
    shutil.copytree(args.roms, roms)
    stick = os.path.join(work, "stick")
    core = os.path.join(stick, "cores", cid, "roms")
    os.makedirs(core)
    for src, dst in CORE_ROMS:
        shutil.copyfile(os.path.join(roms, src), os.path.join(core, dst))
    with open(os.path.join(stick, "cores", cid + ".cor"), "wb") as f:      # the bytes checked above, whatever the file holds by now
        f.write(cor)
    stock_k, stock_d = k11_files(roms, stick, core)
    stock_b, stock_c = u45_files(roms, stick)

    base = [args.ue2emu, "run"] + BOARD + ["--firmware", image, "--roms", roms, "--c64-roms", roms]
    sd = make_sd(base, work)

    ctl_port, rest_port, mon_port = free_ports(3)
    cmd = base + ["--flash", os.path.join(work, "flash.bin"), "--usb-dir", stick, "--usb-dir-work", os.path.join(work, "usbwork"),
                  "--sd", sd, "--headless", "--speed", "max", "--control", "127.0.0.1:%d" % ctl_port, "--net", "user",
                  "--hostfwd", "tcp:127.0.0.1:%d:80,tcp:127.0.0.1:%d:4312" % (rest_port, mon_port),
                  "--handover", "path=/Usb0/cores/%s.cor,core=%s,id=%s,version=%s" % (cid, name, cid, version),
                  "--max-seconds", str(args.timeout + 60)]
    say("ue2emu:", shlex.join(cmd))
    say("ports: control 127.0.0.1:%d, REST 127.0.0.1:%d -> 80, monitor 127.0.0.1:%d -> 4312" % (ctl_port, rest_port, mon_port))
    log = os.path.join(work, "emu.log")
    state["log"] = log
    with open(log, "w") as f:
        t0 = time.time()
        state["proc"] = proc = subprocess.Popen(cmd, stdout=f, stderr=subprocess.STDOUT, cwd=work, start_new_session=True)
    deadline = t0 + args.timeout
    state["ctl"] = ctl = Control(ctl_port, deadline, proc)
    wait_ready(ctl, proc, Log(log), name, t0, deadline)
    rest = Rest(rest_port, deadline)
    state["lines"], state["ops"], state["states"] = export(rest)
    if not rest.token:
        raise Failed("the REST service asked for no token: the base does not gate, which the U46 handshake checks need")
    answer = ping(mon_port, deadline, holder_target(rest.token))
    say("ping (TCP 4312 at 127.0.0.1:%d, t= and client=emu), %.1f s after ue2emu's start: %s" % (mon_port, time.time() - t0, answer))
    u46_ping(answer, man)
    host = u46_handshake(mon_port, rest.token, deadline)
    say("u46: handshake checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u46_streams(mon_port, rest.token, host, deadline)
    say("u46: stream checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u46_uploads(mon_port, rest.token, deadline, rest, ctl, stick, cid)
    say("u46: upload checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u46_media(mon_port, rest.token, deadline, rest, ctl, stick, cid)
    say("u46: media and program checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u46_machine(mon_port, rest.token, deadline, rest, ctl, log)
    say("u46: drive and machine checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u46_input(mon_port, rest.token, deadline, ctl)
    say("u46: key and joystick checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u45_checks(rest, ctl, (stock_k, stock_d, stock_b, stock_c))
    say("u45: ROM row checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    k11_checks(rest, ctl, stock_k, stock_d)
    say("k11: JiffyDOS checks done, %.1f s after ue2emu's start" % (time.time() - t0))


def finish(state):
    """Ends ue2emu (control quit, then its process group) and prints its log's key lines."""
    proc, ctl, log = state.get("proc"), state.get("ctl"), state.get("log")
    if ctl:
        ctl.close()
    if proc:
        say("ue2emu ended, exit %s" % stop_group(proc, 30))
    if log and os.path.exists(log):
        say("ue2emu log (%s), the start:" % log)
        for l in log_tail(log, 100000):
            if KEY_LINES.search(l) and not NOT_KEY.search(l):
                say("  " + l.rstrip())


def check(lines, golden):
    want = [l for l in open(golden, encoding="utf-8").read().splitlines() if l.strip() and not l.startswith("#")]
    have, gold = set(lines), set(want)
    missing, extra = sorted(gold - have), sorted(have - gold)
    say("check against %s (%d lines; the app's list %d lines):" % (golden, len(want), len(lines)))
    say("missing from the app: %d" % len(missing))
    for l in missing:
        say("  " + l)
    say("not in the golden: %d" % len(extra))
    for l in extra:
        say("  " + l)
    return not missing and not extra


def main():
    p = argparse.ArgumentParser(description="The operations and states trx64u's application registers, read from it in ue2emu.")
    p.add_argument("--cor", required=True, help="the bundle, e.g. software/trx64u/build/cor/trx64u.cor")
    p.add_argument("--app", required=True, help="its app: build/app/app.elf (with symbols) or app.bin")
    p.add_argument("--ue2emu", default=UE2EMU, help="the emulator (default %(default)s)")
    p.add_argument("--roms", default=ROMS, help="the emulator's ROM folder, copied into the work directory (default %(default)s)")
    p.add_argument("--work", help="a new or empty directory for the run (default: a temporary one)")
    p.add_argument("--out", help="the list (default: stdout)")
    p.add_argument("--check", metavar="GOLDEN", help="compare the list with this one (e.g. software/trx64u/base/ops_trx64u.txt)")
    p.add_argument("--timeout", type=int, default=300, help="seconds from ue2emu's start to the ping's answer (default %(default)s)")
    p.add_argument("--keep", action="store_true", help="keep the work directory")
    args = p.parse_args()
    for path, what in ((args.cor, "--cor"), (args.app, "--app"), (args.ue2emu, "--ue2emu")):
        if not os.path.isfile(path):
            p.error("%s: no file %s" % (what, path))
    for src, _ in CORE_ROMS:
        if not os.path.isfile(os.path.join(args.roms, src)):
            p.error("--roms: no %s in %s" % (src, args.roms))
    if args.check and not os.path.isfile(args.check):
        p.error("--check: no file %s" % args.check)
    if args.work:
        work = os.path.abspath(args.work)
        if os.path.exists(work) and (not os.path.isdir(work) or os.listdir(work)):
            p.error("--work: %s exists and is not an empty directory" % work)
        os.makedirs(work, exist_ok=True)
    else:
        work = tempfile.mkdtemp(prefix="emu_ops-")

    state, failed = {}, None
    try:
        try:
            run(args, work, state)
        except Failed as e:
            failed = str(e)
        except KeyboardInterrupt:
            failed = "interrupted"
        except Exception:                                          # a fault of this script: its traceback, and exit 2 (1 is the check's)
            traceback.print_exc()
            failed = "an exception in emu_ops.py (above)"
        finally:
            finish(state)
        if failed:
            say("FAILED:", failed)
            tail = log_tail(state["log"]) if "log" in state else []
            if tail:
                say("ue2emu log, the last %d lines:" % len(tail))
                for l in tail:
                    say("  " + l)
            return 2
        text = "\n".join(state["lines"]) + "\n"
        if args.out:
            with open(args.out, "w", encoding="utf-8") as f:
                f.write(text)
            say("wrote %s: %d ops, %d states" % (args.out, state["ops"], state["states"]))
        else:
            sys.stdout.write(text)
            sys.stdout.flush()
        return 1 if args.check and not check(state["lines"], args.check) else 0
    finally:
        if args.keep:
            say("kept:", work)
        else:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
