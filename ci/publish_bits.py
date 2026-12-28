#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""U27: the release of a bitstream entry built by Vivado on Hetzner:
tag and name <BUILDS_TAG_PREFIX>bit-<entry> in the builds repository, a pre-release (not a draft, not latest) on the repository's default branch,
the body below, one asset per file of the entry (the bitstreams, key, from, wns.txt), the reports (*.rpt, *.log, *.log.gz, *.steps.txt) in one
reports.tar.gz (plain members, mode 644, owner 0, time 0, in name order), and SHA256SUMS over every other asset in name order. ci/fetch_bits.py
reads it.

  ci/publish_bits.py --dir DIR --sha FULL-SHA --entries JSON [--present]
    DIR       the artifact of job hz_vivado: DIR/<entry>/ per entry (ci/ephemeral/vivado_build.sh)
    --entries the dispatcher's list of missing entries (ci/order.py `entries`); every one must be a name ci/keys.sh prints for this tree
    --present entries without a directory in DIR are named and left out (U54: the XC7A100T is built after the XC7A50T, and a build that fails there
              does not throw the finished one away); at least one must be there
    env  BUILDS_TOKEN   an installation token of the GitHub App with Contents: write on the builds repository
         MC_BUILDS_REPO, BUILDS_TAG_PREFIX   default from ci/pkg.env; PUBLISH_API default https://api.github.com (tests)
         BITS_KEYS      a file with the entry names, instead of ci/keys.sh (tests); BITS_DESIGNS the design names, instead of designs/*/build.tcl

The files of an entry come from a machine that ran the commit's code, so nothing is taken before it passed: plain files with names GitHub keeps,
no link, no directory; `key` is the entry's key and `from` this commit's abbreviated hash (git's --short=8; each with a newline, as
ci/bitstream.sh writes them);
one non-empty <design>.bit per designs/*/build.tcl (c64u_100t: c64_basic.bit alone, ci/bitstream.sh) and no other bitstream; wns.txt one line per design, a number not below zero or `none`.
The release is made as a draft, every upload's digest compared with the file, SHA256SUMS last, then published (a published release is immutable).
A release that is published already (an earlier run) is left as it is; when publishing fails and the release is found published
afterwards, that one stands. Any other failure deletes the draft.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import stat
import subprocess
import sys
import tarfile
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import publish_release as pr  # noqa: E402  (the API client and the upload of the fw- pre-release, one source)

ENTRY = re.compile(r"^(c64u|c64u_100t)-([0-9a-f]{16})$")
NAME_OK = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._+-]{0,99}$")
REPORT_SUFFIXES = (".rpt", ".log", ".log.gz", ".steps.txt")
BODY = "Cache entry `%s`, built from `%s` of the source repository.\n\nSHA256SUMS lists every asset; GitHub shows the same digests."
NOT_PUBLISHED = ("DONE", "SHA256SUMS")


class BitsError(Exception):
    pass


def keys():
    f = os.environ.get("BITS_KEYS")
    if f:
        text = open(f).read()
    else:
        r = subprocess.run([os.path.join(HERE, "keys.sh")], capture_output=True, text=True)
        if r.returncode != 0:
            raise BitsError("ci/keys.sh failed: " + r.stderr.strip()[-300:])
        text = r.stdout
    return [n.strip() for n in text.splitlines() if n.strip()]


def designs():
    d = os.environ.get("BITS_DESIGNS")
    if d:
        return sorted(d.split())
    return sorted(os.path.basename(os.path.dirname(p)) for p in glob.glob(os.path.join(ROOT, "designs", "*", "build.tcl")))


