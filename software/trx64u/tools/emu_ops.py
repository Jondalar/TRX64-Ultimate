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
   the test ROMs, files of a wrong size or reset vector, two long folders and three .cfg files of the ROM row checks (U45); t56/ the
   emulator's 1571 ROM, a two-sided .d71 and a REU with a GEOS 1571 RAM drive (T56). The SD
   card: an empty FAT volume, built by a first short ue2emu run with --usb-dir (ue2emu builds a volume from a directory only for a
   stick; --sd takes an image).
 - ue2emu headless at full speed, the hand-over page naming /Usb0/cores/<id>.cor: the application reads records 6, 7 and 8 from
   there. The control port (docs/specs/S08) and the forwards of the guest's TCP 80 (REST) and 4312 (the monitor library's TRX64
   runtime server) are on free ports of 127.0.0.1.
 - It waits for READY. from the C64 the application started (wait_ready: ue2emu's C64 shows READY. before the core's start) and
   prints the screen with the times of the steps; exports the list (with the access key: the service asks for one when the core
   folder exists, and a made-up one, KEY, lies in the emulated flash as the host keeps it); checks that none of the Ultimate's REST routes answers (issue #69, no_ultimate_rest) and that GET / is the core's web page (U56, web_page); sends a JSON-RPC ping over WebSocket to TCP 4312 with that token (t=) and client=emu,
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
   and keys read back from CIA 1 by a program, a RESTORE tap's NMI, session/reset and the holder's end letting go); runs the Timewarp still
   checks (U47, u47_checks: the page opened through the menu shows the ring library's still, a scrub step paints it again, the page's close
   removes it, ring.still through REST, and no failure line of the still or the base's heap budget) and the scrub checks (u47_scrub_checks,
   ue2emu 0.8 and later); runs the ROM row checks (U45 step 2, u45_checks: the ten file rows set by path through REST, a wrong file
   refused, "" back to the built-in ROM, a bare name read in the core's own roms folder, F3 is the row's operation) and the JiffyDOS checks (U42, k11_checks: test ROMs
   made from the emulator's own on the stick's k11/ and in the roms folder, the ROM set across menu Resets, the C64 reading the KERNAL
   and the drive's ROM back) and the drive type checks (T56, t56_checks: the drive model and a .d71 refused on ue2emu's 1541-only
   drive, the 1571 ROM row, the GEOS 1571 RAM drive's two sides); a failure is exit 2; ends ue2emu (control `quit`, then its process group) and prints the lines of its log
   that show the start: the image, the hand-over, the core identified, the libraries loaded, the menu's refusals, the files written,
   the monitor's server, a halt, the time emulated.
 - It writes the list to --out (else stdout). --check compares the list with the golden as sets of lines (blank and # lines of the
   golden left out, as descrec.py's load_ops does).
Everything but the list goes to stderr. Exit 0: done (and the list equals the golden); 1: the list differs from the golden; 2: no
list, no ping answer, a handshake, stream, upload, media, drive, machine, input, Timewarp still or scrub, ROM row, JiffyDOS or drive type check failed (the reason, and the end of ue2emu's log).
Defaults: --ue2emu $UE2EMU, else ~/Development/u64-emulator/target/release/ue2emu; --roms $UE2EMU_ROMS, else
~/Development/u64-emulator/firmware/1541ultimate/roms; --timeout 300, the seconds from ue2emu's start to the ping's answer (ue2emu
gets --max-seconds of that plus 60, so it ends by itself when this script cannot end it).
The module is also the .cor reader of ci/lane.sh (step deliver) and tools/release_trx64u.sh: read_cor, and for the sub-apps the fw-
pre-release ships beside the .cor (U20 D22) cor_files and check_subapps.
"""
import argparse
import base64
import gzip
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
# --icap: the ICAP loader our bitstream answers with (ultimate_sys.vhd), so that with the hand-over page the base takes the board for a MultiCore one, as when
# the host starts the core: its settings beside the core, no Temp disk
BOARD = ["--board", "c64u", "--caps", "25E40A02", "--trx-io", "on", "--icap"]
CAPS = {"xc7a50t": "25E40A02", "xc7a100t": "35E40A02"}      # the FPGA type is the top nibble (2, 3); the .cor's manifest names the part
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


KEY = "trx_MadeUpKeyForTheTestsNotARealOne01234"     # the board's access key (MultiCore T360 D17, D18), made up: "trx_" and 36 letters and digits
FAT_SECTOR = 4096


def fat12_key(img, base, data):
    """Writes /trx/ui.token into the FAT12 volume at `base` of the flash image `img`, as the firmware formatted it: one FAT, 4096-byte sectors, no
    folder trx yet. ui.token is no 8.3 name: a long-name entry and its alias UI~1.TOK."""
    spc, reserved, fats, nroot, total = struct.unpack_from("<BHBHH", img, base + 13)
    fatsz = struct.unpack_from("<H", img, base + 22)[0]
    if struct.unpack_from("<H", img, base + 11)[0] != FAT_SECTOR or fats != 1:
        raise Failed("the flash volume at %#x is not laid out as the firmware formats it" % base)
    fat, root = base + reserved * FAT_SECTOR, base + (reserved + fatsz) * FAT_SECTOR
    data0, size = root + nroot * 32, spc * FAT_SECTOR
    clusters = (total - (data0 - base) // FAT_SECTOR) // spc

    def take(content):
        """One free cluster with this content (what goes in here fits one), its chain ended."""
        for n in range(2, clusters + 2):
            at = fat + n * 3 // 2
            w = struct.unpack_from("<H", img, at)[0]
            if (w >> 4 if n & 1 else w & 0xFFF) == 0:
                struct.pack_into("<H", img, at, w | (0xFFF0 if n & 1 else 0x0FFF))
                img[data0 + (n - 2) * size:data0 + (n - 1) * size] = content.ljust(size, b"\0")
                return n
        raise Failed("the flash volume is full")

    def dirent(name, attr, first, length, lower=0):
        return name + bytes([attr, lower]) + bytes(13) + struct.pack("<HI", first, length)

    names = [bytes(img[e:e + 11]) for e in range(root, root + nroot * 32, 32)]
    if b"TRX        " in names:
        raise Failed("the flash volume has a folder trx already")
    slot = next(i for i, n in enumerate(names) if n[0] in (0, 0xE5))
    alias = b"UI~1    TOK"
    ck = 0
    for c in alias:
        ck = ((ck & 1) << 7) + (ck >> 1) + c & 0xFF
    u = "ui.token".encode("utf-16le") + b"\0\0"
    u += b"\xFF" * (26 - len(u))
    long_name = b"\x41" + u[:10] + bytes([0x0F, 0, ck]) + u[10:22] + b"\0\0" + u[22:]
    key = take(data)
    folder = take(b"")
    at = data0 + (folder - 2) * size
    entries = dirent(b".".ljust(11), 0x10, folder, 0) + dirent(b"..".ljust(11), 0x10, 0, 0) + long_name + dirent(alias, 0x20, key, len(data))
    img[at:at + len(entries)] = entries
    img[root + slot * 32:root + slot * 32 + 32] = dirent(b"TRX        ", 0x10, folder, 0, 0x08)      # 0x08: the name in lower case (FatFs)


def key_flash(work):
    """The board's flash for the run: the volume the make_sd run formatted, with the access key where the host keeps it (/Flash/trx/ui.token)."""
    with open(os.path.join(work, "mk_sd", "flash.bin"), "rb") as f:
        img = bytearray(f.read())
    at = [o for o in range(0, len(img), FAT_SECTOR) if img[o:o + 11] == b"\xEB\xFE\x90MSDOS5.0"]
    if len(at) != 1:
        raise Failed("the flash of the SD volume run holds %d FAT volumes, not one" % len(at))
    fat12_key(img, at[0], KEY.encode("ascii"))
    path = os.path.join(work, "flash.bin")
    with open(path, "wb") as f:
        f.write(img)
    return path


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


POST_TIMEOUT = 120                                                          # s; a slow CI machine takes more than 20 for some


# ---- REST -----------------------------------------------------------------------------------------------------------------------------
class Rest:
    """The application's REST service on the forwarded TCP 80. No connection yet and 503 "starting" (rest.cc's start gate) are
    waited out until the deadline. The first call goes out without the access key: a service that asks for one (401) gets KEY from then on."""

    def __init__(self, port, mon_port, deadline):
        self.base = "http://127.0.0.1:%d" % port
        self.mon_port = mon_port                                    # TCP 4312, for Bench.reset
        self.deadline = deadline
        self.token = None
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def _call(self, method, path):
        url = self.base + path + ((("&" if "?" in path else "?") + "t=" + self.token) if self.token else "")
        req = urllib.request.Request(url, data=b"" if method in ("POST", "PUT") else None, method=method)
        try:
            with self.opener.open(req, timeout=20 if method == "GET" else POST_TIMEOUT) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()
        except socket.timeout as e:                                 # sent, no answer: the application may still run it, so it is not sent again
            if method != "GET":
                raise Failed("%s %s: no answer in %d s" % (method, path, POST_TIMEOUT))
            return None, str(e).encode()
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
            self.token = KEY
            say("rest: the service asks for the access key: the one in the flash")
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


# The Ultimate's REST routes, which trx64u leaves out (issue #69, desc.toml no_ultimate_rest): the methods and paths of the SDK's block ultimate_rest
# (api.md 5.7.2, 5.7.3), with the arguments a call of them needs, so that a route that is there would do its work.
ULTIMATE_REST = (
    ("PUT", "/v1/machine:reset"), ("PUT", "/v1/machine:reboot"), ("PUT", "/v1/machine:poweroff"), ("PUT", "/v1/machine:reload_roms"),
    ("GET", "/v1/machine:readmem?address=0400&length=1"), ("PUT", "/v1/machine:writemem?address=C000&data=00"),
    ("POST", "/v1/machine:writemem?address=C000"), ("GET", "/v1/machine:input"), ("POST", "/v1/machine:input"),
    ("PUT", "/v1/runners:run_prg?file=/Usb0/none.prg"), ("PUT", "/v1/runners:load_prg?file=/Usb0/none.prg"),
    ("PUT", "/v1/runners:run_crt?file=/Usb0/none.crt"), ("POST", "/v1/runners:run_prg"), ("POST", "/v1/runners:load_prg"),
    ("POST", "/v1/runners:run_crt"), ("GET", "/v1/drives"), ("PUT", "/v1/drives/a:mount?image=/Usb0/none.d64"), ("PUT", "/v1/drives/a:remove"),
    ("PUT", "/v1/drives/a:on"), ("PUT", "/v1/drives/a:off"), ("PUT", "/v1/drives/a:reset"), ("PUT", "/v1/streams/video:start?ip=192.0.2.2"),
    ("PUT", "/v1/streams/video:stop"), ("PUT", "/v1/streams/audio:stop"), ("GET", "/v1/configs"), ("PUT", "/v1/configs:reset_to_default"),
    ("PUT", "/v1/apps:run_file?app=/Usb0/none.u2a"), ("GET", "/v1/version"))


def no_ultimate_rest(rest):
    """Every route of ULTIMATE_REST answers 404 "No such route" with the token, and /v1/info says so; the base's own doors still answer."""
    for method, path in ULTIMATE_REST:
        status, body = rest._until(method, path)
        if status != 404 or b"No such route" not in body:
            raise Failed("rest: %s %s: want 404 No such route, got %s %s" % (method, path, status, body[:200].decode("utf-8", "replace")))
    info = rest.get("/v1/info")
    if info.get("ultimate_rest") is not False:
        raise Failed("rest: /v1/info does not say ultimate_rest false: %s" % json.dumps(info)[:400])
    say("rest: %d routes of the Ultimate's REST API answer 404 No such route; /v1/info: ultimate_rest false" % len(ULTIMATE_REST))


def web_page(rest):
    """GET / is the running core's web page (the SDK's block web, U56), and /v1/ui/hello names this application and says it has a page: by that word the host's
    page in a browser loads itself again when the board starts the core."""
    status, body = rest._until("GET", "/")
    if body[:2] == b"\x1f\x8b":
        body = gzip.decompress(body)
    if status != 200 or b"<html" not in body[:4000].lower():
        raise Failed("web: GET /: want the page, got %s, %d bytes: %s" % (status, len(body), body[:200].decode("utf-8", "replace")))
    hello = rest.get("/v1/ui/hello")
    if hello.get("app") in (None, "host") or hello.get("page") is not True:
        raise Failed("web: /v1/ui/hello does not offer the core's page: %s" % json.dumps(hello)[:400])
    say("web: GET / is the core's page, %d bytes; /v1/ui/hello: %s" % (len(body), json.dumps(hello)))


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


class RpcSession:
    """JSON-RPC 2.0 over one WebSocket of TCP 4312 held open (the monitor library's server takes one client at a time, U46 D2): call() sends a
    request and returns the answer to it as text, notifications and other ids in between are passed over. token: the UI service's token, which
    the upgrade carries as t= with client= (holder_target): under the gate an upgrade without it is refused (U46 P1b)."""

    def __init__(self, port, token=None, client="emu"):
        self.sock, self.f = ws_open(port, holder_target(token, client) if token else "/?av=0")
        self.id = 0

    def call(self, method, params=None):
        self.id += 1
        return ws_call(self.sock, self.f, method, self.id, params)

    def result(self, method, params=None):
        """call(), the answer's result; an error answer is a failure."""
        j = json.loads(self.call(method, params))
        if "result" not in j:
            raise Failed("TCP 4312: %s %s answered %s" % (method, params, j))
        return j["result"]

    def close(self):
        try:
            ws_send(self.sock, 8, struct.pack(">H", 1000))
        except OSError:
            pass
        self.sock.close()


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
    the stream's frame (384 x 272, 384 x 240 at 60 Hz); the limits of U46 and U52."""
    r = json.loads(answer)["result"]
    d, lim, b = r.get("device"), r.get("limits"), r.get("build", {})
    bad = []
    if lim != {"max_upload": 8454144, "max_chunk": 11904, "max_frame": 16384, "stores": ["ram", "medium"], "stream_to_caller": True}:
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
    kind: started without an ip (U52 D6), the datagrams arrive as S24 §3 lays them out, stream/stop answers and they stop; ping lists both methods; a kind
    of its own and a bad port are refused with -32602; then both started and the holder's connection closed: its end stops them (D9). Nothing but
    stream datagrams comes."""
    def call(sock, f, method, params):
        a = json.loads(ws_call(sock, f, method, params=params))
        if "result" not in a:
            raise Failed("u46: %s %s: %s" % (method, json.dumps(params), json.dumps(a)))
        return a["result"]

    def data(s, seconds):
        return udp_take(s, seconds)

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
            for params, want in (({"kind": "debug", "ip": host}, "kind must be"), ({"kind": "video", "port": 0}, "port must be")):
                a = json.loads(ws_call(sock, f, "stream/start", params=params))
                if a.get("error", {}).get("code") != -32602 or want not in a["error"].get("message", ""):
                    raise Failed("u46: stream/start %s: want -32602 (%s), got %s" % (json.dumps(params), want, json.dumps(a)))
            say("u46: streams: ping lists stream/start and stream/stop; kind \"debug\" and port 0 refused with -32602")
            for kind, s, check in (("video", lv, vic_check), ("audio", la, audio_check)):
                dest = "%s:%d" % (host, ports[kind])
                r = call(sock, f, "stream/start", {"kind": kind, "port": ports[kind]})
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
                call(sock, f, "stream/start", {"kind": kind, "port": ports[kind]})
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
        if set(r) != {"id", "frame_id", "max_chunk"} or r["max_chunk"] != 11904 or r["id"] != "u%d" % r["frame_id"]:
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
        if set(r.pop("ms", {})) != {"receive", "write", "hash"}:
            raise Failed("u46: upload/end without its times: %s" % r)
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
        if set(r.pop("ms", {})) != {"receive", "write", "hash"}:
            raise Failed("u46: upload/end without its times: %s" % r)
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

    def download(self, path, remove=False):
        """The device's file at `path` over download/* (U51), its hash checked; with `remove` it is gone from the device after."""
        r = self.ok("download/begin", {"path": path})
        data = b""
        while True:
            c = self.ok("download/chunk", {"id": r["id"], "offset": len(data)})
            data += base64.b64decode(c["data_b64"], validate=True)
            if c["last"]:
                break
        e = self.ok("download/end", {"id": r["id"], "remove": remove})
        if len(data) != r["size"] or e["sha256"] != hashlib.sha256(data).hexdigest() or not e["complete"] or e["removed"] != remove:
            raise Failed("%s: download %s: %d bytes of %d, %s" % (self.tag, path, len(data), r["size"], json.dumps(e)))
        return data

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
        """A result of a media, program, drive or machine method: `want`'s members as given, then "paused" false and a "pc" (§3). What U52 added to the
        media's results (revision, mount_id, ms) is u52_checks' to look at, unless `want` names it."""
        rest = {k: v for k, v in r.items() if k not in ("paused", "pc") and (k in want or k not in ("revision", "mount_id", "ms"))}
        if isinstance(rest.get("disk"), dict):
            rest["disk"] = {k: v for k, v in rest["disk"].items() if k not in ("revision", "mount_id")}
        if rest != want or r.get("paused") is not False or not isinstance(r.get("pc"), int):
            raise Failed("%s: %s: %s, want %s and paused false, a pc" % (self.tag, method, json.dumps(r), json.dumps(want)))
        say("%s: %s -> %s" % (self.tag, method, json.dumps(r)))

    def close(self):
        ws_close(self.sock)


class FrameRpc(Rpc):
    """U52: a holder that also sends and takes binary frames; notifications and frames that come while it waits for an answer are kept."""

    def __init__(self, port, token, deadline, ctl, tag):
        Rpc.__init__(self, port, token, deadline, ctl, tag)
        self.notes, self.frames, self.rid = [], [], 100

    def read(self):
        """One message: a frame or a notification kept (None), or an answer."""
        m = ws_message(self.f, self.sock)
        if m[:1] == b"{":
            j = json.loads(m)
            if j.get("id") is not None or "method" not in j:
                return j
            self.notes.append((j["method"], j["params"]))
        else:
            self.frames.append(m)
        return None

    def ask(self, method, params=None):
        self.rid += 1
        ws_send(self.sock, 1, json.dumps({"jsonrpc": "2.0", "id": self.rid, "method": method, "params": params or {}}).encode())

    def answer(self, method, params=None):
        self.ask(method, params)
        while True:
            j = self.read()
            if j and j.get("id") == self.rid:
                return j

    def begin(self, name, data, store):
        return self.ok("upload/begin", {"name": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest(), "store": store})

    def frame(self, r, off, data):
        ws_send(self.sock, 2, struct.pack("<II", r["frame_id"], off) + data)

    def send(self, name, data, store):
        r = self.begin(name, data, store)
        for o in range(0, len(data), 16384):
            self.frame(r, o, data[o:o + 16384])
        return self.ok("upload/end", {"id": r["id"]})

    def fetch(self, path):
        """The file at `path` as frames the device sends by itself: download/begin's answer and the bytes, their hash checked."""
        self.frames = []
        r = self.ok("download/begin", {"path": path, "frames": True})
        got = b""
        while len(got) < r["size"]:
            if self.frames:
                m = self.frames.pop(0)
                if struct.unpack("<II", m[:8]) != (r["frame_id"], len(got)):
                    raise Failed("u52: a frame of %s says %s, want %s" % (path, struct.unpack("<II", m[:8]), (r["frame_id"], len(got))))
                got += m[8:]
            else:
                self.read()
        e = self.ok("download/end", {"id": r["id"]})
        if not e["complete"] or e["sha256"] != hashlib.sha256(got).hexdigest() or len(got) != r["size"]:
            raise Failed("u52: %s: %d bytes of %d, %s" % (path, len(got), r["size"], json.dumps(e)))
        return r, got


def d64_names(d64):
    """The file names of a D64's first directory block (18/1)."""
    at = (17 * 21 + 1) * 256
    return [d64[at + i * 32 + 5:at + i * 32 + 21].rstrip(b"\xa0").decode("ascii", "replace") for i in range(8) if d64[at + i * 32 + 2]]


def u52_checks(port, token, deadline, ctl, stick, cid):
    """U52 (docs/specs/U52-like-the-emulator.md): files as binary frames into RAM and onto the medium and back, a request between the frames answered, a
    frame that does not fit; a cartridge run from RAM and session/cart_status; a disk in RAM the C64 saves to: its revision counts, the download of the
    mounted file has the save and the disk stays in, a new connection still finds it, media/unmount answers a copy with the save. The stick holds
    nothing of what went into RAM. Not here: a cartridge's flash and EEPROM, which ue2emu does not have (the board test)."""
    host = os.path.join(stick, "cores", cid, "c64re")

    def on_stick():
        ctl.cmd("usb-sync")
        return sorted(os.listdir(host)) if os.path.isdir(host) else []

    x = FrameRpc(port, token, deadline, ctl, "u52")
    try:
        x.ok("upload/abort", {"id": x.begin("clean.bin", b"1", "medium")["id"]})
        blob = b"".join(hashlib.sha256(struct.pack("<I", i)).digest() for i in range(32768)) + b"tail"
        r = x.begin("big.bin", blob, "ram")
        for o in range(0, len(blob), 16384):
            x.frame(r, o, blob[o:o + 16384])
            if o == 16384 * 20:
                x.ok("session/drive_status")
        e = x.ok("upload/end", {"id": r["id"]})
        seen = [p["received"] for m, p in x.notes if m == "upload/progress"]
        want = list(range(32768, len(blob), 32768)) + [len(blob)]
        if not e["path"].startswith("/C64RE-RAM/c64re/") or seen != want:
            raise Failed("u52: 1 MB into RAM: %s, progress %s" % (json.dumps(e), seen))
        if x.fetch(e["path"])[1] != blob:
            raise Failed("u52: the file in RAM is not the one sent")
        say("u52: %d bytes as frames into RAM and back: %s" % (len(blob), json.dumps(e)))
        m = x.send("small.bin", blob[:40000], "medium")
        ctl.cmd("usb-sync")
        if open(os.path.join(host, os.path.basename(m["path"])), "rb").read() != blob[:40000] or x.fetch(m["path"])[1] != blob[:40000]:
            raise Failed("u52: the file on the medium is not the one sent")
        before = on_stick()
        r = x.begin("bad.bin", blob[:40000], "ram")
        x.frame(r, 5, b"x" * 512)
        x.refused("upload/end", {"id": r["id"]}, -32013, "not the next byte")
        if x.notes[-1][0] != "upload/failed":
            raise Failed("u52: no upload/failed: %s" % (x.notes[-1],))
        x.refused("upload/begin", {"name": "x.crt", "size": 6 << 20, "sha256": "0" * 64, "store": "ram"}, -32013, "no room in the store")

        if x.ok("session/cart_status") is not None:
            raise Failed("u52: cart_status without a cartridge is not null")
        c = x.send("Test.bin", u46_crt(), "ram")["path"]
        a = x.ok("media/mount", {"path": c})
        x.wait_mem(0xC000, CART_MARK, "the cartridge from RAM")
        s = x.ok("session/cart_status")
        if a["revision"] != 0 or not a["mount_id"] or s != {"type": "normal_8k", "bank": 0, "activity": "read", "booted": False, "sourceName": "Test.crt",
                                                           "revision": 0, "mount_id": a["mount_id"], "path": c}:
            raise Failed("u52: the cartridge: mount %s, status %s" % (json.dumps(a), json.dumps(s)))
        b = x.ok("media/mount", {"path": c})
        if b["mount_id"] == a["mount_id"]:
            raise Failed("u52: the same cartridge mounted again has the mount_id %d of before" % b["mount_id"])
        r, got = x.fetch(c)
        if got[:16] != b"C64 CARTRIDGE   " or r["mount_id"] != b["mount_id"]:
            raise Failed("u52: the running cartridge fetched: %s" % json.dumps(r))
        x.ok("media/unmount", {"role": "cartridge"})
        say("u52: the cartridge from RAM: %s; status %s" % (json.dumps(a), json.dumps(s)))

        for _ in range(100):
            ctl.cmd("wait 200")
            if ready_last(ctl.c64_screen()):
                break
        disk = u46_d64("U52 DISK", [("HELLO", u46_basic())])
        d = x.send("disk.bin", disk, "ram")["path"]
        a = x.ok("media/mount", {"path": d})
        typed(ctl, 'save"saved",8', lambda sc: ready_last(sc) and any("SAVING" in l for l in sc), "SAVE", x)
        for _ in range(50):
            ctl.cmd("wait 200")
            s = x.ok("session/drive_status")["disk"]
            if s["revision"]:
                break
        else:
            raise Failed("u52: the C64 saved to the disk and its revision stays 0")
        ctl.cmd("wait 4000")
        r, got = x.fetch(d)
        if d64_names(got) != ["HELLO", "SAVED"] or not r["revision"] or r["mount_id"] != a["mount_id"]:
            raise Failed("u52: the mounted disk fetched: %s, files %s" % (json.dumps(r), d64_names(got)))
        x.close()
        x = FrameRpc(port, token, deadline, ctl, "u52")
        s = x.ok("session/drive_status")["disk"]
        if s["path"] != d or s["mount_id"] != a["mount_id"] or s["revision"] < r["revision"]:
            raise Failed("u52: a new connection finds the disk %s" % json.dumps(s))
        u = x.ok("media/unmount", {"unit": 8})
        if not u["path"] or u["path"] == d or d64_names(x.fetch(u["path"])[1]) != ["HELLO", "SAVED"]:
            raise Failed("u52: media/unmount's copy: %s" % json.dumps(u))
        have = on_stick()
        if have != before:
            raise Failed("u52: the stick's folder holds %s, before the uploads into RAM %s" % (have, before))
        say("u52: a disk in RAM saved to by the C64: revision %d, the save in the fetched file, still there for a new connection, in the copy of "
            "media/unmount %s; nothing on the stick" % (r["revision"], json.dumps(u)))
    finally:
        x.close()


def typed(ctl, line, done, what, x, seconds=60):
    """A line typed on the C64's keyboard (ue2emu's control), RETURN, then until done(screen) (sampled every 500 ms of the machine's time).
    x, the holder's Rpc, sends a ping every 5 s of the machine's time: the monitor pings a holder silent for 20 s and drops it after 50 s
    (monsrv.cc KEEPALIVE_IDLE_MS, KEEPALIVE_DEAD_MS), and this client answers its ping only while it reads, as a client that holds the
    board keeps its connection alive."""
    ctl.cmd("type " + line)
    ctl.cmd("key return")
    for i in range(seconds * 2):
        if i % 10 == 9:
            x.ok("ping")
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
        typed(ctl, "run", ready_last, "RUN after session/load_prg", x)
        x.wait_mem(MARK, b"\x42\x43", "RUN typed after session/load_prg")
        say("u46: load_prg: the file placed at $0801, not run ($033C 00 00), RUN typed ran it")

        disk = u46_d64("U46 DISK", [("HELLO", basic)])
        d = x.upload("disk.bin", disk)
        x.refused("media/mount", {"path": d, "unit": 9}, -32602, "unit 9: no drive there; drive A answers to 8")
        x.where("media/mount", x.ok("media/mount", {"path": d, "unit": 8}),
                {"mountedPath": d, "type": "d64", "slot": 8, "sha256": hashlib.sha256(disk).hexdigest()})
        if b.state("drive.drive_a.path") != d:
            raise Failed("u46: drive A does not hold %s: %r" % (d, b.state("drive.drive_a.path")))
        typed(ctl, 'load"$",8', lambda s: ready_last(s) and any("LOADING" in l for l in s), 'LOAD"$",8', x)
        screen = typed(ctl, "list", ready_last, "LIST", x)
        if not any('"U46 DISK' in l for l in screen) or not any('"HELLO"' in l for l in screen):
            raise Failed("u46: LIST of the mounted D64 lacks its name or its file:\n%s" % "\n".join("  |" + l for l in screen if l.strip()))
        say("u46: the D64 on drive 8: LOAD\"$\",8 and LIST show %s" % " / ".join(l.strip() for l in screen if "U46 DISK" in l or "HELLO" in l))
        p = x.upload("basic.prg", basic)
        x.refused("media/mount", {"path": p}, -32602, "a PRG goes to runtime/run_prg")
        if os.path.basename(d) not in on_stick():
            raise Failed("u46: the mounted D64 was removed by the next upload/begin")
        x.where("media/unmount", x.ok("media/unmount", {"unit": 8}), {"ok": True, "path": None})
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
        x.where("media/unmount", x.ok("media/unmount", {"role": "auto"}), {"ok": True, "path": None})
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
            typed(ctl, "poke49152,77", ready_last, "POKE before session/reset", x)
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
        typed(ctl, "?chr$(147)", ready_last, "the screen cleared", x)
        typed(ctl, 'load"$",8', lambda sc: ready_last(sc) and any("DEVICE NOT PRESENT" in l for l in sc), 'LOAD"$",8 with drive 8 off', x)
        x.where("session/drive_power", x.ok("session/drive_power", {"unit": 8, "on": True}), {"device": 8, "powered": True})
        if b.setting("Drive") != "Enabled":
            raise Failed("u46: drive_power on: the setting Drive is %r" % b.setting("Drive"))
        typed(ctl, "?chr$(147)", ready_last, "the screen cleared", x)
        typed(ctl, 'load"$",8', lambda sc: ready_last(sc) and any("LOADING" in l for l in sc), 'LOAD"$",8 with drive 8 on again', x)
        screen = typed(ctl, "list", ready_last, "LIST", x)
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
        typed(ctl, "?chr$(147)", ready_last, "the screen cleared", x)
        typed(ctl, 'load"$",8', lambda sc: ready_last(sc) and any("LOADING" in l for l in sc), 'LOAD"$",8 after drive_reset', x)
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


def u51_ring(data):
    """A .c64rering has the members TRX64 needs to take it (c64re_snapshot.rs IecSnapshot, IntStatusSnapshot, DrivePart: a missing one refuses the file)."""
    need = {"iec": {"cpu_bus": int, "cpu_port": int, "drv_port": int, "iec_old_atn": int, "drv_bus": list, "drv_data": list},
            "cpuIntStatus": {"pendingInt": list, "intNames": list, "nirq": int, "nnmi": int, "irqClk": int, "nmiClk": int, "irqDelayCycles": int,
                             "nmiDelayCycles": int, "irqPendingClk": int, "globalPendingInt": int, "lastStolenCyclesClk": int},
            "drivePart": {"powered": bool, "resetHeld": bool, "stopped": bool, "resetLineConnected": bool, "unit": int, "unitJumpers": int}}
    entries = json.loads(gzip.decompress(data[9:]))["checkpoint_ring"]["entries"]
    for e in entries:
        ram, under = (base64.b64decode(v["b64"]) for v in (e["payload"]["ram"], e["payload"]["trx64Hw"]["ramUnderIo"]))
        if ram[0xD800:0xDC00] != under:
            raise Failed("u51: entry %s: ram at $D800 is not the RAM under the I/O" % e["id"])
        for node, members in need.items():
            have = e["payload"][node]
            if node == "drivePart" and have is None:
                continue
            wrong = [k for k, t in members.items() if type(have.get(k)) is not t]
            if wrong:
                raise Failed("u51: entry %s: %s has no %s: %s" % (e["id"], node, ", ".join(wrong), json.dumps(have)))
    say("u51: the ring file's %d entries have TRX64's members; iec of the newest: %s" % (len(entries), json.dumps(entries[-1]["payload"]["iec"])))


def u50_files(port, token, deadline, ctl):
    """The machine and the ring as files over the RPC: written, and read back into the machine (U50: they take their memory on the monitor library's
    account). A mark in the C64's RAM is changed after the dump and is the old one again after the load."""
    r = Rpc(port, token, deadline, ctl, "u50")
    try:
        folder = r.upload("u50.bin", b"U50").rsplit("/", 1)[0]
        for write, extra, read, name in (("snapshot/dump", {}, "snapshot/undump", "u50.c64re"),
                                         ("ringbuffer/dump", {"seconds": 1, "stride": 25}, "ringbuffer/restore", "u50.c64rering")):
            r.ok("monitor/exec", {"command": "wr ram c000 55 35 30"})
            ctl.cmd("wait 2000")                                              # frames with the mark in the ring
            for left in range(20, -1, -1):                                    # the reset before emptied the ring: it has no frame for a moment
                try:
                    w = r.ok(write, dict(extra, path=folder + "/" + name))
                    break
                except Failed as e:
                    if left == 0 or not re.search("No such frame|holds no frame", str(e)):
                        raise
                    say("u50: %s: the ring has no frame yet" % write)
                    ctl.cmd("wait 500")
            r.ok("monitor/exec", {"command": "wr ram c000 00 00 00"})
            ctl.cmd("wait 200")
            r.ok(read, {"path": folder + "/" + name})
            r.wait_mem(0xC000, b"U50", "the mark after " + read, seconds=5)
            say("u50: %s %s, then %s: the machine is back" % (write, w.get("fileBytes", w.get("message", "")), read))
            data = r.download(folder + "/" + name, remove=True)
            r.refused("download/begin", {"path": folder + "/" + name}, -32013, "no such file")
            if read == "ringbuffer/restore":
                u51_ring(data)
            path = r.upload(name, data)                                       # the way back: up again and into the machine
            r.ok("monitor/exec", {"command": "wr ram c000 00 00 00"})
            r.ok(read, {"path": path})
            r.wait_mem(0xC000, b"U50", "the mark after %s of the uploaded copy" % read, seconds=5)
            say("u51: %s: %d bytes over download/*, removed on the device, uploaded and loaded again" % (name, len(data)))
    finally:
        r.close()


class Bench:
    """The application and the C64 as the checks drive them: operations through REST, BASIC lines typed, memory read, the bytes at the two marker places,
    the menu's Reset. `tag` heads every line and failure."""

    def __init__(self, rest, ctl, tag):
        self.rest, self.ctl, self.tag = rest, ctl, tag

    def op(self, op_name, want_ok=True, **a):                       # op_name: the operations' own argument "name" goes in **a
        j = self.rest.post("/v1/ops/%s?%s" % (op_name, urllib.parse.urlencode(a)))
        if bool(j.get("code", 0) == 0) != want_ok:
            raise Failed("%s: %s %s: %s (wanted %s)" % (self.tag, op_name, a, j, "success" if want_ok else "a refusal"))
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
        Over TCP 4312 (session/reset, a connection of its own): POST /v1/ops/machine.cold_reset asks in the menu first (rest.cc D18)."""
        r = Rpc(self.rest.mon_port, self.rest.token, self.rest.deadline, self.ctl, self.tag)
        try:
            r.ok("session/reset", {"mode": "cold"})
        finally:
            r.close()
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
    d32 = open(os.path.join(roms, "1581.bin"), "rb").read()         # a 32 KB drive ROM for the 1571's and 1581's rows (T56): the rows are read back only
    bo, co = U45_BAT - 0xA000, U45_CAT - 0xD000
    if len(b) != 8192 or len(c) != 4096 or b[bo:bo + 4] != b"\xaa" * 4:
        raise Failed("u45: the BASIC's marker place is no filler, or the character ROM is not 4 KB")
    k11 = os.path.join(stick, K11_DIR)
    longer = os.path.join(k11, U45_LONG, U45_LONGER)
    os.makedirs(longer)
    for where, data in ((os.path.join(k11, "u45b.bin"), b[:bo] + U45_BMARK + b[bo + 4:]), (os.path.join(k11, "u45c.bin"), c[:co] + U45_CMARK + c[co + 4:]),
                        (os.path.join(k11, "jd1541bad.bin"), d[:-4] + b"\0\0" + d[-2:]),
                        (os.path.join(k11, "r32.bin"), d32), (os.path.join(k11, "r32bad.bin"), d32[:-4] + b"\0\0" + d32[-2:]),
                        (os.path.join(longer, "jd1541.bin"), open(os.path.join(k11, "jd1541.bin"), "rb").read())):
        with open(where, "wb") as f:
            f.write(data)
    for name, text in U45_CFG.items():
        with open(os.path.join(k11, name), "w") as f:
            f.write("[C64 Settings]\n" + text)
    return b[bo:bo + 4], c[co:co + 4]


# the ten rows (T56: the 1571's and 1581's four): key, operation (F3's "Set as ..." too), a file of the wrong size; then the files of a bad reset vector
U45_ROWS = (("Kernal ROM", "c64.set_kernal_rom", "u45c.bin"), ("Basic ROM", "c64.set_basic_rom", "u45c.bin"), ("Char ROM", "c64.set_char_rom", "jk.bin"),
            ("ROM for 1541 mode", "drive.set_1541_rom", "jk.bin"), ("JiffyDOS Kernal", "c64.set_jiffy_kernal", "jd1541.bin"),
            ("JiffyDOS 1541 ROM", "drive.set_jiffy_rom", "jk.bin"), ("ROM for 1571 mode", "drive.set_1571_rom", "jd1541.bin"),
            ("ROM for 1581 mode", "drive.set_1581_rom", "jd1541.bin"), ("JiffyDOS 1571 ROM", "drive.set_jiffy_rom1571", "jd1541.bin"),
            ("JiffyDOS 1581 ROM", "drive.set_jiffy_rom1581", "jd1541.bin"))
U45_NOVEC = (("Kernal ROM", "jkbad.bin"), ("ROM for 1541 mode", "jd1541bad.bin"), ("JiffyDOS Kernal", "jkbad.bin"), ("JiffyDOS 1541 ROM", "jd1541bad.bin"),
             ("ROM for 1571 mode", "r32bad.bin"), ("ROM for 1581 mode", "r32bad.bin"), ("JiffyDOS 1571 ROM", "r32bad.bin"), ("JiffyDOS 1581 ROM", "r32bad.bin"))


def u45_checks(rest, ctl, stock):
    """S3 (step 2): the ten rows are file rows, empty at the start; each set by path through REST settings.set (the row's operation) is kept and reads
    back as the path, a file of the wrong size or (KERNAL, drive ROM) without reset vector is refused with the row unchanged; Kernal, Basic and Char
    act at once, the 1541 at the drive's next reset (ue2emu's drive takes a ROM only then), the 1571's and 1581's rows are read back as rows only (the
    drive is neither here, T56), the JiffyDOS rows at the next reset (k11_checks); "" (No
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
                      ("JiffyDOS Kernal", "jk.bin"), ("JiffyDOS 1541 ROM", "jd1541.bin"), ("ROM for 1571 mode", "r32.bin"), ("ROM for 1581 mode", "r32.bin"),
                      ("JiffyDOS 1571 ROM", "r32.bin"), ("JiffyDOS 1581 ROM", "r32.bin")):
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
# ---- T56: the 1571 (drive model, its disks, the GEOS 1571 RAM drive) ------------------------------------------------------------------------------
# ue2emu runs with --trx-io (BOARD), where its drive type register takes no write and reads 0 (ue2-core devices/drives.rs, S43): the drive library finds a
# 1541 only (d1541_drive.cc attach: neither multi_ nor can_1571), as on a gateware before T56. So what runs here is the app's side that needs no 1571: the
# row "Drive model" and the library's refusal on such a gateware, the 1571 ROM row, Create blank D71 and a .d71 refused with the reason, and the GEOS RAM
# drive of type $82 with its two sides apart. That the 1571 runs is the gateware bench's (designs/c64_basic/sim/drive1571) and the board's (T56 S1-S3).
T56_DIR = "t56"
T56_SIDE = 174848                                                   # one side of a .d71 (683 blocks)
T56_SIDE1_AT = 700 * 256                                            # where a 1571 RAM drive keeps side 1 (Gideon's filetype_d64.cc loadMP3_st)
T56_BANK = 2                                                        # the RAM drive's first bank ($7DC7): REU byte 0x20000


def t56_files(roms, stick):
    """t56/: 1571.bin (the emulator's 1571 ROM), side2.d71 (two sides of different bytes) and geos1571.reu (a REU whose GEOS RAM drive A is a 1571 at bank 2:
    type $82 at $BB0E, $02 at $7DC7). Returns the .d71's bytes."""
    d = os.path.join(stick, T56_DIR)
    os.makedirs(d)
    shutil.copyfile(os.path.join(roms, "1571.bin"), os.path.join(d, "1571.bin"))
    img = bytes(i % 251 for i in range(T56_SIDE)) + bytes((i % 241) ^ 0x5A for i in range(T56_SIDE))
    with open(os.path.join(d, "side2.d71"), "wb") as f:
        f.write(img)
    reu = bytearray((T56_BANK << 16) + T56_SIDE1_AT + T56_SIDE)       # zeros over the drive's place too, so each load of it clears what was there
    reu[0x7DC7] = T56_BANK
    reu[0xBB0E] = 0x82
    with open(os.path.join(d, "geos1571.reu"), "wb") as f:
        f.write(reu)
    return img


def t56_reu(b, at, n=8):
    """n bytes of the REU at `at`, as the C64 sees them: its REU's DMA ($DF01-$DF0A, REU to C64, immediate) into $033C, then read from there."""
    b.basic("1poke57090,60:poke57091,3:poke57092,%d:poke57093,%d:poke57094,%d" % (at & 0xFF, (at >> 8) & 0xFF, at >> 16))
    b.basic("2poke57095,%d:poke57096,0:poke57098,0:poke57089,145" % n)
    b.basic("run")
    return base64.b64decode(b.op("machine.read_mem", address=828, length=n).get("data", ""))


def t56_checks(rest, ctl, stick, img):
    """S1 "Drive model" is Auto, drive A the 1541; on ue2emu's 1541-only drive 1571 is refused with the reason and the drive stays; S2 the 1571 ROM row (F3's
    operation) keeps the path; S3 Create blank D71 and a .d71 to mount, both needing a 1571, are refused with the reason; S6 the GEOS 1571 RAM drive:
    the menu sees its type, a .d71 goes in with side 1 at 700 blocks (read back through the C64's REU DMA), Save MP3 writes both sides in order (saved to
    the medium the menu saves to, cleared, loaded again, read back)."""
    b = Bench(rest, ctl, "t56")
    usb = "/Usb0/%s/" % T56_DIR
    b.expect("S1 Drive model: Auto at the start", b.setting("Drive model"), "Auto")
    b.expect("S1 Auto without a disk: drive A is the 1541", b.state("hw.drive_a"), "1541")
    b.op("settings.set", key="Drive model", value="1571")          # REST answers "<label>: <value>" (settings_ops.cc); the apply's message is its op's
    msg = b.op("drive.set_model", value=2).get("msg", "")
    b.expect("S1 Drive model 1571 on a drive without it (ue2emu): the library says so, drive A stays the 1541",
             (msg, b.state("hw.drive_a")), ("This gateware has no 1571.", "1541"))
    b.op("settings.set", key="Drive model", value="Auto")
    msg = b.op("drive.set_1571_rom", path=usb + "1571.bin").get("msg", "")
    b.expect("S2 F3 Set as 1571 ROM: the row holds the path", (b.setting("ROM for 1571 mode"), msg.startswith("1571.bin is the ROM for 1571 mode")),
             (usb + "1571.bin", True))
    msg = b.op("drive.create", want_ok=False, path=usb + "blank.d71", format="d71", name="").get("msg", "")
    b.expect("S3 Create blank D71 on a 1541-only drive: refused with the reason, no file",
             ("needs the 1571" in msg, os.path.exists(os.path.join(stick, T56_DIR, "blank.d71"))), (True, False))
    msg = b.op("drive.mount", want_ok=False, slot="iec:drive_a", path=usb + "side2.d71", mode="rw").get("msg", "")
    b.expect("S3 Mount a .d71 on a drive without the 1571: refused (the library's \"no disk image\"), drive A the 1541",
             (msg, b.state("hw.drive_a")), ("side2.d71 is no disk image (.d64, .g64 or .d81).", "1541"))
    b.op("reu.load", path=usb + "geos1571.reu")
    b.expect("S6 GEOS RAM drive A of type $82: the menu sees a 1571", b.state("reu.mp3.a"), "1571")
    msg = b.op("reu.load_mp3", path=usb + "side2.d71", drive=0).get("msg", "")
    b.expect("S6 Load into MP3 drv A: both sides", msg.startswith("Bytes loaded: %d " % (2 * T56_SIDE)), True)
    b.op("settings.set", key="RAM Expansion Unit", value="Enabled")
    at = T56_BANK << 16
    want = (img[:8], img[T56_SIDE:T56_SIDE + 8], bytes(8))
    b.expect("S6 the REU (the C64's DMA): side 0 at the drive's bank, side 1 at 700 blocks after it, nothing between",
             (t56_reu(b, at), t56_reu(b, at + T56_SIDE1_AT), t56_reu(b, at + T56_SIDE)), want)
    msg = b.op("machine.save_mp3", drive=0, name="t56mp3").get("msg", "")
    saved = re.match(r"Saved (\S+) \(", msg)
    b.expect("S6 Save MP3 drv A: a .d71 of both sides", (saved is not None and saved.group(1).endswith("/t56mp3.d71"), "(342 KB)" in msg), (True, True))
    b.op("reu.load", path=usb + "geos1571.reu")                      # the drive's place cleared, the file back in
    b.op("reu.load_mp3", path=saved.group(1), drive=0)
    b.expect("S6 the saved .d71 loaded again: side 0 and side 1 in their places (save took both sides in order)",
             (t56_reu(b, at), t56_reu(b, at + T56_SIDE1_AT), t56_reu(b, at + T56_SIDE)), want)
    b.op("settings.set", key="RAM Expansion Unit", value="Disabled")
    b.op("drive.set_1571_rom", path="")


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
    expect("S3 the row In use", note(), "Kernal JiffyDOS, 1541 JiffyDOS, 1571 stock, 1581 stock")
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


# ---- U47: the Timewarp page's still on the ring library's account (issue #58, docs/specs/U47-timewarp-still-owner.md) --------------------------------
# The page as the person opens it: menu.screen asks for F1/timewarp (the row "Timewarp..." and its hotkey do the same), the menu button opens the menu
# there, and the base calls the core hook menu_video(1) (trx64u's lib_trx64u.cc), whose export call hands the page to the operation ring.still, which
# takes the picture (SDK 0.7.0's screen group, U47 part 3). A scrub step (tw.step, the LEFT key's operation) paints the still again; the menu button
# closes the menu (the base takes the picture back, the ring's `lost` asks for the close), menu_video(0) gives it back. Then ring.still through REST:
# behind 1 with the menu closed is refused (take() needs the frozen machine: "[RING] Timewarp still: take: ..."), behind 0 is done. Every other failure
# of the still logs "[RING] Timewarp still: <why>" (twstill.cc: no memory, take, show, give_back, the operation's answer), the base's budget refusal
# "... over its declared heap peak ..." (libload.cc alloc_for): either line fails the check.
U47_SHOWN = "[RING] Timewarp still shown"
U47_PAINTED = "[RING] Timewarp still painted again"
U47_BAD = re.compile(r"\[RING\] Timewarp still: |over its declared heap peak")


U47_EMU_LINE = re.compile(r"c64: SB_LOAD: ")


class U47Log:
    """ue2emu's log for the checks below: the lines a poll gave after the one a wait took stay for the next wait; every line read goes into `seen`, and a
    failure line (U47_BAD) ends the check at once."""

    def __init__(self, path):
        self.log, self.queue, self.seen, self.carry = Log(path), [], [], ""
        self.log.poll()                                             # the lines before the check

    def lines(self):
        for l in self.log.poll():
            # ue2emu writes its SB_LOAD line into the same stream as the firmware's console, also into the middle of a console line (measured:
            # "[lib] [trx64u] menu_vi" + its line + "deo(0)"): the console line is put together again, the emulator's line kept by itself
            l, self.carry = self.carry + l, ""
            m = U47_EMU_LINE.search(l)
            if m and m.start() > 0:
                self.carry = l[:m.start()]
                l = l[m.start():]
            self.queue.append(l)
        while self.queue:
            l = self.queue.pop(0)
            self.seen.append(l)
            if U47_BAD.search(l):
                raise Failed("u47: %s" % l)
            yield l

    def wait(self, ctl, want, what, limit_s=60):
        """Emulated time in steps of 200 ms until a line contains `want`."""
        t0 = time.time()
        while True:
            try:
                for l in self.lines():
                    if want in l:
                        return l
            except Failed as e:
                raise Failed("%s (%s)" % (e, what))
            if time.time() - t0 > limit_s:
                raise Failed("u47: %s: no line with %r within %d s; the log since the check:\n%s" % (what, want, limit_s,
                                                                                             "\n".join("  " + l for l in self.seen[-20:])))
            ctl.cmd("wait 200")

    def clean(self, ctl, what, ms):
        """ms of emulated time, then every line since must be no failure line."""
        ctl.cmd("wait %d" % ms)
        try:
            for _ in self.lines():
                pass
        except Failed as e:
            raise Failed("%s (%s)" % (e, what))


def u47_checks(rest, ctl, log_path):
    """S2: the still shows when the Timewarp page comes, is painted again at a scrub step and goes with the page, without a failure line; ring.still
    through REST answers done for 1 and 0."""
    log = U47Log(log_path)
    b = Bench(rest, ctl, "u47")

    def step(what, want):
        say("u47: %-62s ok (%s)" % (what, log.wait(ctl, want, what)))

    b.op("menu.screen", screen="F1/timewarp", unless="")
    ctl.cmd("button")
    step("the menu opens on Timewarp: menu_video(1)", "[trx64u] menu_video(1)")
    step("the page's still is shown (ring.still on ring's account)", U47_SHOWN)
    rest.post("/v1/ops/tw.step?value=-1")                           # its own answer is the ring's; the still is painted again either way (ringops.cc painted)
    step("a scrub step paints it again (tw.step -1)", U47_PAINTED)
    ctl.cmd("button")
    step("the menu closes: menu_video(0)", "[trx64u] menu_video(0)")
    log.clean(ctl, "the page goes", 1000)
    say("u47: %-62s ok" % "the still goes with the page (no remove failure)")
    j = b.op("ring.still", want_ok=False, behind=1)
    l = None
    ctl.cmd("wait 500")
    try:
        for _ in log.lines():                                       # the refusal's line is a failure line (U47_BAD): it ends the loop
            pass
    except Failed as e:
        l = str(e)
    if not l or "[RING] Timewarp still: take: " not in l:
        raise Failed("u47: REST ring.still behind=1 with the menu closed: no line \"[RING] Timewarp still: take: \" (%s; answer %s)" % (l, j))
    say("u47: %-62s ok (%s)" % ("REST ring.still behind=1, the menu closed: refused, not frozen", j.get("msg", "")))
    b.op("ring.still", behind=0)
    log.clean(ctl, "REST ring.still behind=0", 500)
    say("u47: %-62s ok" % "REST ring.still behind=0: done, no failure line")


# ---- U47: Timewarp's scrub as the firmware's (trx64g) Timewarp does it (issue #58) ----------------------------------------------------------------
# The generated test program of u47_scrub.py (no game data) runs as a PRG, then as an EasyFlash CRT (banks switched every frame, its counter in the
# cartridge RAM, the split's colour read from the bank in place). Measured:
#  - the picture: every live picture and every still equals the frame the program draws (u47_scrub.model), colour by colour (TOLERANCE per channel,
#    the two lines the program writes the VIC in left out), and a still on the counter of a live picture equals that picture;
#  - the sound, from ue2emu's WAV (--audio-wav: the mixer's output, the gains the library writes applied): the tone while the program runs and after
#    the close, nothing while the page is open, while it steps and while the frozen menu saves the machine (machine.save_c64re: DMA reads of the
#    whole machine); the mute's holders from the log: the freeze holds it from freeze_start (before the page's still) and lets go after the ring's
#    rewind and before the base lets the machine run ("[core] menu closed, machine running"); ring.cc scrub_hold holds it for a scrub outside a
#    freeze (the land below). The PRG's and the CRT's page is opened again until the freeze left a compare that is not a frame start's (the steps
#    then need ring.cc's run on to line 0); every session reports where the freeze stopped;
#  - the first step from the page shows the page's still, the frame drawn last (the core hook freeze_start polls the ring, ring.freeze, as trx64g
#    polls before its page);
#  - the ways out: the menu button after steps goes on from the newest frame, RETURN (tw.resume) from the frame shown, on a full timeline,
#    RUN/STOP (tw.cancel) runs no frame and goes on from the newest (trx_timewarp_ui.cc:241-257, 297-299, 345-347);
#  - the debugger's land under a breakpoint does not run the program on (ring.cc land_locked);
#  - white (U47 part 3): no grab taken while the page opens, after a step while it redraws, or as it closes has a white pixel, and no grab after a
#    step shows a picture drawn in part (each is the still before the step or the one after it: the layer flips whole buffers at a frame start);
#  - geometry (U47 part 3): the still's rectangle is the live picture's, to the output pixel (u47_scrub.rect), and the pictures agree pixel for
#    pixel along its four edges (u47_scrub.edge_diff), at 50 Hz on frames of the PRG whose border colours are not black and at 60 Hz (System Mode
#    NTSC) on the READY screen. ue2emu shows 1080p Fit only (no mode_req: twstill.cc takes row 2 / 8 at Fit); the other rows and scales are
#    tests/twgeom/check.py's.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import u47_scrub as u47s                                                    # noqa: E402

U47S_LIVE = (160, 4, 0, 4, 270)          # ue2emu's 1920 x 1080 picture: the VIC window at x 160, 4 x 4 output pixels per VIC pixel, all 270 lines
# The still under the page (twstill.cc, twgeom.h row 2 Fit): the live window's place, 800 x 540 at factor 2, the 238 lines above the bar (plan y 476).
U47S_STILL = (160, 4, 0, 4, 238)
U47S_RECT = (160, 1759, 0, 1079)         # the picture's rectangle at 1080p Fit, 50 and 60 Hz (hdmi_modes.vh rows 2 and 8, scale 1: 1600 x 1080 at 160, 0)
U47S_MUTED = "[u64cfg] SIDs muted (the freeze holds)"
U47S_BACK = "[u64cfg] SIDs back, the settings' gains (the freeze let go)"
U47S_RUNNING = "[core] menu closed, machine running"
U47S_SPLIT_ROWS = {4 * (v - 16) + k for v in u47s.SPLIT_LINES for k in range(4)}   # the output rows of the lines the program writes the VIC in
# An EasyFlash still is compared above line 251 only: there the IRQ counts in the cartridge's RAM ($DF00) and sets the border from it. ue2emu keeps
# EasyFlash's 256 bytes at $DF00 in the slot's own array (u64-emulator c64-bridge slot.rs: EasyFlash io_ram), not in guest DDR, where the ring
# puts the cartridge RAM back (ring.cc cart_ram_put through c64cart.ram_write): measured, the border of lines 252-253 in a stepped still follows
# $DF00 as the frozen machine left it, one count on per step. The counter the still shows (cell row 0) is in the C64's RAM and is compared.
U47S_EF_ROWS = 251 - 16
U47S_STEP = "[RING] scrub to seq "
U47S_REWIND = "[RING] scrub rewind to seq "
# U47S_SKIP (comma separated) leaves checks out one by one, so that a negative control can be run against one check alone: picture (each still and live
# picture against the frame the program draws), sound (the tone and the silence in the WAV), open (the first step from the page goes to the frame
# before the frozen one), menu (the menu button after steps goes on from the newest), land (the debugger's land under a breakpoint), return (RETURN),
# cancel (RUN/STOP), crt (the EasyFlash part). The program still runs and the page still opens and steps where a check left in needs it.
U47S_CHECKS = ("picture", "sound", "open", "menu", "land", "return", "cancel", "crt", "white", "geometry")
U47S_IRQ = {"irq0": "lines 300-8", "irq1": "lines 8-183", "irq2": "lines 183-251", "irq3": "lines 251-300"}   # the next IRQ: where the program is
U47S_IRQ_CMP = {"irq0": 8, "irq1": 183, "irq2": 251, "irq3": 300}         # the raster compare then; a frame start has 8
U47S_LAND = re.compile(r"\[RING\] land on seq \d+: (\d+) \+ \d+ records")
# The RAM writes of the PRG's frame up to the breakpoint at irq2: three IRQ entries of 6 stack bytes each (the CPU's 3, the KERNAL's 3 at $FF48) and
# the 2 vector bytes irq0 and irq1 write; the main loop writes nothing. A land that let the program run on walks back irq2's and irq3's writes too.
U47S_LAND_WRITES = 22


def u47_scrub_files(stick):
    os.makedirs(os.path.join(stick, "u47"), exist_ok=True)
    for name, data in (("scrub.prg", u47s.prg()), ("scrub.crt", u47s.crt())):
        with open(os.path.join(stick, "u47", name), "wb") as f:
            f.write(data)


# The scrub checks place the VIC window in the png at fixed output coordinates (U47S_LIVE, U47S_STILL). ue2emu writes the png at the output size
# (1920 x 1080 for TRX64) from S45 on, first released in 0.8.0; 0.7.0 (MultiCore's emu image in CI) writes the frame at its own size.
U47S_MIN_UE2EMU = (0, 8, 0)


def ue2emu_version(path):
    """ue2emu --version ('ue2emu 0.8.2') as a tuple; (0,) when it answers nothing that parses."""
    try:
        out = subprocess.run([path, "--version"], capture_output=True, text=True, timeout=20).stdout
    except (OSError, subprocess.SubprocessError):
        return (0,)
    m = re.search(r"(\d+)\.(\d+)\.(\d+)", out)
    return tuple(int(x) for x in m.groups()) if m else (0,)


def u47_scrub_checks(rest, ctl, log_path, work, wav, mon_port):
    log = U47Log(log_path)
    b = Bench(rest, ctl, "u47s")
    shots = os.path.join(work, "u47shots")
    os.makedirs(shots, exist_ok=True)
    seq = [0]
    grabs = {"n": 0}                                                        # the grabs the white check looked at
    shot = {}                                                               # the last still's picture (step), for the geometry check
    picture = []                                                            # the stills that differ: reported after the other checks ran
    skip = {w for w in os.environ.get("U47S_SKIP", "").split(",") if w}
    if skip - set(U47S_CHECKS):
        raise Failed("u47s: U47S_SKIP names %s; the checks are %s" % (",".join(sorted(skip - set(U47S_CHECKS))), ",".join(U47S_CHECKS)))
    if skip:
        say("u47s: left out by U47S_SKIP: %s" % ",".join(c for c in U47S_CHECKS if c in skip))

    def png(tag):
        seq[0] += 1
        path = os.path.join(shots, "%03d-%s.png" % (seq[0], tag))
        ctl.cmd("png " + path)
        return u47s.Pic(path)

    def no_white(pic, what):
        """U47 part 3: a grab of the output has no white pixel (no colour of the program is white; the palettes' white is F7F7F7)."""
        grabs["n"] += 1
        white = pic.white_rows()
        if white and "white" not in skip:
            raise Failed("u47s: %s: the grab has white pixels in %d rows (the first %d, the last %d)" % (what, len(white), white[0], white[-1]))

    def frame(pic, live, ef, what, soft=False):
        g = u47s.grid(pic, *(U47S_LIVE if live else U47S_STILL))
        if ef and not live:
            g = g[:U47S_EF_ROWS]
        c = u47s.counter(g)
        if c is None:
            raise Failed("u47s: %s: cell row 0 shows no counter" % what)
        bad = [] if "picture" in skip else u47s.diff(g, u47s.model(c, ef))
        if bad and soft:
            picture.append("%s (counter %d): %d pixels differ from the frame the program draws, the first (x, y, seen, drawn) %s, lines %d-%d"
                           % (what, c, len(bad), bad[:3], 16 + bad[0][1], 16 + bad[-1][1]))
        elif bad:
            raise Failed("u47s: %s (counter %d): %d pixels differ from the frame the program draws, the first (x, y, seen, drawn) %s"
                         % (what, c, len(bad), bad[:4]))
        return c, g

    def sound(what, ms, want):
        a = os.path.getsize(wav)
        ctl.cmd("wait %d" % ms)
        return heard(what, a, os.path.getsize(wav), want)

    def heard(what, a, z, want):
        if "sound" in skip:
            return
        loud, total, top = u47s.wav_windows(wav, a, z)
        ok = loud == 0 if want == "silent" else total > 0 and loud >= total * 9 // 10
        if not ok or total == 0:
            raise Failed("u47s: %s: %d of %d windows of 20 ms with the tone (peak-to-peak up to %d), wanted %s" % (what, loud, total, top, want))
        say("u47s: %-62s ok (%d of %d windows with the tone, peak-to-peak up to %d)" % (what, loud, total, top))

    def steps_logged():
        return sum(1 for l in log.seen if U47S_STEP in l)

    frozen = []                                                             # per page session: the raster compare the freeze left

    def open_page(what, ef=False, moved=False):
        """The page over the running program. moved: opened again (up to 8 times) until the freeze left a compare that is not the frame start's,
        so that the session's steps need the run on to line 0."""
        for k in range(8):
            b.op("menu.screen", screen="F1/timewarp", unless="")
            ctl.cmd("button")
            no_white(png("opening"), what + ": as the page opens")
            log.wait(ctl, U47_SHOWN, what)
            no_white(png("opened"), what + ": the still shown")
            ctl.cmd("wait 300")
            # where the freeze stopped the program: the IRQ vector ($0314, ue2emu's monitor r) names the next IRQ, so the compare and the lines
            m = re.search(r"CINV \$0314->\$([0-9a-fA-F]{4})", "\n".join(ctl.cmd("monitor r")))
            at = {u47s.label(n, ef): n for n in U47S_IRQ}
            v = int(m.group(1), 16) if m else None
            if v not in at:
                raise Failed("u47s: %s: the IRQ vector is %s, none of the program's (monitor r)" % (what, "$%04X" % v if m else "not shown"))
            if not moved or U47S_IRQ_CMP[at[v]] != 8 or k == 7:
                frozen.append("%s (compare %d)%s" % (U47S_IRQ[at[v]], U47S_IRQ_CMP[at[v]], ", opened %d times" % (k + 1) if k else ""))
                return
            close_page("the page closes, to be opened again elsewhere in the frame")
            ctl.cmd("wait %d" % (137 + 61 * k))

    def close_page(what):
        ctl.cmd("button")
        no_white(png("closing"), what + ": as the page closes")
        log.wait(ctl, "[trx64u] menu_video(0)", what)

    last = {}

    def step(cur, to, ef, prev, what, exact=True):
        """tw.step from the frame with counter cur to the frame with counter `to`: the grabs while the page redraws, then the still; returns its
        counter and grid. The page opens on the newest frame, the one the machine was frozen in, and shows the frame drawn last, the one before it
        (measured: the page's still is a whole frame of the program, and tw.step -1 from the page shows its counter): from the page cur is the
        page's counter + 1. exact False: a still older than `to` is accepted (the check "open" left out)."""
        mark = len(log.seen)
        j = rest.post("/v1/ops/tw.step?value=%d" % (to - cur))
        early = [png("redraw"), png("redraw")]
        log.wait(ctl, U47_PAINTED, what)
        ctl.cmd("wait 300")
        last["pic"] = png("still")
        c, g = frame(last["pic"], False, ef, what, soft=True)
        if c != to and (exact or c > to):
            raise Failed("u47s: %s: the still shows counter %d, wanted %d (tw.step answered %s)" % (what, c, to, j))
        if not any(U47S_STEP in l for l in log.seen[mark:]):
            raise Failed("u47s: %s: no scrub line in the log" % what)
        for e in early:
            no_white(e, what + ": a grab while the page redraws")
            eg = u47s.grid(e, *U47S_STILL)
            part = [16 + y for y in range(len(g)) if eg[y] != g[y] and (prev is None or eg[y] != prev[y]) and 16 + y not in u47s.SPLIT_LINES]
            if part and "white" not in skip:
                raise Failed("u47s: %s: a grab while the page redraws shows a picture drawn in part: %d lines are neither the still before the step "
                             "nor the one after it (the first VIC line %d)" % (what, len(part), part[0]))
        shot["still"] = last["pic"]
        return c, g

    def geometry(what, lp, sp, y_skip=()):
        """The still's rectangle is the live picture's and U47S_RECT, and the two agree along its edges, pixel for pixel."""
        rl, rs = u47s.rect(lp), u47s.rect(sp)
        if rl != U47S_RECT:
            raise Failed("u47s: geometry %s: the live picture's rectangle is %s, not %s (left, right, top, bottom)" % (what, rl, U47S_RECT))
        if rs != rl:
            raise Failed("u47s: geometry %s: the still's rectangle is %s, the live picture's %s (left, right, top, bottom)" % (what, rs, rl))
        bad = u47s.edge_diff(lp, sp, rl, y_skip=y_skip)
        if bad:
            raise Failed("u47s: geometry %s: along the edges %d output pixels differ, the first (x, y, live, still) %s" % (what, len(bad), bad[:4]))
        say("u47s: %-62s ok (%s: %d, %d to %d, %d, the edges pixel for pixel)" % ("geometry: the still's rectangle is the live picture's", what,
                                                                                rs[0], rs[2], rs[1], rs[3]))

    # ---- the PRG: picture, sound, the ways out
    b.op("prg.run", path="/Usb0/u47/scrub.prg")
    ctl.cmd("wait 3000")
    live, live_pic = {}, {}
    while len(live) < 3 or not any(c & 7 not in (0, 7) for c in live):  # one frame at least whose two border colours are not black (geometry)
        p = png("live")
        c, g = frame(p, True, False, "the running program's picture")
        live[c], live_pic[c] = g, p
        ctl.cmd("wait 500")
        if len(live) > 12:
            raise Failed("u47s: no live frame with two border colours that are not black in %s" % sorted(live))
    say("u47s: %-62s ok (counters %s)" % ("the program's picture as drawn (PRG)", sorted(live)))
    sound("the tone while the program runs", 1000, "the tone")
    mark = len(log.seen)
    open_page("the Timewarp page opens (PRG)", moved=True)
    sound("the page open, no step: silent", 1000, "silent")
    if "sound" not in skip:
        shown = [i for i in range(mark, len(log.seen)) if U47_SHOWN in log.seen[i]]
        muted = [i for i in range(mark, len(log.seen)) if U47S_MUTED in log.seen[i]]
        if not muted or not shown or muted[0] > shown[-1]:
            raise Failed("u47s: the freeze does not hold the SIDs' mute before the page's still: no line %r before %r" % (U47S_MUTED, U47_SHOWN))
        say("u47s: %-62s ok" % "the freeze holds the SIDs' mute from freeze_start (log)")
        a = os.path.getsize(wav)
        j = rest.post("/v1/ops/machine.save_c64re?" + urllib.parse.urlencode({"name": "u47dma"}))      # Bench.op's own first argument is `name`
        if j.get("code", 0) != 0:
            raise Failed("u47s: machine.save_c64re in the frozen menu: %s" % j)
        ctl.cmd("wait 300")
        heard("silent while the frozen menu saves the machine (DMA)", a, os.path.getsize(wav), "silent")
        say("u47s: %-62s ok (%s)" % ("machine.save_c64re in the frozen menu", j.get("msg", "")))
    now, g = frame(png("still"), False, False, "the still as the page opens")
    a = os.path.getsize(wav)
    cur, prev = step(now + 1, now, False, g, "tw.step -1 from the page: the frame it shows", exact="open" not in skip)
    if "open" not in skip:
        say("u47s: %-62s ok (counter %d)" % ("the first step from the page goes to the frame it shows", cur))
    geo = []
    for to in [cur - 1, cur - 2] + sorted(live, reverse=True):
        cur, g = step(cur, to, False, prev, "tw.step to counter %d" % to)
        if to in live and "picture" not in skip:
            bad = u47s.diff(g, live[to])
            if bad:
                picture.append("the still of counter %d differs from the live picture of that frame in %d pixels, the first %s" % (to, len(bad), bad[:3]))
        if to in live and to & 7 not in (0, 7) and cur == to:
            geo.append((to, live_pic[to], shot["still"]))
        prev = g
    heard("silent while the scrub runs its frames (%d steps)" % (3 + len(live)), a, os.path.getsize(wav), "silent")
    if "geometry" not in skip:
        if not geo:
            raise Failed("u47s: geometry: no still on a counter of a live frame whose border colours are not black")
        for to, lp, sp in geo:
            geometry("50 Hz, counter %d" % to, lp, sp, U47S_SPLIT_ROWS)
    mark = len(log.seen)
    close_page("the menu button closes the page after the steps")
    log.wait(ctl, U47S_REWIND, "the close after the steps rewinds")
    if "sound" not in skip:
        log.wait(ctl, U47S_RUNNING, "the base lets the machine run after the close")
        idx = lambda t: [i for i in range(mark, len(log.seen)) if t in log.seen[i]]
        rw, bk, rn = idx(U47S_REWIND), idx(U47S_BACK), idx(U47S_RUNNING)
        if not (rw and bk and rn and rw[0] < bk[0] < rn[0]):
            raise Failed("u47s: the freeze does not let the SIDs' mute go after the ring's rewind and before the machine runs: %r at %s, %r at %s, %r at %s"
                         % (U47S_REWIND, rw, U47S_BACK, bk, U47S_RUNNING, rn))
        say("u47s: %-62s ok" % "the freeze lets the mute go after the rewind, before the machine runs (log)")
    ctl.cmd("wait 500")
    c, _ = frame(png("live"), True, False, "the picture after the close")
    if "menu" not in skip:
        if c <= now:
            raise Failed("u47s: after the menu button the program counts from %d: it went on from the frame shown (%d), not from the newest (%d)" % (c, cur, now))
        say("u47s: %-62s ok (counter %d after the newest %d)" % ("the menu button after steps goes on from the newest frame", c, now))
    sound("the tone after the close", 1000, "the tone")

    if "return" not in skip:
        # This page on a full timeline, the board's state after 81.9 s (ring.cc TL_CAP, 4096 frames; parse_locked and trim() drop the oldest with
        # each frame from then on): the step from the page and RETURN as on the shorter one.
        held = ""
        for _ in range(150):
            held = b.state("tw.ring")
            m = re.search(r"([\d.]+) s$", held)
            if m and float(m.group(1)) >= 81.9:
                break
            ctl.cmd("wait 1000")
        else:
            raise Failed("u47s: the timeline is not full after 150 s: tw.ring %r" % held)
        open_page("the Timewarp page opens again (RETURN, the timeline full)")
        now, prev = frame(png("still"), False, False, "the still as the page opens")
        # 300 frames back: from the close to the grab after it the program runs about 100 frames in ue2emu (measured 97-102: the close, the log's
        # lines read in steps of 200 ms, the 500 ms), so a counter between the frame shown and the newest names RETURN's frame with a margin
        cur, prev = step(now + 1, now - 299, False, prev, "tw.step -300 from the page", exact="open" not in skip)
        b.op("tw.resume")
        close_page("RETURN closes the page")
        ctl.cmd("wait 500")
        c, _ = frame(png("live"), True, False, "the picture after RETURN")
        if not cur < c < now:
            raise Failed("u47s: after RETURN on counter %d the program counts from %d (the newest frame was %d)" % (cur, c, now))
        say("u47s: %-62s ok (counter %d from %d; tw.ring %s)" % ("RETURN goes on from the frame shown", c, cur, held))

    if "cancel" not in skip:
        open_page("the Timewarp page opens again (RUN/STOP)")
        now, prev = frame(png("still"), False, False, "the still as the page opens")
        cur, prev = step(now + 1, now - 19, False, prev, "tw.step -20 from the page", exact="open" not in skip)
        k = steps_logged()
        b.op("tw.cancel")
        ctl.cmd("wait 300")
        for _ in log.lines():
            pass
        if steps_logged() != k:
            raise Failed("u47s: tw.cancel ran a frame (a scrub line after it): the firmware's RUN/STOP runs none")
        close_page("RUN/STOP closes the page")
        log.wait(ctl, U47S_REWIND, "the close after RUN/STOP rewinds")
        ctl.cmd("wait 500")
        c, _ = frame(png("live"), True, False, "the picture after RUN/STOP")
        if c <= now:
            raise Failed("u47s: after RUN/STOP the program counts from %d: not from the newest frame (%d)" % (c, now))
        say("u47s: %-62s ok (counter %d after the newest %d)" % ("RUN/STOP runs no frame and goes on from the newest", c, now))

    if "land" not in skip:
        # The debugger's land keeps the machine where it stands (ring.cc land_locked: scrub_begin_locked(false)); a run on to the next frame start
        # first, as a scrub step makes it, would run the program on past the breakpoint. The monitor library stops the program at a breakpoint in
        # the IRQ of line 251 and lands on the frame it is in (checkpoint/capture, checkpoint/restore). The land walks back every RAM write since
        # that frame's start ([RING] land on seq: <n> + ... records): the writes up to the breakpoint, and with a run on the rest of the frame's.
        # ue2emu's C64 clock (monitor clock) is reported, no measure: the land runs on to the snap's position in the next frame, which lies after
        # line 0 cycle 12 in some frames, so a run on to there adds nothing then. Nor is SB_LOAD's "cycles back": ue2emu pairs a snap by the hash
        # of its CPU image, which the program's idle loop makes the same in every frame.
        bp, idle = u47s.label("irq2"), u47s.label("idle")
        rpc = RpcSession(mon_port, rest.token)

        def c64_clock():
            m = re.search(r"c64\s+cycle (\d+)", "\n".join(ctl.cmd("monitor clock")))
            if not m:
                raise Failed("u47s: the land: ue2emu's monitor clock shows no C64 cycle")
            return int(m.group(1))
        try:
            rpc.result("debug/break_add", {"pc": bp})
            st = None
            for _ in range(50):
                st = rpc.result("session/state")
                if st["cpu"]["pc"] == bp and st["runState"] == "paused":
                    break
                ctl.cmd("wait 100")
            else:
                raise Failed("u47s: the land: no stop at the breakpoint $%04X (session/state: %s)" % (bp, st))
            line = st["vic"]["rasterLine"]
            for _ in log.lines():
                pass
            mark = len(log.seen)
            t0 = c64_clock()
            ref = rpc.result("checkpoint/capture")["ref"]
            rpc.result("checkpoint/restore", {"id": ref["id"], "then": "keep"})
            ran = c64_clock() - t0
            after = rpc.result("session/state")
            rpc.result("debug/break_del", {})
            rpc.result("debug/continue")
        finally:
            rpc.close()
        b.op("monitor.release")                                           # run control back to the menu's stop (lib_monitor.cc dbg_release)
        for _ in log.lines():
            pass
        noline = [l for l in log.seen[mark:] if "no stop on line 0" in l]
        landed = [m for m in (U47S_LAND.search(l) for l in log.seen[mark:]) if m]
        if not landed:
            raise Failed("u47s: the land made no line %r" % U47S_LAND.pattern)
        undone = int(landed[-1].group(1))
        if noline or undone > U47S_LAND_WRITES:
            raise Failed("u47s: the land under a breakpoint (line %d, PC $%04X) walked back %d RAM writes, the frame has %d up to the breakpoint%s: "
                         "the program ran on past the breakpoint first" % (line, bp, undone, U47S_LAND_WRITES, " (%s)" % noline[0] if noline else ""))
        if not idle <= after["cpu"]["pc"] < idle + 3:
            raise Failed("u47s: after the land the PC is $%04X, not the idle loop ($%04X) the frame start has" % (after["cpu"]["pc"], idle))
        say("u47s: %-62s ok (stopped on line %d at $%04X, %d RAM writes walked back, the C64 ran %d cycles to the snap, then PC $%04X)"
            % ("the debugger's land keeps the machine where it stands", line, bp, undone, ran, after["cpu"]["pc"]))
        ctl.cmd("wait 500")
        c0, _ = frame(png("live"), True, False, "the picture after the land and continue")
        ctl.cmd("wait 500")
        c1, _ = frame(png("live"), True, False, "the picture after the land and continue")
        if c1 <= c0:
            raise Failed("u47s: after the land and debug/continue the program does not run (counter %d, then %d)" % (c0, c1))

    # ---- the EasyFlash CRT: the picture with banks switched and the bank's colour in the split
    if "crt" not in skip:
        b.op("c64.run_crt", path="/Usb0/u47/scrub.crt")
        ctl.cmd("wait 3000")
        live = {}
        for _ in range(3):
            c, g = frame(png("live"), True, True, "the running cartridge's picture")
            live[c] = g
            ctl.cmd("wait 500")
        say("u47s: %-62s ok (counters %s)" % ("the cartridge's picture as drawn (EasyFlash)", sorted(live)))
        open_page("the Timewarp page opens (EasyFlash)", ef=True, moved=True)
        now, prev = frame(png("still"), False, True, "the still as the page opens (EasyFlash)")
        cur, prev = step(now + 1, now, True, prev, "tw.step -1 from the page (EasyFlash)", exact="open" not in skip)
        for to in [cur - 1, cur - 2] + sorted(live, reverse=True):
            cur, g = step(cur, to, True, prev, "tw.step to counter %d (EasyFlash)" % to)
            if to in live and "picture" not in skip:
                bad = u47s.diff(g, live[to])
                if bad:
                    picture.append("the EasyFlash still of counter %d differs from the live picture in %d pixels, the first %s" % (to, len(bad), bad[:3]))
            prev = g
        close_page("the menu button closes the page (EasyFlash)")
        b.op("c64.remove_cart")
    b.reset()                                                               # the start screen, which u45 and k11 begin from (BASIC lines typed)
    if "geometry" not in skip:
        # 60 Hz: System Mode NTSC (ue2emu's C64 turns into the 263-line model, its 1080p picture 4 x 4.5 per VIC pixel); the READY screen, whose
        # border (light blue) fills the edges of the window
        b.op("settings.set", key="System Mode", value="NTSC")
        ctl.cmd("wait 4000")
        lp = png("live60")
        mark = len(log.seen)
        b.op("menu.screen", screen="F1/timewarp", unless="")
        ctl.cmd("button")
        log.wait(ctl, U47_SHOWN, "the Timewarp page opens at 60 Hz")
        ctl.cmd("wait 300")
        sp = png("still60")
        row = [l for l in log.seen[mark:] if U47_SHOWN in l][-1]
        if "row 8 scale 1" not in row:
            raise Failed("u47s: geometry 60 Hz: the still is not laid out for 1080p60 Fit: %s" % row)
        geometry("60 Hz, READY", lp, sp)
        close_page("the menu button closes the page at 60 Hz")
        b.op("settings.set", key="System Mode", value="PAL")
        ctl.cmd("wait 4000")
        b.reset()
    if "white" not in skip:
        say("u47s: %-62s ok (%d grabs)" % ("no white and no picture drawn in part while the page opens, steps, closes", grabs["n"]))
    if picture:
        raise Failed("u47s: %d stills are not the frame the program drew:\n%s" % (len(picture), "\n".join("  " + p for p in picture)))
    if "picture" not in skip:
        say("u47s: %-62s ok (%d page sessions, frozen in %s)" % ("each still is the frame the program drew, and the live picture of its counter",
                                                               len(frozen), ", ".join(frozen)))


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
    img71 = t56_files(roms, stick)
    u47_scrub_files(stick)

    board = [CAPS.get(man.get("fpga"), x) if x == CAPS["xc7a50t"] else x for x in BOARD]
    base = [args.ue2emu, "run"] + board + ["--firmware", image, "--roms", roms, "--c64-roms", roms]
    sd = make_sd(base, work)

    ctl_port, rest_port, mon_port = free_ports(3)
    cmd = base + ["--flash", key_flash(work), "--usb-dir", stick, "--usb-dir-work", os.path.join(work, "usbwork"),
                  "--sd", sd, "--headless", "--speed", "max", "--control", "127.0.0.1:%d" % ctl_port, "--net", "user",
                  "--hostfwd", "tcp:127.0.0.1:%d:80,tcp:127.0.0.1:%d:4312" % (rest_port, mon_port),
                  "--handover", "path=/Usb0/cores/%s.cor,core=%s,id=%s,version=%s" % (cid, name, cid, version),
                  "--max-seconds", str(args.timeout + 60), "--audio-wav", os.path.join(work, "audio.wav")]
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
    rest = Rest(rest_port, mon_port, deadline)
    state["lines"], state["ops"], state["states"] = export(rest)
    if not rest.token:
        raise Failed("the REST service asked for no token: the base does not gate, which the U46 handshake checks need")
    no_ultimate_rest(rest)
    web_page(rest)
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
    u50_files(mon_port, rest.token, deadline, ctl)
    u52_checks(mon_port, rest.token, deadline, ctl, stick, cid)
    say("u52: checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    say("u46: key and joystick checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u47_checks(rest, ctl, log)
    say("u47: Timewarp still checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    emu_v = ue2emu_version(args.ue2emu)
    if emu_v < U47S_MIN_UE2EMU:
        say("u47s: NOT RUN: ue2emu %s writes its png at the picture's own size; the scrub checks read the 1920 x 1080 output (ue2emu S45, "
            "%s and later). They run with pack_cor.sh --emu and a newer ue2emu." % (".".join(map(str, emu_v)), ".".join(map(str, U47S_MIN_UE2EMU))))
    else:
        u47_scrub_checks(rest, ctl, log, work, os.path.join(work, "audio.wav"), mon_port)
        say("u47s: Timewarp scrub checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    u45_checks(rest, ctl, (stock_k, stock_d, stock_b, stock_c))
    say("u45: ROM row checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    k11_checks(rest, ctl, stock_k, stock_d)
    say("k11: JiffyDOS checks done, %.1f s after ue2emu's start" % (time.time() - t0))
    t56_checks(rest, ctl, stick, img71)
    say("t56: drive type checks done, %.1f s after ue2emu's start" % (time.time() - t0))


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
