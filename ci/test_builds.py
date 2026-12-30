#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""U20 B: the scripts that read and write the builds repository, run against a fake GitHub API on 127.0.0.1 (no network, no token):
ci/order.py (missing, published, draft, per FPGA part), ci/fetch_bits.py (a good entry, the cache record reused, a wrong digest, a SHA256SUMS that lists a missing asset,
a draft), ci/publish_release.py (a ref that publishes nothing, a tag without our prefix, a pull request event, main: draft -> published, the same files
again, other files refused, a manifest.json that does not name the files), tools/builds.py fetch (a good asset, a wrong digest).
U27: ci/publish_bits.py (a build published: tag, name, body, pre-release, assets, reports.tar.gz, SHA256SUMS; ci/fetch_bits.py
takes it; an entry that is not this tree's, a wrong from, a missing bitstream, negative WNS, a link refused; a published release left as it is).
U20 D22, the sub-app beside the .cor: ci/prerelease.sh staging trx64u.cor, trx64u_100T.cor and trex_crt.u2a with manifest.json and SHA256SUMS (and refusing an
artifact without it); tools/release_trx64u.sh on a pre-release of a small .cor made here (good; the sub-app missing, a sub-app that is not the one
the .cor carries, a manifest.json size that is not the file's: stopped); software/trx64u/tools/emu_ops.py's reader of record 8 on that .cor. The online
search is no file since base 4.0 (MultiCore T239.3 D58): it is linked into the app.

  python3 -I ci/test_builds.py"""
import hashlib
import http.server
import importlib.util
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import threading
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REPO = "owner/builds"
KEY = "c64u-0123456789abcdef"
KEY100 = "c64u_100t-fedcba9876543210"


class Fake:
    def __init__(self):
        self.releases, self.next_id, self.lock = {}, 1, threading.Lock()

    def add(self, tag, files, draft=False, bad_digest=None, extra_sums=None):
        with self.lock:
            rid = self.next_id
            self.next_id += 1
            assets = []
            sums = "".join("%s  %s\n" % (hashlib.sha256(b).hexdigest(), n) for n, b in sorted(files.items()))
            sums += "".join("%s  %s\n" % ("0" * 64, n) for n in extra_sums or [])
            allf = dict(files, SHA256SUMS=sums.encode())
            for n, b in allf.items():
                d = hashlib.sha256(b).hexdigest() if n != bad_digest else "f" * 64
                assets.append({"name": n, "digest": "sha256:" + d, "data": b})
            self.releases[rid] = {"id": rid, "tag_name": tag, "draft": draft, "assets": assets}
            return rid

    def view(self, r, base):
        out = {k: v for k, v in r.items() if k != "assets"}
        out["assets"] = [{"name": a["name"], "digest": a["digest"], "browser_download_url": "%s/dl/%d/%s" % (base, r["id"], a["name"])} for a in r["assets"]]
        out["upload_url"] = "%s/uploads/%d{?name,label}" % (base, r["id"])
        return out


def serve(fake):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def send(self, code, obj=None, raw=None):
            body = raw if raw is not None else (json.dumps(obj).encode() if obj is not None else b"")
            self.send_response(code)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def base(self):
            return "http://127.0.0.1:%d" % self.server.server_port

        def body(self):
            n = int(self.headers.get("Content-Length") or 0)
            return self.rfile.read(n) if n else b""

        def do_GET(self):
            u = urllib.parse.urlparse(self.path)
            m = re.match(r"^/repos/%s/releases/tags/(.+)$" % REPO, u.path)
            if m:
                tag = urllib.parse.unquote(m.group(1))
                for r in fake.releases.values():
                    if r["tag_name"] == tag:
                        return self.send(200, fake.view(r, self.base()))
                return self.send(404, {"message": "Not Found"})
            m = re.match(r"^/repos/%s/releases/(\d+)$" % REPO, u.path)
            if m and int(m.group(1)) in fake.releases:
                return self.send(200, fake.view(fake.releases[int(m.group(1))], self.base()))
            if u.path == "/repos/%s/releases" % REPO:
                return self.send(200, [fake.view(r, self.base()) for r in fake.releases.values()])
            if u.path == "/repos/%s" % REPO:
                return self.send(200, {"default_branch": "main"})
            m = re.match(r"^/dl/(\d+)/(.+)$", u.path)
            if m and int(m.group(1)) in fake.releases:
                for a in fake.releases[int(m.group(1))]["assets"]:
                    if a["name"] == m.group(2):
                        return self.send(200, raw=a["data"])
            return self.send(404, {"message": "Not Found"})

        def do_POST(self):
            u = urllib.parse.urlparse(self.path)
            if u.path == "/repos/%s/releases" % REPO:
                d = json.loads(self.body())
                rid = fake.add(d["tag_name"], {}, draft=d.get("draft", False))
                fake.releases[rid]["assets"] = []
                fake.releases[rid].update({k: d[k] for k in ("name", "body", "prerelease", "target_commitish", "make_latest") if k in d})
                return self.send(201, fake.view(fake.releases[rid], self.base()))
            m = re.match(r"^/uploads/(\d+)$", u.path)
            if m:
                name = urllib.parse.parse_qs(u.query)["name"][0]
                data = self.body()
                a = {"name": name, "digest": "sha256:" + hashlib.sha256(data).hexdigest(), "data": data}
                fake.releases[int(m.group(1))]["assets"].append(a)
                return self.send(201, {"name": name, "digest": a["digest"]})
            return self.send(404, {})

        def do_PATCH(self):
            m = re.match(r"^/repos/%s/releases/(\d+)$" % REPO, self.path)
            d = json.loads(self.body())
            r = fake.releases[int(m.group(1))]
            r["draft"] = d.get("draft", r["draft"])
            r["prerelease"] = d.get("prerelease", r.get("prerelease"))
            return self.send(200, fake.view(r, self.base()))

        def do_DELETE(self):
            m = re.match(r"^/repos/%s/releases/(\d+)$" % REPO, self.path)
            fake.releases.pop(int(m.group(1)), None)
            return self.send(204)

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def run(args, env):
    e = {"PATH": os.environ.get("PATH", ""), "HOME": os.environ.get("HOME", "")}
    e.update(env)
    return subprocess.run([sys.executable, "-I"] + args, capture_output=True, text=True, env=e, cwd=ROOT)


def run_sh(args, env):
    e = {"PATH": os.environ.get("PATH", ""), "HOME": os.environ.get("HOME", "")}
    e.update(env)
    return subprocess.run(["bash"] + args, capture_output=True, text=True, env=e, cwd=ROOT)


def u2a(name, body):
    """A file with the header fields the readers look at: magic U2AP, header size 104, format 3, the name at 20..35."""
    h = bytearray(104)
    h[:4] = b"U2AP"
    struct.pack_into("<HH", h, 4, 104, 3)
    h[20:20 + len(name)] = name.encode()
    return bytes(h) + body


def small_cor(version, files, fpga="xc7a50t", app=b"APP"):
    """A .cor as cor_pack.py lays it out (header, records 1, 3, 8), with nothing in it but what the release tool and emu_ops.py read."""
    def rec(t, v):
        return struct.pack("<II", t, len(v)) + v
    man = json.dumps({"id": "trx64u", "name": "TRX64U", "version": version, "app_load": 0, "app_entry": 0,
                      "fpga": fpga, "idcode": {"xc7a50t": "0362c093", "xc7a100t": "03631093"}[fpga]}).encode()
    r8 = b"TRXF" + struct.pack("<II", 1, len(files))
    for path, data in files:
        body = struct.pack("<HHI", len(path), 1, len(data)) + struct.pack("<III", 7, 0, 1) + path.encode() + data
        body += b"\0" * (-len(body) % 4)
        r8 += struct.pack("<I", len(body)) + body
    body = rec(1, man) + rec(3, app) + rec(5, b"BIT " + fpga.encode()) + rec(8, r8)
    return b"TRXCOR01" + struct.pack("<I", len(body)) + body


def write_sums(d, names):
    with open(os.path.join(d, "SHA256SUMS"), "w") as f:
        for n in names:
            f.write("%s  %s\n" % (hashlib.sha256(open(os.path.join(d, n), "rb").read()).hexdigest(), n))


def manifest_files(d, names):
    return {n: {"sha256": hashlib.sha256(open(os.path.join(d, n), "rb").read()).hexdigest(), "size": os.path.getsize(os.path.join(d, n))} for n in names}


def reports_tar():
    b = io.BytesIO()
    with tarfile.open(fileobj=b, mode="w:gz") as t:
        data = b"| Slice LUTs | 100 |\n"
        ti = tarfile.TarInfo("c64_basic.utilization.rpt")
        ti.size = len(data)
        t.addfile(ti, io.BytesIO(data))
    return b.getvalue()


def main():
    fake = Fake()
    srv = serve(fake)
    api = "http://127.0.0.1:%d" % srv.server_port
    errs = []

    def expect(label, r, rc, text=None):
        ok = r.returncode == rc and (text is None or text in r.stdout + r.stderr)
        print("%s %s" % ("ok  " if ok else "FAIL", label))
        if not ok:
            errs.append(label)
            print("     rc %d, want %d%s\n     %s" % (r.returncode, rc, "" if text is None else ", want text %r" % text, (r.stdout + r.stderr).strip()[-400:]))

    with tempfile.TemporaryDirectory() as td:
        keys = os.path.join(td, "keys")
        open(keys, "w").write(KEY + "\n" + KEY100 + "\n")
        base = {"MC_BUILDS_REPO": REPO, "BUILDS_TAG_PREFIX": "fw-", "BUILDS_API": api, "PUBLISH_API": api}

        # ci/order.py
        gho = os.path.join(td, "gho")
        oenv = dict(base, ORDER_KEYS=keys, GITHUB_OUTPUT=gho)

        def order(label, names, env=oenv):
            if os.path.exists(gho):
                os.remove(gho)
            missing = "[%s]" % ",".join('"%s"' % n for n in names)
            r = run(["ci/order.py"], env)
            expect("order: " + label, r, 0, "%d of 2 needed entries are missing: %s" % (len(names), " ".join(names) or "none"))
            want = "missing=%s\nentries=%s\n" % ("true" if names else "false", missing)
            if r.returncode == 0 and open(gho).read() != want:
                errs.append("order: %s: outputs" % label); print("FAIL order: %s: outputs %s" % (label, open(gho).read()))
        order("no release -> both parts missing", [KEY, KEY100])
        rid = fake.add("fw-bit-" + KEY, {"c64_basic.bit": b"BIT", "from": b"abcd1234\n"}, draft=True)
        order("a draft -> missing", [KEY, KEY100])
        fake.releases[rid]["draft"] = False
        order("the XC7A50T published -> only the XC7A100T is missing", [KEY100])
        rid100 = fake.add("fw-bit-" + KEY100, {"c64_basic.bit": b"BIT1", "from": b"abcd1234\n"})
        order("both published -> none missing", [])
        order("another prefix -> missing", [KEY, KEY100], dict(oenv, BUILDS_TAG_PREFIX="xx-"))
        open(os.path.join(td, "badkeys"), "w").write("host-0123456789abcdef\n")
        expect("order: a name that is not ours", run(["ci/order.py"], dict(oenv, ORDER_KEYS=os.path.join(td, "badkeys"))), 1, "not an entry name")
        fake.releases.pop(rid100)
        open(keys, "w").write(KEY + "\n")        # the fetch and publish tests below look at one entry

        # ci/fetch_bits.py
        fake.releases.pop(rid)
        fake.add("fw-bit-" + KEY, {"c64_basic.bit": b"BIT", "from": b"abcd1234\n", "reports.tar.gz": reports_tar()})
        cache = os.path.join(td, "bit")
        fenv = dict(base, FETCH_KEYS=keys, CI_BIT_CACHE=cache, CI_HANDOFF=os.path.join(td, "ho"))
        r = run(["ci/fetch_bits.py"], fenv)
        expect("fetch: a good entry", r, 0, "fetched fw-bit-" + KEY)
        e = os.path.join(cache, KEY)
        if not (os.path.isfile(os.path.join(e, "DONE")) and open(os.path.join(e, "c64_basic.bit"), "rb").read() == b"BIT"
                and os.path.isfile(os.path.join(e, "c64_basic.utilization.rpt"))):
            errs.append("fetch: the entry on disk"); print("FAIL fetch: the entry on disk: %s" % (os.listdir(e) if os.path.isdir(e) else "none"))
        expect("fetch: the cache record is used again", run(["ci/fetch_bits.py"], fenv), 0, "cached  fw-bit-" + KEY)
        open(os.path.join(e, "c64_basic.bit"), "wb").write(b"OTHER")
        expect("fetch: a changed cached file is fetched again", run(["ci/fetch_bits.py"], fenv), 0, "fetched fw-bit-" + KEY)
        expect("fetch: --names", run(["ci/fetch_bits.py", "--names"], fenv), 0, KEY)
        for label, kw, text in (("a wrong digest", {"bad_digest": "c64_basic.bit"}, "GitHub lists"),
                                ("SHA256SUMS lists a missing asset", {"extra_sums": ["gone.bit"]}, "SHA256SUMS lists"),
                                ("a draft", {"draft": True}, "is a draft")):
            fake.releases.clear()
            fake.add("fw-bit-" + KEY, {"c64_basic.bit": b"BIT"}, **kw)
            c2 = os.path.join(td, "bit-" + label.replace(" ", "_"))
            r = run(["ci/fetch_bits.py"], dict(fenv, CI_BIT_CACHE=c2))
            expect("fetch: %s is refused" % label, r, 1, text)
            if os.path.isdir(os.path.join(c2, KEY)):
                errs.append("fetch: %s left an entry" % label); print("FAIL fetch: %s left an entry" % label)

        # tools/builds.py fetch
        fake.releases.clear()
        fake.add("sdk-0.0.1-00000000", {"trx64-sdk-0.0.1.tar.gz": b"TAR"})
        dest = os.path.join(td, "sdk.tgz")
        expect("builds: fetch a good asset", run(["tools/builds.py", "fetch", "sdk-0.0.1-00000000", "trx64-sdk-0.0.1.tar.gz", dest], base), 0, "fetched")
        # U47: the SDK's release lies in its own repository (sdk.pin sdk_repository, fetch_sdk.sh --release passes it as --repo)
        other = dict(base, MC_BUILDS_REPO="other/elsewhere")
        expect("builds: --repo names the repository, not MC_BUILDS_REPO",
               run(["tools/builds.py", "fetch", "--repo", REPO, "sdk-0.0.1-00000000", "trx64-sdk-0.0.1.tar.gz", os.path.join(td, "sdk2.tgz")], other), 0, "fetched")
        expect("builds: --repo of another repository finds no release there",
               run(["tools/builds.py", "fetch", "sdk-0.0.1-00000000", "trx64-sdk-0.0.1.tar.gz", os.path.join(td, "sdk3.tgz"), "--repo", "other/sdk"], base), 1,
               "no release sdk-0.0.1-00000000 in other/sdk")
        expect("builds: a --repo that is no OWNER/NAME is refused",
               run(["tools/builds.py", "fetch", "--repo", "builds", "sdk-0.0.1-00000000", "trx64-sdk-0.0.1.tar.gz", os.path.join(td, "sdk4.tgz")], base), 2, "no OWNER/NAME")
        fake.releases.clear()
        fake.add("sdk-0.0.1-00000000", {"trx64-sdk-0.0.1.tar.gz": b"TAR"}, bad_digest="trx64-sdk-0.0.1.tar.gz")
        expect("builds: a wrong digest is refused", run(["tools/builds.py", "fetch", "sdk-0.0.1-00000000", "trx64-sdk-0.0.1.tar.gz", os.path.join(td, "x")], base),
               1, "refused")
        if os.path.exists(os.path.join(td, "x")):
            errs.append("builds: the refused file was written"); print("FAIL builds: the refused file was written")

        # ci/publish_bits.py (U27): a Hetzner build published, which ci/fetch_bits.py takes
        fake.releases.clear()
        hz = os.path.join(td, "hz")
        sha = "d" * 40
        ent = os.path.join(hz, KEY)

        def entry_dir(drop=(), extra=None, wns="c64_basic 0.005\nddr2_test 2.995\n", frm=sha[:8] + "\n"):
            shutil.rmtree(hz, ignore_errors=True)
            os.makedirs(ent)
            files = {"c64_basic.bit": b"BITC", "ddr2_test.bit": b"BITD", "key": KEY[5:].encode() + b"\n", "from": frm.encode(), "wns.txt": wns.encode(),
                     "c64_basic.timing.rpt": b"T", "c64_basic.utilization.rpt": b"| Slice LUTs | 1 |", "c64_basic.steps.txt": b"S",
                     "c64_basic.vivado.log.gz": b"G", "ddr2_test.timing.rpt": b"T2", "DONE": b"", "SHA256SUMS": b"x  c64_basic.bit\n"}
            files.update(extra or {})
            for n, b in files.items():
                if n not in drop:
                    open(os.path.join(ent, n), "wb").write(b)
        benv = dict(base, BITS_KEYS=keys, BITS_DESIGNS="c64_basic ddr2_test", BUILDS_TOKEN="t")
        pb = ["ci/publish_bits.py", "--dir", hz, "--sha", sha, "--entries"]
        entry_dir()
        expect("publish_bits: an entry that is not this tree's is refused", run(pb + ['["c64u-ffffffffffffffff"]'], benv), 1, "not an entry of this tree")
        expect("publish_bits: no token", run(pb + ['["%s"]' % KEY], dict(benv, BUILDS_TOKEN="")), 1, "BUILDS_TOKEN")
        entry_dir(frm="eeeeeeee\n")
        expect("publish_bits: a from of another commit is refused", run(pb + ['["%s"]' % KEY], benv), 1, "not this commit")
        entry_dir(drop=("ddr2_test.bit",))
        expect("publish_bits: a missing bitstream is refused", run(pb + ['["%s"]' % KEY], benv), 1, "the designs are")
        entry_dir(wns="c64_basic -0.010\nddr2_test 2.995\n")
        expect("publish_bits: negative WNS is refused", run(pb + ['["%s"]' % KEY], benv), 1, "failed timing")
        entry_dir()
        os.symlink("/etc/hostname", os.path.join(ent, "link.txt"))
        expect("publish_bits: a link is refused", run(pb + ['["%s"]' % KEY], benv), 1, "no plain file")
        if fake.releases:
            errs.append("publish_bits: a refused entry left a release"); print("FAIL publish_bits: a refused entry left a release")
        entry_dir()
        r = run(pb + ['["%s"]' % KEY], benv)
        expect("publish_bits: a good entry", r, 0, "published fw-bit-" + KEY)
        rel = [x for x in fake.releases.values() if x["tag_name"] == "fw-bit-" + KEY]
        want_assets = sorted(("c64_basic.bit", "ddr2_test.bit", "key", "from", "wns.txt", "reports.tar.gz", "SHA256SUMS"))
        want_body = "Cache entry `%s`, built from `%s` of the source repository.\n\nSHA256SUMS lists every asset; GitHub shows the same digests." % (KEY, sha)
        if (len(rel) != 1 or rel[0]["draft"] or rel[0].get("prerelease") is not True or rel[0].get("name") != "fw-bit-" + KEY
                or rel[0].get("body") != want_body or rel[0].get("target_commitish") != "main" or sorted(a["name"] for a in rel[0]["assets"]) != want_assets):
            errs.append("publish_bits: the release"); print("FAIL publish_bits: the release %s" % [{k: v for k, v in x.items() if k != "assets"} for x in rel])
        else:
            data = {a["name"]: a["data"] for a in rel[0]["assets"]}
            with tarfile.open(fileobj=io.BytesIO(data["reports.tar.gz"]), mode="r:gz") as t:
                mem = [(m.name, m.mode, m.uid, m.gid, m.mtime, m.isreg()) for m in t.getmembers()]
            sums = data["SHA256SUMS"].decode().splitlines()
            ok = (mem == [(n, 0o644, 0, 0, 0, True) for n in sorted(("c64_basic.steps.txt", "c64_basic.timing.rpt", "c64_basic.utilization.rpt",
                                                                    "c64_basic.vivado.log.gz", "ddr2_test.timing.rpt"))]
                  and [x.split("  ")[1] for x in sums] == sorted(n for n in want_assets if n != "SHA256SUMS")
                  and all(hashlib.sha256(data[x.split("  ")[1]]).hexdigest() == x.split("  ")[0] for x in sums))
            print("%s publish_bits: reports.tar.gz and SHA256SUMS" % ("ok  " if ok else "FAIL"))
            if not ok:
                errs.append("publish_bits: reports.tar.gz and SHA256SUMS"); print("     %s / %s" % (mem, sums))
        # U54: the XC7A50T is there, the XC7A100T was not built: --present publishes what is there; without it the call fails
        open(keys, "w").write(KEY + "\n" + KEY100 + "\n")
        both = ['["%s","%s"]' % (KEY, KEY100)]
        expect("publish_bits: an entry that is not there is refused", run(pb + both, benv), 1)
        expect("publish_bits: --present leaves it out", run(pb + both + ["--present"], benv), 0, KEY100 + " was not built: left out")
        expect("publish_bits: --present with nothing there is refused", run(pb + ['["%s"]' % KEY100, "--present"], benv), 1, "none of the entries")
        e100 = os.path.join(hz, KEY100)
        os.makedirs(e100)
        for n, b in {"c64_basic.bit": b"BIT1", "key": KEY100[10:].encode() + b"\n", "from": sha[:8].encode() + b"\n", "wns.txt": b"c64_basic 0.133\n",
                     "c64_basic.timing.rpt": b"T"}.items():
            open(os.path.join(e100, n), "wb").write(b)
        expect("publish_bits: the XC7A100T's entry holds c64_basic alone", run(pb + both + ["--present"], benv), 0, "published fw-bit-" + KEY100)
        open(keys, "w").write(KEY + "\n")
        expect("publish_bits: a published release is left as it is", run(pb + ['["%s"]' % KEY], benv), 0, "left as it is")
        c3 = os.path.join(td, "bit-hz")
        r = run(["ci/fetch_bits.py"], dict(base, FETCH_KEYS=keys, CI_BIT_CACHE=c3))
        expect("publish_bits: ci/fetch_bits.py takes the Hetzner release", r, 0, "fetched fw-bit-" + KEY)
        if r.returncode == 0 and not (open(os.path.join(c3, KEY, "c64_basic.bit"), "rb").read() == b"BITC"
                                      and os.path.isfile(os.path.join(c3, KEY, "c64_basic.utilization.rpt"))):
            errs.append("publish_bits: the fetched entry"); print("FAIL publish_bits: the fetched entry %s" % os.listdir(os.path.join(c3, KEY)))

        # ci/publish_release.py
        fake.releases.clear()
        st = os.path.join(td, "stage")
        os.makedirs(st)
        assets = ("trex_crt.u2a", "trx64u.cor", "trx64u_100T.cor")
        for n, b in zip(assets, (b"TREX", b"COR", b"COR1")):
            open(os.path.join(st, n), "wb").write(b)

        def stage_meta(sums=True, drop=()):
            json.dump({"files": {n: e for n, e in manifest_files(st, assets).items() if n not in drop}}, open(os.path.join(st, "manifest.json"), "w"))
            if sums:
                write_sums(st, ("manifest.json",) + assets)
        stage_meta()
        sha = "b" * 40
        penv = dict(base, MC_SRC_REPO="owner/src", BUILDS_TOKEN="t", GITHUB_ACTIONS="true", GITHUB_EVENT_NAME="push", GITHUB_REPOSITORY="owner/src",
                    GITHUB_SHA=sha, CI_BRANCH="main", CI_REF_TYPE="branch", GITHUB_REF="refs/heads/main")
        pub = ["ci/publish_release.py", "--dir", st, "--sha", sha, "--tag"]
        expect("publish: a feature branch publishes nothing", run(pub + ["fw-t1-bbbbbbbb"], dict(penv, CI_BRANCH="t1", GITHUB_REF="refs/heads/t1")), 0,
               "nothing is published")
        expect("publish: a tag without our prefix", run(pub + ["main-bbbbbbbb"], penv), 1, "prefix")
        expect("publish: a pull request event", run(pub + ["fw-main-bbbbbbbb"], dict(penv, GITHUB_EVENT_NAME="pull_request")), 1, "push only")
        expect("publish: another repository's run", run(pub + ["fw-main-bbbbbbbb"], dict(penv, GITHUB_REPOSITORY="fork/src")), 1, "belongs to")
        expect("publish: main without a token", run(pub + ["fw-main-bbbbbbbb"], dict(penv, BUILDS_TOKEN="")), 1, "BUILDS_TOKEN")
        r = run(pub + ["fw-main-bbbbbbbb"], penv)
        expect("publish: main", r, 0, "(5 files)")
        rel = [x for x in fake.releases.values() if x["tag_name"] == "fw-main-bbbbbbbb"]
        if len(rel) != 1 or rel[0]["draft"] or sorted(a["name"] for a in rel[0]["assets"]) != sorted(("SHA256SUMS", "manifest.json") + assets):
            errs.append("publish: the release"); print("FAIL publish: the release %s" % rel)
        expect("publish: the same files again", run(pub + ["fw-main-bbbbbbbb"], penv), 0, "already published with exactly these files")
        open(os.path.join(st, "trx64u.cor"), "wb").write(b"COR2")
        expect("publish: a changed SHA256SUMS is refused", run(pub + ["fw-main-bbbbbbbb"], penv), 1, "SHA256SUMS lists")
        write_sums(st, ("manifest.json",) + assets)
        expect("publish: a manifest.json with another SHA-256 or size is refused", run(pub + ["fw-main-bbbbbbbb"], penv), 1, "trx64u.cor: manifest.json says")
        stage_meta(drop=("trex_crt.u2a",))
        expect("publish: a manifest.json that does not name every file is refused", run(pub + ["fw-main-bbbbbbbb"], penv), 1, "manifest.json's files name")
        stage_meta()
        expect("publish: other files under a published tag are refused", run(pub + ["fw-main-bbbbbbbb"], penv), 1, "immutable")
        expect("publish: a v* tag", run(pub + ["fw-v0.4.0-bbbbbbbb"], dict(penv, CI_BRANCH="v0.4.0", CI_REF_TYPE="tag", GITHUB_REF="refs/tags/v0.4.0")), 0,
               "published fw-v0.4.0-bbbbbbbb")

        # ci/prerelease.sh (U20 D22): staged, nothing published
        head = subprocess.run(["git", "-C", ROOT, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
        dl = os.path.join(td, "deliver")
        os.makedirs(dl)
        delivered = ("trx64u.cor", "trx64u_100T.cor", "trex_crt.u2a", "trx64u.elf", "deliver.json")
        for n, b in zip(delivered[:4], (b"COR", b"COR1", b"TREX", b"ELF")):
            open(os.path.join(dl, n), "wb").write(b)
        json.dump({"commit": head, "version": "0.4.2-dev+" + head[:8], "bitstream": {"entry": KEY}, "bitstream_100t": {"entry": KEY100}, "sdk": {"version": "0.0.1"}}, open(os.path.join(dl, "deliver.json"), "w"))
        write_sums(dl, delivered)
        pst = os.path.join(td, "pstage")
        prenv = dict(base, MC_SRC_REPO="owner/src", CI_DELIVER_IN=dl, CI_STAGE=pst, PRERELEASE_NO_PUBLISH="1", CI_BRANCH="main", CI_REF_TYPE="branch")
        expect("prerelease: the .cor and the sub-app staged", run_sh(["ci/prerelease.sh"], prenv), 0, "fw-main-%s staged" % head[:8])
        staged = sorted(os.listdir(pst)) if os.path.isdir(pst) else []
        m = json.load(open(os.path.join(pst, "manifest.json"))) if "manifest.json" in staged else {}
        sums = sorted(line.split()[1] for line in open(os.path.join(pst, "SHA256SUMS"))) if "SHA256SUMS" in staged else []
        if (staged != sorted(("SHA256SUMS", "manifest.json") + assets) or m.get("files") != manifest_files(pst, assets)
                or sums != sorted(("manifest.json",) + assets) or m.get("commit") != head
                or m.get("bitstream_100t") != {"entry": KEY100}):
            errs.append("prerelease: the staged files"); print("FAIL prerelease: the staged files %s, manifest %s, SHA256SUMS %s" % (staged, m, sums))
        write_sums(dl, [n for n in delivered if n != "trex_crt.u2a"])
        expect("prerelease: an artifact whose SHA256SUMS leaves out trex_crt.u2a is refused", run_sh(["ci/prerelease.sh"], prenv), 1, "does not list trex_crt.u2a")
        os.remove(os.path.join(dl, "trex_crt.u2a"))
        expect("prerelease: an artifact without trex_crt.u2a is refused", run_sh(["ci/prerelease.sh"], prenv), 1, "has no trex_crt.u2a")

        # tools/release_trx64u.sh (U20 D22): download and check, on a pre-release of a small .cor made here
        spec = importlib.util.spec_from_file_location("emu_ops", os.path.join(ROOT, "software", "trx64u", "tools", "emu_ops.py"))
        emu_ops = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(emu_ops)
        trex = u2a("trex_crt", b"T" * 33)
        corb = small_cor("0.4.2-dev+cccccccc", [("apps/other.u2a", b"X" * 5), ("apps/trex_crt.u2a", trex)])
        cor100 = small_cor("0.4.2-dev+cccccccc", [("apps/other.u2a", b"X" * 5), ("apps/trex_crt.u2a", trex)], "xc7a100t")
        app2 = small_cor("0.4.2-dev+cccccccc", [("apps/other.u2a", b"X" * 5), ("apps/trex_crt.u2a", trex)], "xc7a100t", b"APP2")
        with open(os.path.join(td, "c.cor"), "wb") as f:
            f.write(corb)
        _, recs, _ = emu_ops.read_cor(os.path.join(td, "c.cor"))
        if emu_ops.cor_files(recs[8]) != {"apps/other.u2a": b"X" * 5, "apps/trex_crt.u2a": trex}:
            errs.append("emu_ops: record 8"); print("FAIL emu_ops: record 8 read back otherwise")
        else:
            print("ok   emu_ops: record 8 read back")
        renv = dict(base, MC_SRC_REPO="owner/src")

        def release(label, files, rc, text, size=None):
            m = {"source_repo": "owner/src", "commit": "c" * 40, "version": "0.4.2-dev+cccccccc",
                 "files": {n: {"sha256": hashlib.sha256(b).hexdigest(), "size": len(b)} for n, b in files.items() if n != "notes.txt"}}
            if size:
                m["files"][size]["size"] += 1
            fake.releases.clear()
            fake.add("fw-main-cccccccc", dict(files, **{"manifest.json": json.dumps(m).encode()}))
            out = os.path.join(td, "dist-" + re.sub(r"\W", "_", label))
            os.makedirs(os.path.join(out, "pkg-fw-main-cccccccc"))
            open(os.path.join(out, "pkg-fw-main-cccccccc", "trex_crt.u2a"), "wb").write(trex)  # a file of an earlier download must not count
            expect("release: " + label, run_sh(["tools/release_trx64u.sh", "fw-main-cccccccc", "--out", out], renv), rc, text)
        good = {"trx64u.cor": corb, "trx64u_100T.cor": cor100, "trex_crt.u2a": trex}
        release("a good pre-release", good, 0, "is the file both .cor files carry")
        release("trx64u_100T.cor missing", {n: b for n, b in good.items() if n != "trx64u_100T.cor"}, 1, "has no trx64u_100T.cor")
        release("the 50T's file under the 100T's name", dict(good, **{"trx64u_100T.cor": corb}), 1, "is of the xc7a50t")
        release("two different apps", dict(good, **{"trx64u_100T.cor": app2}), 1, "record 3 differs")
        release("trex_crt.u2a missing", {n: b for n, b in good.items() if n != "trex_crt.u2a"}, 1, "has no trex_crt.u2a")
        release("a trex_crt.u2a the .cor does not carry", dict(good, **{"trex_crt.u2a": u2a("trex_crt", b"Q" * 33)}), 1, "apps/trex_crt.u2a the .cor's record 8")
        release("a size in manifest.json that is not the file's", good, 1, "trex_crt.u2a is not the file manifest.json names", size="trex_crt.u2a")
        release("an asset manifest.json does not name", dict(good, **{"notes.txt": b"N"}), 1, "manifest.json's files name")
    srv.shutdown()
    print("test_builds: %s" % ("%d failed: %s" % (len(errs), "; ".join(errs)) if errs else "all passed"))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