def collect(entry, d, sha, names):
    """(assets [(name, path)], reports [path]) of DIR/<entry>, after the checks of the header."""
    if os.path.islink(d) or not os.path.isdir(d):
        raise BitsError("%s: no directory %s" % (entry, d))
    assets, reports, files = [], [], {}
    for n in sorted(os.listdir(d)):
        p = os.path.join(d, n)
        st = os.lstat(p)
        if stat.S_ISLNK(st.st_mode) or not stat.S_ISREG(st.st_mode):
            raise BitsError("%s: %s is no plain file" % (entry, n))
        if not NAME_OK.match(n) or n == "reports.tar.gz":
            raise BitsError("%s: file name %r" % (entry, n[:60]))
        if st.st_size > pr.MAX_ASSET:
            raise BitsError("%s: %s is larger than %d MiB" % (entry, n, pr.MAX_ASSET >> 20))
        files[n] = p
    key = ENTRY.match(entry).group(2)
    if open(files.get("key", os.devnull)).read() != key + "\n":
        raise BitsError("%s: its file key is not %s" % (entry, key))
    fr = open(files.get("from", os.devnull)).read()
    if not (fr.endswith("\n") and re.match(r"^[0-9a-f]{8,40}$", fr.strip()) and sha.startswith(fr.strip())):
        raise BitsError("%s: its file from is not this commit (%s)" % (entry, sha[:8]))
    bits = sorted(n[:-4] for n in files if n.endswith(".bit"))
    if bits != names:
        raise BitsError("%s: bitstreams %s, the designs are %s" % (entry, bits, names))
    for n in names:
        if os.path.getsize(files[n + ".bit"]) == 0:
            raise BitsError("%s: %s.bit is empty" % (entry, n))
    wns = {}
    for line in open(files.get("wns.txt", os.devnull)):
        m = re.match(r"^([A-Za-z0-9_]+) (none|-?[0-9]+(\.[0-9]+)?)$", line.rstrip("\n"))
        if not m or m.group(1) in wns:
            raise BitsError("%s: wns.txt line %r" % (entry, line[:60]))
        wns[m.group(1)] = m.group(2)
    if sorted(wns) != names:
        raise BitsError("%s: wns.txt names %s, the designs are %s" % (entry, sorted(wns), names))
    for n, v in wns.items():
        if v != "none" and float(v) < 0:
            raise BitsError("%s: %s failed timing (WNS %s ns)" % (entry, n, v))
    for n, p in files.items():
        if n in NOT_PUBLISHED:
            continue
        if n.endswith(REPORT_SUFFIXES):
            reports.append(p)
        else:
            assets.append((n, p))
    return assets, reports, wns


def reports_tar(reports, dest):
    with tarfile.open(dest, "w:gz") as t:
        for p in reports:
            ti = tarfile.TarInfo(os.path.basename(p))
            ti.size = os.path.getsize(p)
            ti.mtime = 0
            ti.mode = 0o644
            with open(p, "rb") as f:
                t.addfile(ti, f)


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def released(api, repo, tag):
    r = api.call("GET", "repos/%s/releases/tags/%s" % (repo, tag))
    return r if r and not r.get("draft") else None


