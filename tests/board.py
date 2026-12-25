#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The board as the tests in tests/ drive it: trx64u's RPC on TCP 4312 (tests/trxmon_client.py) for the machine, its media and the streams,
the UI service's operations (POST /v1/ops/<name>) for the settings. No JTAG, no FTP, no route of Gideon's firmware.

    tests/board.py ping                          is it there, and which core
    tests/board.py shot OUT.png                  the C64's picture, from the video stream

Where:  TRX64_HOST (192.0.2.189), TRX64_REST_PORT (80), TRX64_RPC_PORT (4312), TRX64_STREAM_IP (this machine's address towards the board).
Token:  the board hands its token out once (POST /v1/ui/grant). TRX64_TOKEN_FILE (~/.config/trx64/board.token) keeps it; without the file the
        board is asked and the file written. A board that gave its token to someone else already (C64RE) needs that token put into the file.
One client holds the board at a time: disconnect C64RE first.

In the emulator: tests/ui/emu_session.py start ..., then TRX64_HOST=127.0.0.1 with the REST and monitor ports it prints.
"""
import base64
import hashlib
import json
import os
import socket
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
from trxmon_client import Client, TrxmonError  # noqa: E402

HOST = os.environ.get("TRX64_HOST", "192.0.2.189")
REST_PORT = int(os.environ.get("TRX64_REST_PORT", "80"))
RPC_PORT = int(os.environ.get("TRX64_RPC_PORT", "4312"))
TOKEN_FILE = Path(os.environ.get("TRX64_TOKEN_FILE", "~/.config/trx64/board.token")).expanduser()
CHUNK = 11904                       # upload/chunk's limit (ping's limits.max_chunk)
# Pepto's PAL palette (VICE "pepto-pal")
PALETTE = [0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
           0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595]


class BoardError(Exception):
    pass


def screen_char(c):
    c &= 0x7F
    return chr(c + 64) if c < 32 else chr(c) if c < 64 else " "


class Board:
    def __init__(self, host=HOST, rest_port=REST_PORT, rpc_port=RPC_PORT, client="board-test"):
        self.host, self.rest_port = host, rest_port
        self.saved = {}                 # setting -> its value before the test
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        self.token = self._token()
        self.rpc = Client(host, rpc_port, timeout=30.0, token=self.token, client=client)

    def close(self):
        """The settings back, the connection closed."""
        try:
            self.restore()
        finally:
            self.rpc.close()

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.close()

    # The UI service ----------------------------------------------------------------------------------------------------
    def _http(self, method, path, token=None):
        url = "http://%s:%d%s" % (self.host, self.rest_port, path)
        if token:
            url += ("&" if "?" in path else "?") + "t=" + urllib.parse.quote(token, safe="")
        req = urllib.request.Request(url, data=b"" if method == "POST" else None, method=method)
        try:
            with self.opener.open(req, timeout=30) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def _token(self):
        if TOKEN_FILE.is_file():
            return TOKEN_FILE.read_text().strip()
        status, body = self._http("POST", "/v1/ui/grant")
        if status != 200:
            raise BoardError("the board gives no token (HTTP %d): put the one it gave out before into %s" % (status, TOKEN_FILE))
        token = json.loads(body)["token"]
        TOKEN_FILE.parent.mkdir(parents=True, exist_ok=True)
        with os.fdopen(os.open(TOKEN_FILE, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
            f.write(token + "\n")
        return token

    def op(self, name, **args):
        """An operation; its message. Destructive ones ask in the menu on this way: use the RPC for them."""
        status, body = self._http("POST", "/v1/ops/%s?%s" % (name, urllib.parse.urlencode(args)), self.token)
        try:
            r = json.loads(body)
        except ValueError:
            r = {}
        if status != 200 or r.get("code", 0) != 0:
            raise BoardError("%s %s: HTTP %d %s" % (name, args, status, body[:200].decode("utf-8", "replace")))
        return r.get("msg", "")

    def state(self, name):
        status, body = self._http("GET", "/v1/state/" + name, self.token)
        if status != 200:
            raise BoardError("state %s: HTTP %d" % (name, status))
        return json.loads(body).get("value")

    def setting(self, key):
        return self.op("settings.get", key=key)

    def set(self, key, value):
        """A setting for this run; close() or restore() puts the old value back."""
        old = self.setting(key)
        if old != value:
            self.saved.setdefault(key, old)
            self.op("settings.set", key=key, value=value)
            if self.setting(key) != value:
                raise BoardError("setting %r is %r, not %r" % (key, self.setting(key), value))

    def restore(self):
        for key in reversed(list(self.saved)):
            self.op("settings.set", key=key, value=self.saved.pop(key))

    # The machine -------------------------------------------------------------------------------------------------------
    def call(self, method, **params):
        return self.rpc.call(method, params)

    def read(self, addr, n, lens="ram"):
        """ram, cpu (as the CPU sees it), cart, rom, io. No bus cycle of the machine is taken."""
        return self.rpc.read(addr, n, lens)

    def write(self, addr, data, lens="ram"):
        """RAM any time; lens io is a bus cycle, so the machine is held for it."""
        data = bytes(data)
        held = lens != "ram" and self.call("debug/state")["runState"] != "paused"
        if held:
            self.call("debug/pause")
        try:
            for i in range(0, len(data), 32):
                self.rpc.mon("wr %s %04x %s" % (lens, addr + i, data[i:i + 32].hex(" ")))
        finally:
            if held:
                self.call("debug/continue")

    def wait(self, addr, want, seconds, lens="ram"):
        """Until the byte at addr is `want`; False when the time is over."""
        end = time.monotonic() + seconds
        while self.read(addr, 1, lens)[0] != want:
            if time.monotonic() > end:
                return False
            time.sleep(0.2)
        return True

    def screen(self, base=0x0400):
        raw = self.read(base, 1000)
        return ["".join(screen_char(c) for c in raw[r * 40:r * 40 + 40]).rstrip() for r in range(25)]

    def wait_screen(self, pred, seconds):
        """The screen once pred(rows) holds, or as it is when the time is over."""
        end = time.monotonic() + seconds
        while True:
            rows = self.screen()
            if pred(rows) or time.monotonic() > end:
                return rows
            time.sleep(0.3)

    def wait_ready(self, seconds=15.0):
        """READY. of a start: reset(), run_crt() and remove_cart() take an old one off the screen. The keyboard is read half a second later."""
        ready = lambda rows: any(r.startswith("READY.") for r in rows[3:10])  # noqa: E731
        ok = ready(self.wait_screen(ready, seconds))
        time.sleep(0.5)
        return ok

    def _forget_ready(self):
        self.write(0x0400 + 3 * 40, b" " * (7 * 40))

    def type(self, text):
        """Tapped on the keyboard; back when the last key is up (three 20 ms ticks down and three up a key)."""
        self.call("session/type", text=text, hold_cycles=40000, gap_cycles=40000)
        time.sleep(len(text) * 0.12 + 0.2)

    def reset(self, mode="cold"):
        self._forget_ready()
        self.call("session/reset", mode=mode)

    # Programs and media --------------------------------------------------------------------------------------------------
    def upload(self, name, data):
        """The file onto the board (the core's c64re folder); its path there. The next upload removes it unless it is mounted."""
        r = self.call("upload/begin", name=name, size=len(data), sha256=hashlib.sha256(data).hexdigest())
        for o in range(0, len(data), CHUNK):
            self.call("upload/chunk", id=r["id"], offset=o, data_b64=base64.b64encode(data[o:o + CHUNK]).decode())
        return self.call("upload/end", id=r["id"])["path"]

    def mount(self, path, **where):
        """A cartridge starts, a disk goes into the drive."""
        return self.rpc.call("media/mount", dict(where, path=path), timeout=120)

    def run_crt(self, name, data):
        path = self.upload(name, data)
        self._forget_ready()
        self.mount(path)
        return path

    def remove_cart(self):
        """No cartridge; the machine is reset, also when there was none."""
        self._forget_ready()
        self.call("media/unmount", role="cartridge")

    def run_prg(self, name, data, run=None):
        path = self.upload(name, data)
        return self.call("runtime/run_prg", prg_path=path, **({} if run is None else {"run": run}))

    # The streams ---------------------------------------------------------------------------------------------------------
    def stream(self, kind):
        return Stream(self, kind)

    def my_ip(self):
        ip = os.environ.get("TRX64_STREAM_IP")
        if ip:
            return ip
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            s.connect((self.host, 80))
            return s.getsockname()[0]
        finally:
            s.close()

    def picture(self, skip=2):
        with self.stream("video") as v:
            return v.frame(skip)


class Stream:
    """stream/start to a port of this machine, stopped at the end of the with block. video: frame(). audio: record()."""

    def __init__(self, board, kind):
        self.board, self.kind = board, kind

    def __enter__(self):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
            self.sock.bind(("", 0))
            self.sock.settimeout(1.0)
            self.board.call("stream/start", kind=self.kind, ip=self.board.my_ip(), port=self.sock.getsockname()[1])
        except BaseException:
            self.sock.close()
            raise
        return self

    def __exit__(self, *a):
        try:
            self.board.call("stream/stop", kind=self.kind)
        finally:
            self.sock.close()

    def drain(self):
        """Throws away what is queued."""
        self.sock.setblocking(False)
        try:
            while True:
                self.sock.recv(2048)
        except OSError:
            pass
        self.sock.settimeout(1.0)

    def frame(self, skip=2, seconds=10.0):
        """(width, height, one colour index a byte) of a whole frame after `skip` whole ones."""
        self.drain()
        cur, lines, end = None, {}, time.monotonic() + seconds
        while time.monotonic() < end:
            try:
                d = self.sock.recv(2048)
            except socket.timeout:
                continue
            if len(d) < 12:
                continue
            _, number, line, width, rows, bits, enc = struct.unpack_from("<HHHHBBH", d)
            if bits != 4 or enc != 0 or len(d) != 12 + width * rows // 2:
                raise BoardError("a video datagram of an unknown format: " + d[:12].hex())
            if number != cur:
                cur, lines = number, {}
            lines[line & 0x7FFF] = d[12:]
            if line & 0x8000:
                height = (line & 0x7FFF) + rows
                if sorted(lines) == list(range(0, height, rows)):
                    if skip == 0:
                        raw = b"".join(lines[y] for y in sorted(lines))
                        return width, height, bytes(p for b in raw for p in (b & 15, b >> 4))
                    skip -= 1
        raise BoardError("no whole frame from the video stream in %.0f s" % seconds)

    def record(self, seconds):
        """(stereo s16le samples at about 48 kHz, lost datagrams)."""
        self.drain()
        pcm, lost, last, end = bytearray(), 0, None, time.monotonic() + seconds
        while time.monotonic() < end:
            try:
                d = self.sock.recv(2048)
            except socket.timeout:
                continue
            if len(d) != 770:
                continue
            seq = struct.unpack_from("<H", d)[0]
            if last is not None:
                lost += (seq - last - 1) & 0xFFFF
            last = seq
            pcm += d[2:]
        return bytes(pcm), lost


def save_png(path, frame):
    from PIL import Image
    w, h, px = frame
    img = Image.frombytes("P", (w, h), px)
    img.putpalette([c >> s & 0xFF for c in PALETTE for s in (16, 8, 0)])
    img.save(path)


def main(argv):
    if argv[:1] == ["ping"]:
        with Board() as b:
            print(json.dumps(b.call("ping").get("device"), indent=1))
    elif argv[:1] == ["shot"] and len(argv) == 2:
        with Board() as b:
            f = b.picture()
        save_png(argv[1], f)
        print("%d x %d -> %s" % (f[0], f[1], argv[1]))
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except (BoardError, TrxmonError, OSError) as e:
        sys.exit("error: %s" % e)
