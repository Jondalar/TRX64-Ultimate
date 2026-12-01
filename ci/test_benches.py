#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""U28: the bench selection of the dispatcher (ci/benches.py) and ci/sims.sh's --only/--passed, on fake git trees and a fake GitHub API (no
network, no token). The cases (docs/specs/U28-dispatcher-selects-benches.md §4):

   1 a bench outside M does not run            6 the last green run's artifact missing or unreadable: all of M runs, the summary says why
   2 a bench of M that is not proven runs      7 a bench without a ci/sims.deps line (or a wrong one) is never selected; `check` names it
   3 a bench of M proven (same key) is skipped 8 a fork's pull request cannot make a bench proven (by its branch name, or as the run itself)
   4 proven once, but its key changed: runs    9 end to end: run, then the same commit again (nothing runs), then once more (the proof carried)
   5 no last green run: all of M runs         10 ci/sims.sh --only runs exactly the list (an empty one: none), each bench in its copy (an
  11 the artifact's download: the token goes      undeclared file fails it), --passed names the PASSes; --whole-tree refused under CI
     to the API, not to the redirect's address 12 a comment-only edit of an input is no change (not in M, still proven); a code edit is
  13 the normaliser per file type: comments, blank lines and indentation out, strings, heredocs and continued Tcl lines kept

Every case also runs on a copy of the code with one planted fault (a rule broken) and must fail there: the negative control.

  python3 -I ci/test_benches.py"""
import http.server
import importlib.util
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REPO = "owner/trx"
FORK = "someone/trx"
IMAGE = "ghcr.io/x/sim@sha256:" + "a" * 64
GIT = ("git", "-c", "user.name=t", "-c", "user.email=t@example.org", "-c", "commit.gpgsign=false", "-c", "init.defaultBranch=integration")
ENV = dict(os.environ, GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull, LC_ALL="C")

SIMS_TXT = """# tier|name|timeout|command
1|a|60|echo PASS a
1|b|60|echo PASS b
2|c|60|echo PASS c
1|t|60|echo PASS t
"""
SIMS_DEPS = """# fake
@m = designs/lib/m.v
a: designs/a.v
b: designs/b.v
  @m
c: designs/c.v
t: tools/t.py designs/a.v
"""
MATRIX = """jobs:
  lint:
    container:
      image: ghcr.io/x/other@sha256:%s
  sims:
    name: x
    container:
      image: %s
  bits:
    runs-on: x
""" % ("b" * 64, IMAGE)


def git(d, *args):
    r = subprocess.run(GIT + ("-C", d) + args, capture_output=True, text=True, env=ENV)
    if r.returncode != 0:
        raise RuntimeError("git %s: %s" % (" ".join(args), r.stderr))
    return r.stdout.strip()


def write(d, files):
    for path, text in files.items():
        p = os.path.join(d, path)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as f:
            f.write(text)


def commit(d, files, msg="c"):
    write(d, files)
    git(d, "add", "-A")
    git(d, "commit", "-q", "-m", msg)
    return git(d, "rev-parse", "HEAD")


def fake_repo(td):
    """A repository whose integration is one commit, origin/integration pointing at it, and a branch `feat` checked out on it."""
    d = os.path.join(td, "repo")
    os.makedirs(d)
    git(d, "init", "-q")
    commit(d, {"designs/a.v": "a\n", "designs/b.v": "b\n", "designs/c.v": "c\n", "designs/lib/m.v": "m\n", "tools/t.py": "t\n",
               "docs/x.md": "x\n", "ci/sims.txt": SIMS_TXT, "ci/sims.deps": SIMS_DEPS, "ci/sims.sh": "#!/bin/sh\nKEY_EPOCH=1\n",
               ".github/workflows/matrix.yml": MATRIX}, "integration")
    git(d, "update-ref", "refs/remotes/origin/integration", "HEAD")
    git(d, "checkout", "-q", "-b", "feat")
    return d


def load(src, td, tag):
    path = os.path.join(td, "benches_%s.py" % tag)
    with open(path, "w") as f:
        f.write(src)
    spec = importlib.util.spec_from_file_location("benches_" + tag, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


# --- the fake API ------------------------------------------------------------------------------------------------------------------------

def zipped(rec):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        z.writestr("sims-passed.json", json.dumps(rec))
    return buf.getvalue()


class FakeApi:
    """The Api's four reads over a list of runs, newest first. runs() filters by head branch only, as GitHub's `branch` parameter does."""

    def __init__(self, runs=()):
        self.list = list(runs)

    def add(self, rid, ref, sha, event="push", head_repo=REPO, conclusion="success", sims="success", artifact=None):
        self.list.insert(0, {"id": rid, "head_branch": ref, "head_sha": sha, "event": event, "head_repository": {"full_name": head_repo},
                             "repository": {"full_name": REPO}, "conclusion": conclusion, "_sims": sims, "_art": artifact})

    def runs(self, ref):
        return [r for r in self.list if r["head_branch"] == ref]

    def jobs(self, run_id):
        r = next(x for x in self.list if x["id"] == run_id)
        jobs = [{"name": "matrix / 1 Lint (tree)", "conclusion": "success"}]
        if r["_sims"]:
            jobs.append({"name": "matrix / 2 Sims (bits:c64_basic, 3 to run)", "conclusion": r["_sims"]})
        return jobs

    def artifacts(self, run_id):
        r = next(x for x in self.list if x["id"] == run_id)
        return [] if r["_art"] is None else [{"name": "sims-passed", "expired": False, "_bytes": r["_art"]}]

    def download(self, art):
        return art["_bytes"]


def record(rid, sha, benches):
    return {"version": 1, "run": rid, "sha": sha, "benches": {n: {"key": k, "run": rid, "sha": sha} for n, k in benches.items()}}


# --- the cases ---------------------------------------------------------------------------------------------------------------------------

def sel_of(bm, d, api=None, ref="feat", event="push", ref_type="branch"):
    return bm.select(d, ref, ref_type=ref_type, event=event, repo=REPO, run_id="999", api=api)


def case_1_outside_m(bm, td):
    d = fake_repo(td)
    commit(d, {"designs/a.v": "a2\n"})
    s = sel_of(bm, d)
    assert s["m"] == ["a", "t"], s["m"]
    assert "b" not in s["run"] and "c" not in s["run"], s["run"]


def keys_now(bm, d):
    return {n: b["key"] for n, b in sel_of(bm, d)["benches"].items()}


def case_2_not_proven_runs(bm, td):
    d = fake_repo(td)
    sha = commit(d, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d)
    api = FakeApi()
    api.add(10, "feat", sha, artifact=zipped(record(10, sha, {"t": k["t"]})))
    s = sel_of(bm, d, api)
    assert s["last_green"]["run"] == 10 and s["last_green"]["used"], s["last_green"]
    assert sorted(s["proven"]) == ["t"] and s["run"] == ["a"], (s["proven"], s["run"])


def case_3_proven_skipped(bm, td):
    d = fake_repo(td)
    sha = commit(d, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d)
    api = FakeApi()
    api.add(11, "feat", sha, artifact=zipped(record(11, sha, {"a": k["a"], "t": k["t"]})))
    s = sel_of(bm, d, api)
    assert s["m"] == ["a", "t"] and sorted(s["proven"]) == ["a", "t"] and s["run"] == [], (s["m"], s["proven"], s["run"])


def case_4_key_changed_runs(bm, td):
    d = fake_repo(td)
    old = commit(d, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d)
    api = FakeApi()
    api.add(12, "feat", old, artifact=zipped(record(12, old, {"a": k["a"], "t": k["t"]})))
    commit(d, {"designs/a.v": "a3\n"})
    s = sel_of(bm, d, api)
    assert s["run"] == ["a", "t"] and not s["proven"], (s["run"], s["proven"])
    # the same with only a's command changed in ci/sims.txt (the line is an input), and with the simulators' image changed
    d2 = fake_repo(os.path.join(td, "2"))
    old = commit(d2, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d2)
    api = FakeApi()
    api.add(13, "feat", old, artifact=zipped(record(13, old, {"a": k["a"], "t": k["t"]})))
    commit(d2, {"ci/sims.txt": SIMS_TXT.replace("echo PASS a", "echo PASS a; true")})
    s = sel_of(bm, d2, api)
    assert "a" in s["run"] and "a" not in s["proven"], (s["run"], s["proven"])
    commit(d2, {".github/workflows/matrix.yml": MATRIX.replace(IMAGE, IMAGE.replace("a" * 64, "c" * 64))})
    s = sel_of(bm, d2, api)
    assert s["m"] == ["a", "b", "c", "t"] and s["run"] == ["a", "b", "c", "t"], (s["m"], s["run"])


def case_5_no_green_run(bm, td):
    d = fake_repo(td)
    sha = commit(d, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d)
    api = FakeApi()
    api.add(20, "feat", sha, conclusion="failure", artifact=zipped(record(20, sha, {"a": k["a"], "t": k["t"]})))
    api.add(21, "feat", sha, sims="", artifact=zipped(record(21, sha, {"a": k["a"], "t": k["t"]})))
    api.add(22, "feat", sha, sims="skipped", artifact=zipped(record(22, sha, {"a": k["a"], "t": k["t"]})))
    api.add(23, "other", sha, artifact=zipped(record(23, sha, {"a": k["a"], "t": k["t"]})))
    s = sel_of(bm, d, api)
    assert s["last_green"]["run"] is None and not s["proven"] and s["run"] == ["a", "t"], (s["last_green"], s["proven"], s["run"])
    text = "\n".join(bm.summary_lines(s))
    assert "Last green run used: none" in text and "is green with its sims job run" in text, text


def case_6_artifact_missing(bm, td):
    d = fake_repo(td)
    sha = commit(d, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d)
    api = FakeApi()
    api.add(30, "feat", sha, artifact=zipped(record(30, sha, {"a": k["a"], "t": k["t"]})))   # older, readable: never taken instead
    api.add(31, "feat", sha, artifact=None)
    s = sel_of(bm, d, api)
    text = "\n".join(bm.summary_lines(s))
    assert s["last_green"]["run"] == 31 and not s["proven"] and s["run"] == ["a", "t"], (s["last_green"], s["run"])
    assert "has no artifact sims-passed" in text and "its list not used" in text, text
    # unreadable: the record names another run; a zip without the file; not a zip
    for rid, art in ((32, zipped(record(30, sha, {"a": k["a"]}))), (33, b"PK\x05\x06" + b"\0" * 18), (34, b"not a zip")):
        api.add(rid, "feat", sha, artifact=art)
        s = sel_of(bm, d, api)
        text = "\n".join(bm.summary_lines(s))
        assert s["last_green"]["run"] == rid and not s["proven"] and s["run"] == ["a", "t"], (rid, s["proven"], s["run"])
        assert "of run %d is unreadable" % rid in text, text


def case_7_no_deps_line(bm, td):
    d = fake_repo(td)
    commit(d, {"tools/t.py": "t2\n"})
    s = sel_of(bm, d)
    assert s["m"] == ["t"], s["m"]
    # a bench without a line (u) and one whose line names a file that is gone (c): never selected, not even when every input changes
    commit(d, {"ci/sims.txt": SIMS_TXT + "1|u|60|echo PASS u\n", "ci/sims.deps": SIMS_DEPS.replace("c: designs/c.v", "c: designs/gone.v"),
               ".github/workflows/matrix.yml": MATRIX.replace(IMAGE, IMAGE.replace("a" * 64, "d" * 64))})
    s = sel_of(bm, d)
    assert s["m"] == ["a", "b", "t"] and "u" not in s["benches"] and "c" not in s["benches"], s["m"]
    text = "\n".join(bm.summary_lines(s))
    assert "u has no ci/sims.deps line" in text and "gone.v" in text, text
    faults = bm.check(d)
    assert any("u has no ci/sims.deps line" in f for f in faults) and any("gone.v" in f for f in faults), faults
    commit(d, {"ci/sims.deps": SIMS_DEPS + "u: designs/a.v\nold: designs/a.v\n"})
    assert bm.check(d) == ["ci/sims.deps has a line for old, which ci/sims.txt does not list"], bm.check(d)


def case_8_fork(bm, td):
    d = fake_repo(td)
    sha = commit(d, {"designs/a.v": "a2\n"})
    k = keys_now(bm, d)
    forged = {"a": k["a"], "t": k["t"]}
    # a fork's pull request from a branch named like ours: its run has that head branch, and an artifact the fork's code wrote
    api = FakeApi()
    api.add(40, "feat", sha, event="pull_request", head_repo=FORK, artifact=zipped(record(40, sha, forged)))
    s = sel_of(bm, d, api)
    assert s["last_green"]["run"] is None and not s["proven"] and s["run"] == ["a", "t"], (s["last_green"], s["proven"])
    # the pull request's own run takes no proven, even where a run of that ref would offer them
    api = FakeApi()
    api.add(41, "pr-7", sha, artifact=zipped(record(41, sha, forged)))
    s = sel_of(bm, d, api, ref="pr-7", event="pull_request")
    assert s["last_green"]["run"] is None and not s["proven"] and s["run"] == ["a", "t"], (s["last_green"], s["proven"])
    assert "a pull request takes no proven" in "\n".join(bm.summary_lines(s))


def case_9_end_to_end(bm, td):
    d = fake_repo(td)
    sha = commit(d, {"designs/a.v": "a2\n"})
    api = FakeApi()
    s1 = sel_of(bm, d, api)
    assert s1["run"] == ["a", "t"]
    api.add(50, "feat", sha, artifact=zipped(bm.passed_record(s1, ["a", "t"], 50, sha)))
    s2 = sel_of(bm, d, api)
    assert s2["run"] == [] and sorted(s2["proven"]) == ["a", "t"], (s2["run"], s2["proven"])
    api.add(51, "feat", sha, artifact=zipped(bm.passed_record(s2, [], 51, sha)))
    s3 = sel_of(bm, d, api)
    assert s3["last_green"]["run"] == 51 and s3["run"] == [] and sorted(s3["proven"]) == ["a", "t"], (s3["last_green"], s3["run"])
    assert s3["proven"]["a"]["run"] == 50, s3["proven"]
    # a new commit that changes b: b runs, a and t stay proven
    sha2 = commit(d, {"designs/b.v": "b2\n"})
    s4 = sel_of(bm, d, api)
    assert s4["run"] == ["b"] and sorted(s4["proven"]) == ["a", "t"], (s4["run"], s4["proven"])
    # a bench the dispatcher did not list cannot be recorded as passed
    try:
        bm.passed_record(s4, ["c"], 52, sha2)
    except bm.BenchError:
        pass
    else:
        raise AssertionError("passed_record took a bench the dispatcher did not list")
    # the CLI as the sims job calls it
    plan, passed, out = (os.path.join(td, f) for f in ("plan.json", "passed.txt", "sp/sims-passed.json"))
    json.dump({"version": 1, "benches": s4}, open(plan, "w"))
    open(passed, "w").write("b\n")
    r = subprocess.run([sys.executable, "-I", bm.__file__, "list", "--plan", plan], capture_output=True, text=True)
    assert r.returncode == 0 and r.stdout.split() == ["b"], (r.returncode, r.stdout, r.stderr)
    r = subprocess.run([sys.executable, "-I", bm.__file__, "passed", "--plan", plan, "--passed", passed, "--run", "52", "--sha", sha2,
                        "--out", out], capture_output=True, text=True)
    rec = json.load(open(out)) if r.returncode == 0 else {}
    assert sorted(rec.get("benches", {})) == ["a", "b", "t"] and rec["benches"]["b"]["run"] == 52, (r.stderr, rec)


def case_12_comments(bm, td):
    d = fake_repo(td)
    commit(d, {"designs/a.v": "module a(input x, output y);\n  assign y = x;\nendmodule\n"}, "integration code")
    git(d, "update-ref", "refs/remotes/origin/integration", "HEAD")
    sha = commit(d, {"designs/a.v": "// a header\nmodule a(input x, output y); /* ports */\n\n    assign y = x;   // the wire\nendmodule\n"})
    s = sel_of(bm, d)
    assert s["m"] == [], "a comment-only edit put %s in M" % s["m"]
    k = keys_now(bm, d)
    api = FakeApi()
    api.add(60, "feat", sha, artifact=zipped(record(60, sha, {"a": k["a"], "t": k["t"]})))
    commit(d, {"designs/a.v": "module a(input x, output y);\n  assign y = x;\nendmodule\n// the wire\n", "designs/b.v": "b2\n"})
    s = sel_of(bm, d, api)
    assert s["m"] == ["b"], s["m"]
    commit(d, {"designs/a.v": "module a(input x, output y);\n  assign y = ~x;\nendmodule\n"})
    s = sel_of(bm, d, api)
    assert s["m"] == ["a", "b", "t"] and s["run"] == ["a", "b", "t"], (s["m"], s["run"])
    # once more proven: the comment edit after the green run keeps the key
    d2 = fake_repo(os.path.join(td, "2"))
    sha = commit(d2, {"designs/a.v": "a2;\n"})
    k = keys_now(bm, d2)
    api = FakeApi()
    api.add(61, "feat", sha, artifact=zipped(record(61, sha, {"a": k["a"], "t": k["t"]})))
    commit(d2, {"designs/a.v": "a2; // proven still\n"})
    s = sel_of(bm, d2, api)
    assert sorted(s["proven"]) == ["a", "t"] and s["run"] == [], (s["proven"], s["run"])


# (path, old, new, same?): the normaliser's answer for each file type
PAIRS = [
    ("x.v", "assign a = b; // x\n", "  assign a = b;\n\n", True),
    ("x.v", "/* c\n d */ wire w;\n", "wire w;\n", True),
    ("x.v", '$display("a // b");\n', '$display("a // c");\n', False),
    ("x.v", "assign a = b;\n", "assign a = c;\n", False),
    ("x.sv", "`define X 1 // one\n", "`define X 1\n", True),
    ("x.vhd", "a <= b; -- x\n", "a <= b;\n", True),
    ("x.vhd", 'x <= "--a";\n', 'x <= "--b";\n', False),
    ("x.vhd", "c <= '-'; -- k\n", "c <= '-';\n", True),
    ("x.vhd", "if s'event then -- e\n", "if s'event then\n", True),
    ("x.cpp", "int a; // x\n", "int a;\n", True),
    ("x.cpp", 'p("//x");\n', 'p("//y");\n', False),
    ("x.py", "# c\nx = 1  # k\n", "x = 1\n", True),
    ("x.py", 'x = "#a"\n', 'x = "#b"\n', False),
    ("x.py", "if x:\n  y = 1\n", "if x:\n    y = 1\n", True),
    ("x.py", "if x:\n    y = 1\nz = 2\n", "if x:\n    y = 1\n    z = 2\n", False),
    ("x.sh", "#!/bin/sh\n# c\necho a # k\n", "#!/bin/sh\necho a\n", True),
    ("x.sh", 'echo "a #b"\n', 'echo "a #c"\n', False),
    ("x.sh", "echo 'a #b'\n", "echo 'a #c'\n", False),
    ("x.sh", "echo ${#x}\n", "echo ${#y}\n", False),
    ("x.sh", "cat <<EOF\n# keep\nEOF\n", "cat <<EOF\n# changed\nEOF\n", False),
    ("x.sh", "#!/bin/sh\necho a\n", "#!/bin/bash\necho a\n", False),
    ("x.tcl", "# c\nset a 1\n", "set a 1\n", True),
    ("x.tcl", "set l [list \\\n  # x \\\n]\n", "set l [list \\\n  # y \\\n]\n", False),
    ("ci/roms.txt", "# c\nab 1 x\n", "ab 1 x\n", True),
    ("x.mem", "00 // a\n", "00 // b\n", False),
]


def case_13_normaliser(bm, td):
    bad = []
    for path, old, new, same in PAIRS:
        got = bm.normalise(path, old.encode()) == bm.normalise(path, new.encode())
        if got != same:
            bad.append("%s: %r -> %r: %s" % (path, old, new, "same" if got else "differs"))
    assert not bad, bad


def case_11_download(bm, td):
    seen = {}
    payload = zipped({"x": 1})

    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            seen[self.path.split("?")[0]] = self.headers.get("Authorization")
            if self.path.startswith("/api/repos/%s/actions/artifacts/5/zip" % REPO):
                self.send_response(302)
                self.send_header("Location", "http://127.0.0.1:%d/blob/5?sig=x" % self.server.server_port)
                self.end_headers()
            elif self.path.startswith("/blob/5"):
                self.send_response(200)
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)
            else:
                self.send_response(404)
                self.end_headers()

    srv = http.server.HTTPServer(("127.0.0.1", 0), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        base = "http://127.0.0.1:%d/api" % srv.server_port
        api = bm.Api(base, REPO, "fake-token-0123")
        got = api.download({"archive_download_url": "%s/repos/%s/actions/artifacts/5/zip" % (base, REPO)})
        assert got == payload
        assert seen.get("/api/repos/%s/actions/artifacts/5/zip" % REPO) == "Bearer fake-token-0123", seen
        assert seen.get("/blob/5") is None, "the token went to the redirect's address: %s" % seen
        try:
            api.download({"archive_download_url": "http://127.0.0.1:%d/elsewhere/5/zip" % srv.server_port})
        except bm.BenchError:
            pass
        else:
            raise AssertionError("an address off the API got the token")
    finally:
        srv.shutdown()


# ci/sims.sh in a fake tree: the real ci/ scripts, a sims.txt of trivial benches
SIMS_SH_TXT = """1|p1|60|echo PASS p1
2|p2|60|echo PASS p2
1|f1|60|echo FAIL f1
1|q1|60|echo PASS q1
1|r1|60|cat designs/y.v && echo PASS r1
1|w1|60|echo PASS w1
"""


def sims_tree(td, sims_sh=None):
    d = os.path.join(td, "tree")
    os.makedirs(os.path.join(d, "ci"))
    for f in ("sims.sh", "lib.sh", "benches.py", "roms.py", "roms.txt"):
        shutil.copy2(os.path.join(HERE, f), os.path.join(d, "ci", f))
    if sims_sh is not None:
        with open(os.path.join(d, "ci", "sims.sh"), "w") as f:
            f.write(sims_sh)
    write(d, {"ci/sims.txt": SIMS_SH_TXT, "ci/sims.deps": "p1: ci/sims.txt\np2: designs/x.v\nf1: designs/x.v\nq1: designs/x.v\nr1: designs/x.v\n",
              "designs/x.v": "x\n", "designs/y.v": "y\n"})
    git(d, "init", "-q")
    git(d, "add", "-A")
    git(d, "commit", "-q", "-m", "t")
    return d


def run_sims(d, td, names, tag, extra=(), env_add=None):
    lst, passed = os.path.join(td, tag + ".list"), os.path.join(td, tag + ".passed")
    with open(lst, "w") as f:
        f.write("".join(n + "\n" for n in names))
    env = dict(ENV, CI_HANDOFF=os.path.join(td, tag + ".handoff"), CI_SIM_LOGS=os.path.join(td, tag + ".logs"), ROMS_STORE="", CI_SIMS_JOBS="2")
    for k in ("CI_DATA_ROOT", "CI", "GITHUB_ACTIONS", "GITEA_ACTIONS"):
        env.pop(k, None)
    env.update(env_add or {})
    r = subprocess.run(["bash", os.path.join(d, "ci", "sims.sh"), "--only", lst, "--passed", passed] + list(extra), capture_output=True,
                       text=True, env=env, timeout=300)
    got = open(passed).read().split() if os.path.exists(passed) else None
    return r, got


def case_10_sims_only(sims_src, td):
    d = sims_tree(td, sims_src)
    r, got = run_sims(d, td, ["p1", "p2"], "a")
    out = r.stdout + r.stderr
    assert r.returncode == 0, out
    assert "--- done p1: PASS" in out and "--- done p2: PASS" in out, out
    assert "--- start f1" not in out and "--- start q1" not in out, out
    assert sorted(got or []) == ["p1", "p2"], got
    r, got = run_sims(d, td, ["p1", "f1"], "b")
    out = r.stdout + r.stderr
    assert r.returncode == 1 and "FAILED: f1" in out and got == ["p1"], (r.returncode, got, out[-400:])
    r, got = run_sims(d, td, [], "c")
    out = r.stdout + r.stderr
    assert r.returncode == 0 and "no bench to run" in out and "--- start" not in out and got == [], (r.returncode, got, out[-400:])
    r, got = run_sims(d, td, ["nosuch"], "d")
    assert r.returncode == 2, (r.returncode, r.stdout, r.stderr)
    # in its copy a bench sees only its declared files: r1 reads designs/y.v, which its line lacks; w1 has no line at all
    r, got = run_sims(d, td, ["p1", "r1", "w1"], "e")
    out = r.stdout + r.stderr
    assert r.returncode == 1 and "FAILED: r1 w1" in out and got == ["p1"], (r.returncode, got, out[-600:])
    # --whole-tree: refused under CI; on a desk it runs in the checkout and records nothing as passed
    r, got = run_sims(d, td, ["r1"], "f", ["--whole-tree"], {"CI": "true"})
    assert r.returncode == 2 and "not under CI" in r.stderr, (r.returncode, r.stderr)
    r, got = run_sims(d, td, ["r1"], "g", ["--whole-tree"])
    assert r.returncode == 0 and got == [], (r.returncode, got, (r.stdout + r.stderr)[-400:])


# --- the plants: (case, [(old, new), ...]) - each must make its case fail --------------------------------------------------------------

PLANTS = [
    ("1", case_1_outside_m, [("    return any(changed.get(p, True) for p in paths if p)\n", "    return True\n")]),
    ("2", case_2_not_proven_runs, [("    run = [n for n in m if n not in proven]\n", "    run = [n for n in m if n in proven]\n")]),
    ("3", case_3_proven_skipped, [("    run = [n for n in m if n not in proven]\n", "    run = list(m)\n")]),
    ("4", case_4_key_changed_runs, [('        if old is not None and old["key"] == benches[n]["key"]:\n', "        if old is not None:\n")]),
    ("4b", case_4_key_changed_runs, [('    text = "files %s\\nline %s\\nepoch %s\\nimage %s\\n" % (hashlib.sha256(files.encode()).hexdigest(), line, epoch, image)\n',
                                      '    text = "files %s\\n" % files\n')]),
    ("5", case_5_no_green_run, [('        if run.get("conclusion") != "success" or str(run.get("id")) == str(run_id):\n',
                                 '        if str(run.get("id")) == str(run_id):\n')]),
    ("5b", case_5_no_green_run, [("        if not any(SIMS_JOB.search(", "        if False and any(SIMS_JOB.search(")]),
    ("6", case_6_artifact_missing, [('        return None, "run %d has no artifact %s (expired, or made before U28): no bench is proven" % (rid, ARTIFACT)\n',
                                     '        return None, None\n')]),
    ("6b", case_6_artifact_missing, [('        if rec.get("run") != rid or rec.get("sha") != run.get("head_sha"):\n', "        if False:\n")]),
    ("7", case_7_no_deps_line, [('        return None, "%s has no ci/sims.deps line" % name\n', '        return ["designs"], None\n')]),
    ("7b", case_7_no_deps_line, [('            return None, "%s: \'%s\' of its ci/sims.deps line matches no tracked file" % (name, sp)\n',
                                  "            continue\n")]),
    ("7c", case_7_no_deps_line, [("        if fault:\n            faults.append(fault)\n", "        if False:\n            faults.append(fault)\n")]),
    ("12", case_12_comments, [("    kind = kind_of(path)\n    if kind is None:\n        return data\n", "    return data\n")]),
    ("13", case_13_normaliser, [("    kind = kind_of(path)\n    if kind is None:\n        return data\n", "    return data\n")]),
    ("13b", case_13_normaliser, [("        if ch == '\"':", "        if False:")]),
    ("13c", case_13_normaliser, [("            elif ch in \"'\\\"\":", "            elif False:")]),
    ("13d", case_13_normaliser, [("                if m:\n                    pending.append", "                if False:\n                    pending.append")]),
    ("13e", case_13_normaliser, [("        if in_comment or (s.startswith(\"#\") and not cont):", "        if in_comment or s.startswith(\"#\"):")]),
    ("8", case_8_fork, [('        if run.get("head_branch") != ref or run.get("event") not in ("push", "workflow_dispatch"):\n',
                         '        if run.get("head_branch") != ref:\n'),
                        ('        if (run.get("head_repository") or {}).get("full_name") != repo or (run.get("repository") or {}).get("full_name", repo) != repo:\n',
                         "        if False:\n")]),
    ("8b", case_8_fork, [('    if event == "pull_request":\n', '    if event == "never":\n')]),
    ("9", case_9_end_to_end, [("        out[n] = dict(p)\n", "        pass\n")]),
    ("9b", case_9_end_to_end, [("        if n not in sel[\"run\"]:\n", "        if False:\n")]),
    ("11", case_11_download, [('            r = self._open(e.headers["Location"], auth=False)\n', '            r = self._open(e.headers["Location"])\n')]),
    ("11b", case_11_download, [('        if not url.startswith(self.base + "/"):\n', "        if False:\n")]),
]
SIMS_PLANTS = [
    ("10", [('    [[ "$only_list" == *" $name "* ]] || continue\n', "    :\n")]),
    ("10b", [('    [ -z "$passed_out" ] || : > "$passed_out"\n    exit 0\n', "    exit 1\n")]),
    ("10c", [('    PASS*) [ -n "$whole" ] || passed+=("$name") ;;\n', "    PASS*) ;;\n")]),
    ("10e", [('  if [ -z "$whole" ]; then\n    if ! sb=', '  if false; then\n    if ! sb=')]),
    ("10f", [('if [ -n "$whole" ] && { [ "${CI:-}" = true ]', 'if false && { [ "${CI:-}" = true ]')]),
    ("10d", [('    [[ " ${names[*]:-} " == *" $n "* ]] || { echo "--only: $n is no bench of ci/sims.txt" >&2; exit 2; }\n', "    :\n")]),
]


def planted(src, edits, label):
    for old, new in edits:
        if src.count(old) != 1:
            raise SystemExit("plant %s: %r occurs %d times in the code" % (label, old[:70], src.count(old)))
        src = src.replace(old, new)
    return src


def outcome(fn, *args):
    try:
        fn(*args)
        return None
    except Exception as e:  # a planted fault may fail an assertion or break the code's path: either way the case caught it
        return "%s: %s" % (type(e).__name__, str(e)[:300])


def main():
    src = open(os.path.join(HERE, "benches.py")).read()
    sims_src = open(os.path.join(HERE, "sims.sh")).read()
    cases = [case_1_outside_m, case_2_not_proven_runs, case_3_proven_skipped, case_4_key_changed_runs, case_5_no_green_run,
             case_6_artifact_missing, case_7_no_deps_line, case_8_fork, case_9_end_to_end, case_11_download, case_12_comments,
             case_13_normaliser]
    fails, n = [], 0
    with tempfile.TemporaryDirectory() as top:
        real = load(src, top, "real")
        for c in cases:
            with tempfile.TemporaryDirectory(dir=top) as td:
                bad = outcome(c, real, td)
            n += 1
            print("%s %s" % ("ok  " if bad is None else "FAIL", c.__name__))
            if bad:
                fails.append("%s: %s" % (c.__name__, bad))
        with tempfile.TemporaryDirectory(dir=top) as td:
            bad = outcome(case_10_sims_only, None, td)
        n += 1
        print("%s case_10_sims_only" % ("ok  " if bad is None else "FAIL"))
        if bad:
            fails.append("case_10_sims_only: %s" % bad)
        for label, case, edits in PLANTS:
            with tempfile.TemporaryDirectory(dir=top) as td:
                mod = load(planted(src, edits, label), td, "plant" + label)
                caught = outcome(case, mod, td)
            n += 1
            print("%s control %s (%s with a planted fault)" % ("ok  " if caught else "FAIL", label, case.__name__))
            if not caught:
                fails.append("control %s: %s passed with the planted fault" % (label, case.__name__))
        for label, edits in SIMS_PLANTS:
            with tempfile.TemporaryDirectory(dir=top) as td:
                caught = outcome(case_10_sims_only, planted(sims_src, edits, label), td)
            n += 1
            print("%s control %s (case_10_sims_only with a planted fault)" % ("ok  " if caught else "FAIL", label))
            if not caught:
                fails.append("control %s: case_10_sims_only passed with the planted fault" % label)
    for f in fails:
        print("FAIL", f)
    print("bench selection: %d checks, %s" % (n, "%d failed" % len(fails) if fails else "all ok"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