def publish(api, repo, tag, entry, sha, assets, reports, log=print):
    cur = released(api, repo, tag)
    if cur:
        log("publish_bits: %s is published already (%d assets): left as it is" % (tag, len(cur.get("assets", []))))
        return cur
    with tempfile.TemporaryDirectory() as tmp:
        assets = list(assets)
        if reports:
            rt = os.path.join(tmp, "reports.tar.gz")
            reports_tar(reports, rt)
            assets.append(("reports.tar.gz", rt))
        sums = {n: sha256(p) for n, p in assets}
        sp = os.path.join(tmp, "SHA256SUMS")
        with open(sp, "w") as f:
            for n in sorted(sums):
                f.write("%s  %s\n" % (sums[n], n))
        sums["SHA256SUMS"] = sha256(sp)
        for page in range(1, 6):
            items = api.call("GET", "repos/%s/releases?per_page=100&page=%d" % (repo, page)) or []
            for r in items:
                if r.get("draft") and r.get("tag_name") == tag:
                    api.call("DELETE", "repos/%s/releases/%d" % (repo, r["id"]))      # a half-made release of an earlier try
            if len(items) < 100:
                break
        branch = (api.call("GET", "repos/%s" % repo) or {}).get("default_branch", "main")
        rel = api.call("POST", "repos/%s/releases" % repo, {"tag_name": tag, "target_commitish": branch, "name": tag, "body": BODY % (entry, sha),
                                                             "draft": True, "prerelease": True, "make_latest": "false"})
        try:
            upload = re.sub(r"\{.*$", "", rel["upload_url"])
            if not (upload.startswith(pr.UPLOADS) or upload.startswith(api.base + "/")):
                raise BitsError("upload address %r is not GitHub's" % upload[:60])
            for n, p in sorted(assets) + [("SHA256SUMS", sp)]:                  # SHA256SUMS last
                a = api.call("POST", upload + "?name=" + n, data_path=p)
                if (a.get("digest") or "") not in ("", "sha256:" + sums[n]):
                    raise BitsError("%s: uploaded as %s, the file is %s" % (n, a["digest"][7:19], sums[n][:12]))
            back = api.call("GET", "repos/%s/releases/%d" % (repo, rel["id"]))
            have = {a["name"]: (a.get("digest") or "")[7:] for a in back.get("assets", [])}
            if have != sums:
                raise BitsError("the draft holds %s, expected %s" % (sorted(have), sorted(sums)))
            out = api.call("PATCH", "repos/%s/releases/%d" % (repo, rel["id"]), {"draft": False, "prerelease": True, "make_latest": "false"})
            if out.get("draft"):
                raise BitsError("%s is still a draft after publishing" % tag)
        except (pr.PublishError, BitsError) as e:
            try:
                api.call("DELETE", "repos/%s/releases/%d" % (repo, rel["id"]), tries=1)
            except pr.PublishError:
                pass
            cur = released(api, repo, tag)
            if cur:
                log("publish_bits: %s failed (%s), but %s is published meanwhile: that release stands" % (tag, e, tag))
                return cur
            raise
    log("publish_bits: published %s in %s (%d assets)" % (tag, repo, len(sums)))
    return out


def main(argv=None):
    pkg = pr.env_file(os.path.join(HERE, "pkg.env"))
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", required=True)
    ap.add_argument("--sha", required=True)
    ap.add_argument("--entries", required=True)
    ap.add_argument("--present", action="store_true")
    a = ap.parse_args(argv)
    if not re.match(r"^[0-9a-f]{40}$", a.sha):
        raise BitsError("--sha wants the full commit")
    try:
        entries = json.loads(a.entries)
    except ValueError:
        raise BitsError("--entries is no JSON list")
    if not isinstance(entries, list) or not entries:
        raise BitsError("--entries names no entry")
    ours = keys()
    names = {"c64u": designs(), "c64u_100t": ["c64_basic"]}      # what ci/bitstream.sh builds per part
    repo = os.environ.get("MC_BUILDS_REPO") or pkg["MC_BUILDS_REPO"]
    prefix = os.environ.get("BUILDS_TAG_PREFIX", pkg["BUILDS_TAG_PREFIX"])
    token = os.environ.get("BUILDS_TOKEN", "")
    if not token:
        raise BitsError("BUILDS_TOKEN is not set")
    api = pr.Api(os.environ.get("PUBLISH_API", "https://api.github.com"), token)
    if a.present:
        gone = [e for e in entries if not os.path.isdir(os.path.join(a.dir, str(e)))]
        if len(gone) == len(entries):
            raise BitsError("%s holds none of the entries %s" % (a.dir, " ".join(map(str, entries))))
        for e in gone:
            print("publish_bits: %s was not built: left out" % e)
        entries = [e for e in entries if e not in gone]
    for e in entries:
        if not isinstance(e, str) or not ENTRY.match(e) or e not in ours:
            raise BitsError("%r is not an entry of this tree (ci/keys.sh: %s)" % (str(e)[:60], " ".join(ours)))
        assets, reports, wns = collect(e, os.path.join(a.dir, e), a.sha, names[ENTRY.match(e).group(1)])
        print("publish_bits: %s from %s: %s; WNS %s" % (e, a.sha[:8], ", ".join(n for n, _ in assets), ", ".join("%s %s" % kv for kv in sorted(wns.items()))))
        publish(api, repo, prefix + "bit-" + e, e, a.sha, assets, reports)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (BitsError, pr.PublishError) as e:
        print("ci/publish_bits.py: %s" % e, file=sys.stderr)
        sys.exit(1)
