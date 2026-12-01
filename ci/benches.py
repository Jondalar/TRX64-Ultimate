#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""U28 (docs/specs/U28-dispatcher-selects-benches.md): which benches of ci/sims.txt a run runs. The dispatcher decides (ci/dispatch.py calls
select() and writes the answer into plan.json); the sims job runs exactly that list (ci/sims.sh --only) and nothing is skipped from a cache.

  inputs  of a bench: the files of its ci/sims.deps line, its line of ci/sims.txt, KEY_EPOCH of ci/sims.sh and the image of the sims job of
          .github/workflows/matrix.yml (the simulators). A file counts by its content without comments and blank lines (normalise(): Verilog,
          C/C++, VHDL, Python, shell, Tcl, the '#' formats of ci/; any other file byte for byte): an edit of comments only is no change. The
          key: 16 hex digits over all of them.
          A bench without a ci/sims.deps line (or with a wrong one: a macro that is not defined, a path that matches no tracked file) has no
          inputs: it is never selected, and `ci/benches.py check` (ci/lint.sh tree) fails naming it. Alex, 2026-12-01: a forgotten line is no
          reason to run a bench.
  base    a branch (push, dispatch, pull request): the merge-base of HEAD with origin/integration. A proving ref (integration, integ-*, release/*,
          a tag): the commit of its last green run. No base: every bench is in M.
  M       the benches whose inputs differ between the base and HEAD. A bench outside M does not run: integration proved it.
  proven  the benches of M that the last green run of this ref passed with the key they have now (its artifact sims-passed, by run id). The last
          green run: the newest run of pipeline.yml of this ref, a push or a dispatch of this repository, conclusion success, its sims job
          successful. A pull request takes none. No such run, its artifact missing or unreadable, the API not reachable: none, and the summary
          says why.
  run     M minus proven.

  ci/benches.py check [--root DIR]        every bench of ci/sims.txt has a ci/sims.deps line that resolves to tracked files, every line names a
                                          bench (exit 1 names the faults; ci/lint.sh tree)
  ci/benches.py specs NAME [--root DIR]   `declared` and the pathspecs of NAME's files, one per line; `none` and exit 1 when its line is
                                          missing or wrong (ci/sims.sh)
  ci/benches.py list --plan FILE          the names to run from the dispatcher's plan.json, one per line; what M and proven were, to stderr
  ci/benches.py passed --plan FILE --passed FILE --run ID --sha SHA --out FILE
                                          the artifact sims-passed of this run: the benches ci/sims.sh passed (--passed, one name per line) with
                                          their keys from the plan, and the proven ones carried (the next run's proof)
"""
import hashlib
import io
import json
import tokenize
import os
import re
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
PROVING = re.compile(r"^(integration|integ-.+|release/.+)$")
INTEGRATION = "origin/integration"
WORKFLOW = "pipeline.yml"
ARTIFACT = "sims-passed"
ARTIFACT_FILE = "sims-passed.json"
SIMS_JOB = re.compile(r"(^|/ )2 Sims \(")
HEX16 = re.compile(r"^[0-9a-f]{16}$")
SHA40 = re.compile(r"^[0-9a-f]{40}$")
EPOCH = re.compile(r"^KEY_EPOCH=([0-9]+)\s*$", re.M)
MAX_ARTIFACT = 1 << 20
RUN_PAGES = 3


class BenchError(Exception):
    pass


class Git:
    def __init__(self, root):
        self.root = root

    def run(self, *args):
        return subprocess.run(["git", "-C", self.root] + list(args), capture_output=True, text=True)

    def out(self, *args):
        r = self.run(*args)
        if r.returncode != 0:
            raise BenchError("git %s: %s" % (" ".join(args[:3]), r.stderr.strip()[-300:]))
        return r.stdout

    def show(self, rev, path):
        r = self.run("show", "%s:%s" % (rev, path))
        return r.stdout if r.returncode == 0 else None

    def is_commit(self, rev):
        return bool(rev) and self.run("cat-file", "-e", rev + "^{commit}").returncode == 0


def read(path):
    with open(path) as f:
        return f.read()


def parse_sims_txt(text):
    """name -> (tier, the whole line), in the file's order."""
    out = {}
    for line in (text or "").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split("|", 3)
        if len(f) == 4:
            out[f[1]] = (f[0], line)
    return out


def parse_deps(text):
    """(entries, error): entries maps a bench or a macro (@name) to its tokens, a continuation line (indented) going on with the one before."""
    entries, cur, err = {}, None, None
    for n, line in enumerate((text or "").splitlines(), 1):
        if re.match(r"^[ \t]*(#|$)", line):
            continue
        if line[0] in " \t":
            if cur is None:
                err = err or "line %d: a continuation without an entry" % n
                continue
            entries[cur] += line.split()
            continue
        m = re.match(r"^(@[A-Za-z0-9_-]+)\s*=(.*)$", line) or re.match(r"^([A-Za-z0-9_.-]+):(.*)$", line)
        if not m:
            err = err or "line %d: neither 'bench: spec ...' nor '@macro = spec ...'" % n
            cur = None
            continue
        cur = m.group(1)
        entries[cur] = m.group(2).split()
    return entries, err


def resolve(entries, name):
    """The pathspecs of entry <name>, macros replaced (BenchError on a macro that is not defined, or one that names itself)."""
    def expand(tokens, seen):
        out = []
        for t in tokens:
            if not t.startswith("@"):
                out.append(t)
            elif t not in entries:
                raise BenchError("macro %s is not defined" % t)
            elif t in seen:
                raise BenchError("macro %s names itself" % t)
            else:
                out += expand(entries[t], seen | {t})
        return out
    return expand(entries[name], frozenset())


def specs_of(git, entries, deps_err, name, matched=None):
    """(specs, fault): the pathspecs of the bench's files, or None and why its ci/sims.deps line is missing or wrong (never a fallback)."""
    if deps_err:
        return None, "ci/sims.deps is wrong (%s)" % deps_err
    if name not in entries:
        return None, "%s has no ci/sims.deps line" % name
    try:
        specs = resolve(entries, name)
    except BenchError as e:
        return None, "ci/sims.deps is wrong for %s: %s" % (name, e)
    if not specs:
        return None, "%s: its ci/sims.deps line names no file" % name
    matched = {} if matched is None else matched
    for sp in specs:
        if sp.startswith(":(exclude)"):
            continue
        if sp not in matched:
            matched[sp] = bool(git.out("ls-files", "--", sp).strip())
        if not matched[sp]:
            return None, "%s: '%s' of its ci/sims.deps line matches no tracked file" % (name, sp)
    return specs, None


def epoch_of(text):
    m = EPOCH.search(text or "")
    return int(m.group(1)) if m else None


def sims_image(text):
    """The image of job `sims` of matrix.yml (its simulators), read from the text: the job's block, its first `image:`."""
    lines = (text or "").splitlines()
    for i, line in enumerate(lines):
        if line.rstrip() == "  sims:":
            for nxt in lines[i + 1:]:
                if re.match(r"^  \S", nxt):
                    break
                m = re.match(r"^\s+image:\s*(\S+)\s*$", nxt)
                if m:
                    return m.group(1)
            return None
    return None


# --- comments are no change (Alex, 2026-12-01) -------------------------------------------------------------------------------------------
# normalise(path, data): the content that counts. Comments, blank lines and the whitespace around and between tokens go; strings, heredocs and
# anything a lexer here cannot place stay as they are. Lines are kept apart (a re-wrapped line counts as a change). A type not listed here counts
# byte for byte.

HASH_FORMATS = ("ci/roms.txt", "ci/sims.txt", "ci/sims.deps")      # their readers skip '#' lines and blank lines (ci/roms.py, this file)
TYPES = {".v": "verilog", ".vh": "verilog", ".sv": "verilog", ".svh": "verilog", ".vhd": "vhdl", ".vhdl": "vhdl",
         ".c": "c", ".h": "c", ".cc": "c", ".cpp": "c", ".hpp": "c", ".py": "python", ".sh": "shell", ".tcl": "tcl", ".xdc": "tcl"}


def kind_of(path):
    if path in HASH_FORMATS:
        return "hashlines"
    return TYPES.get(os.path.splitext(path)[1].lower())


def _lines(chunks):
    """Joined chunks (whitespace runs already one space) to the non-empty lines, each stripped."""
    out = []
    for ln in "".join(chunks).split("\n"):
        ln = ln.strip()
        if ln:
            out.append(ln)
    return "\n".join(out)


def _c_like(t, lang):
    """Verilog/SystemVerilog, VHDL and C/C++: their comments out, strings, character literals and escaped identifiers kept."""
    out, i, n = [], 0, len(t)
    while i < n:
        ch = t[i]
        two = t[i:i + 2]
        if ch == '"':                                        # a string: to its end, escapes as the language has them
            j = i + 1
            while j < n:
                if lang != "vhdl" and t[j] == "\\":
                    j += 2
                    continue
                if t[j] == '"':
                    if lang == "vhdl" and t[j + 1:j + 2] == '"':
                        j += 2
                        continue
                    break
                if t[j] == "\n" and lang == "vhdl":
                    break
                j += 1
            out.append(t[i:j + 1])
            i = j + 1
        elif (lang != "vhdl" and two == "//") or (lang == "vhdl" and two == "--"):
            j = t.find("\n", i)
            i = n if j < 0 else j
        elif two == "/*":
            j = t.find("*/", i + 2)
            body = t[i:] if j < 0 else t[i:j + 2]
            out.append(" " + "\n" * body.count("\n"))
            i = n if j < 0 else j + 2
        elif ch == "\\" and lang in ("verilog", "vhdl"):     # an escaped (Verilog) or extended (VHDL) identifier
            if lang == "verilog":
                m = re.compile(r"\\\S*").match(t, i)
            else:
                m = re.compile(r"\\(?:[^\\\n]|\\\\)*\\?").match(t, i)
            out.append(m.group(0))
            i = m.end()
        elif ch == "'" and lang == "c":
            m = re.compile(r"'(?:\\.|[^'\\\n])*'?").match(t, i)
            out.append(m.group(0))
            i = m.end()
        elif ch == "'" and lang == "vhdl" and t[i + 2:i + 3] == "'" and not (out and re.search(r"[\w)\]]$", out[-1] or "")):
            out.append(t[i:i + 3])                           # a character literal (after a name or ')' it is an attribute's tick)
            i += 3
        elif ch in " \t\r\f\v":
            j = i
            while j < n and t[j] in " \t\r\f\v":
                j += 1
            out.append(" ")
            i = j
        else:
            m = re.compile(r"[^\"'/\\\-\s]+|.", re.S).match(t, i)
            out.append(m.group(0))
            i = m.end()
    return _lines(out)


def _python(data):
    toks = []
    if data.startswith(b"#!"):
        toks.append(data.split(b"\n", 1)[0].decode("latin-1"))
    for tok in tokenize.tokenize(io.BytesIO(data).readline):
        if tok.type in (tokenize.COMMENT, tokenize.NL):
            continue
        toks.append("%d %s" % (tok.type, "" if tok.type == tokenize.INDENT else tok.string))
    return "\n".join(toks)


HEREDOC = re.compile(r"<<(-?)\s*(['\"]?)([A-Za-z_][A-Za-z0-9_]*)\2")


def _shell(t):
    """Shell: '#' at the start of a word outside quotes begins a comment; heredoc bodies and quoted text stay as they are."""
    out, lines, quote, pending, body = [], t.split("\n"), None, [], None
    for idx, line in enumerate(lines):
        if body is not None:                                 # inside a heredoc: verbatim to its delimiter
            out.append(line)
            if (line.lstrip("\t") if body[1] else line) == body[0]:
                body = pending.pop(0) if pending else None
            continue
        if idx == 0 and line.startswith("#!"):
            out.append(line)
            continue
        started_in_quote, buf, i = quote is not None, [], 0
        while i < len(line):
            ch = line[i]
            if quote == "'":
                j = line.find("'", i)
                buf.append(line[i:] if j < 0 else line[i:j + 1])
                i, quote = (len(line), quote) if j < 0 else (j + 1, None)
            elif quote == '"':
                j = i
                while j < len(line) and line[j] != '"':
                    j += 2 if line[j] == "\\" else 1
                buf.append(line[i:j + 1])
                i, quote = (len(line), quote) if j >= len(line) else (j + 1, None)
            elif ch in "'\"":
                quote = ch
                buf.append(ch)
                i += 1
            elif ch == "\\":
                buf.append(line[i:i + 2])
                i += 2
            elif ch == "#" and (i == 0 or line[i - 1] in " \t;&|()"):
                break
            elif ch in " \t":
                while i < len(line) and line[i] in " \t":
                    i += 1
                buf.append(" ")
            else:
                m = HEREDOC.match(line, i) if line.startswith("<<", i) and not line.startswith("<<<", i) else None
                if m:
                    pending.append((m.group(3), m.group(1) == "-"))
                    buf.append(m.group(0))
                    i = m.end()
                else:
                    buf.append(ch)
                    i += 1
        text = "".join(buf)
        if not started_in_quote:
            text = text.lstrip()
        if quote is None:
            text = text.rstrip()
        if text or quote is not None or started_in_quote:
            out.append(text)
        if quote is None and pending and body is None:
            body = pending.pop(0)
    return "\n".join(out)


def _tcl(t):
    """Tcl (and XDC): a line whose first non-blank is '#' is a comment (a script body in braces too), unless the line before continues into
    it with a backslash; a comment that ends in a backslash goes on into the next line."""
    out, cont, in_comment = [], False, False
    for line in t.split("\n"):
        s = line.strip()
        odd = (len(line) - len(line.rstrip("\\"))) % 2 == 1
        if in_comment or (s.startswith("#") and not cont):
            in_comment, cont = odd, False
            continue
        if s:
            out.append(s)
        cont = odd
    return "\n".join(out)


def _hashlines(t):
    return "\n".join(ln.rstrip() for ln in t.split("\n") if ln.strip() and not ln.lstrip().startswith("#"))


def normalise(path, data):
    kind = kind_of(path)
    if kind is None:
        return data
    try:
        if kind == "python":
            return _python(data).encode("latin-1", "replace")
        t = data.decode("latin-1")
        if kind == "shell":
            return _shell(t).encode("latin-1")
        if kind == "tcl":
            return _tcl(t).encode("latin-1")
        if kind == "hashlines":
            return _hashlines(t).encode("latin-1")
        return _c_like(t, kind).encode("latin-1")
    except (tokenize.TokenError, SyntaxError, UnicodeDecodeError, IndentationError):
        return data                                          # a file its lexer cannot read counts byte for byte


class Blobs:
    """Normalised digests of blobs, read with one `git cat-file --batch` per request."""

    def __init__(self, git):
        self.git, self.cache = git, {}

    def digests(self, items):
        """items: (path, object id) pairs; returns {(path, oid): digest of the normalised content}."""
        want = sorted({(kind_of(p), oid) for p, oid in items if (kind_of(p), oid) not in self.cache}, key=lambda x: x[1])
        if want:
            oids = sorted({oid for _, oid in want})
            r = subprocess.run(["git", "-C", self.git.root, "cat-file", "--batch"], input="".join(o + "\n" for o in oids).encode(),
                               capture_output=True)
            if r.returncode != 0:
                raise BenchError("git cat-file --batch: %s" % r.stderr.decode(errors="replace")[-300:])
            data, pos, blobs = r.stdout, 0, {}
            for oid in oids:
                end = data.index(b"\n", pos)
                head = data[pos:end].split()
                if len(head) != 3:
                    raise BenchError("git cat-file: %s" % data[pos:end][:80])
                size = int(head[2])
                blobs[oid] = data[end + 1:end + 1 + size]
                pos = end + 1 + size + 1
            sample = {}
            for p, oid in items:
                sample.setdefault((kind_of(p), oid), p)
            for k, oid in want:
                self.cache[(k, oid)] = hashlib.sha256(normalise(sample[(k, oid)], blobs[oid])).hexdigest()
        return {(p, oid): self.cache[(kind_of(p), oid)] for p, oid in items}


ZERO = re.compile(r"^0+$")


def bench_key(git, blobs, specs, line, epoch, image):
    ents = []
    for ln in git.out("ls-files", "-s", "--", *specs).splitlines():
        meta, path = ln.split("\t", 1)
        mode, oid = meta.split()[:2]
        ents.append((mode, oid, path))
    dig = blobs.digests([(p, oid) for mode, oid, p in ents if mode != "160000"])
    files = "".join("%s %s %s\n" % (p, mode, oid if mode == "160000" else dig[(p, oid)]) for mode, oid, p in ents)
    text = "files %s\nline %s\nepoch %s\nimage %s\n" % (hashlib.sha256(files.encode()).hexdigest(), line, epoch, image)
    return hashlib.sha256(text.encode()).hexdigest()[:16]


def head_inputs(git, root, blobs):
    """The benches of HEAD: name -> {tier, line, specs, fault, key}."""
    txt = parse_sims_txt(read(os.path.join(root, "ci", "sims.txt")))
    entries, deps_err = parse_deps(read(os.path.join(root, "ci", "sims.deps")))
    epoch = epoch_of(read(os.path.join(root, "ci", "sims.sh")))
    if epoch is None:
        raise BenchError("ci/sims.sh has no KEY_EPOCH=<number> line")
    image = sims_image(read(os.path.join(root, ".github", "workflows", "matrix.yml")))
    if image is None:
        raise BenchError(".github/workflows/matrix.yml: no image in job sims")
    benches, matched = {}, {}
    for name, (tier, line) in txt.items():
        specs, fault = specs_of(git, entries, deps_err, name, matched)
        benches[name] = {"tier": int(tier) if tier.isdigit() else tier, "line": line, "specs": specs, "fault": fault,
                         "key": bench_key(git, blobs, specs, line, epoch, image) if specs else None}
    return benches, epoch, image


def really_changed(git, blobs, base):
    """The paths whose content differs between base and HEAD once comments are out: {path: True | False} for every path git sees changed."""
    raw = git.out("diff", "--raw", "--no-renames", "--no-abbrev", "-z", base, "HEAD").split("\0")
    ents, i = [], 0
    while i + 1 < len(raw) and raw[i].startswith(":"):
        m = raw[i][1:].split()
        ents.append((m[0], m[1], m[2], m[3], raw[i + 1]))
        i += 2
    items = [(p, o) for mo, mn, o, n, p in ents for o in (o, n) if not ZERO.match(o) and "160000" not in (mo, mn)]
    dig = blobs.digests(items)
    out = {}
    for mo, mn, o, n, p in ents:
        if ZERO.match(o) or ZERO.match(n) or mo != mn or "160000" in (mo, mn):
            out[p] = True
        else:
            out[p] = dig[(p, o)] != dig[(p, n)]
    return out


def in_m(git, base, bench, base_txt, same_runner, changed):
    """Whether the bench's inputs differ between base and HEAD (its files compared without comments)."""
    if not same_runner or base_txt.get(bench["name"], (None, None))[1] != bench["line"]:
        return True
    paths = git.out("diff", "--name-only", "--no-renames", "-z", base, "HEAD", "--", *bench["specs"]).split("\0")
    return any(changed.get(p, True) for p in paths if p)


def check(root):
    """The faults of ci/sims.deps against ci/sims.txt (ci/lint.sh tree)."""
    git = Git(root)
    txt = parse_sims_txt(read(os.path.join(root, "ci", "sims.txt")))
    entries, deps_err = parse_deps(read(os.path.join(root, "ci", "sims.deps")))
    faults, matched = [], {}
    if deps_err:
        return ["ci/sims.deps is wrong (%s)" % deps_err]
    for name in txt:
        fault = specs_of(git, entries, None, name, matched)[1]
        if fault:
            faults.append(fault)
    faults += ["ci/sims.deps has a line for %s, which ci/sims.txt does not list" % e for e in entries if not e.startswith("@") and e not in txt]
    return faults


# --- the last green run and its artifact -------------------------------------------------------------------------------------------------

class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


class Api:
    """The few reads of GitHub's REST API the selection needs (GITHUB_TOKEN with actions: read)."""

    def __init__(self, base, repo, token, workflow=WORKFLOW):
        self.base, self.repo, self.token, self.workflow = base.rstrip("/"), repo, token, workflow
        self.opener = urllib.request.build_opener(_NoRedirect)

    def _open(self, url, auth=True):
        hdr = {"Accept": "application/vnd.github+json", "User-Agent": "trx64-benches", "X-GitHub-Api-Version": "2022-11-28"}
        if auth and self.token:
            hdr["Authorization"] = "Bearer " + self.token
        return self.opener.open(urllib.request.Request(url, headers=hdr), timeout=60)

    def _json(self, path, **query):
        url = "%s/repos/%s/%s?%s" % (self.base, self.repo, path, urllib.parse.urlencode(query))
        with self._open(url) as r:
            return json.load(r)

    def runs(self, ref):
        """The successful runs of the workflow whose head branch is <ref>, newest first (the server's branch filter: forks' too)."""
        for page in range(1, RUN_PAGES + 1):
            got = self._json("actions/workflows/%s/runs" % self.workflow, branch=ref, status="success", per_page=50,
                             page=page).get("workflow_runs") or []
            yield from got
            if len(got) < 50:
                return

    def jobs(self, run_id):
        return self._json("actions/runs/%d/jobs" % run_id, filter="latest", per_page=100).get("jobs") or []

    def artifacts(self, run_id):
        return self._json("actions/runs/%d/artifacts" % run_id, name=ARTIFACT, per_page=100).get("artifacts") or []

    def download(self, art):
        """The artifact's zip. The token goes only to the API; its answer is a redirect to a signed address, fetched without it."""
        url = str(art.get("archive_download_url") or "")
        if not url.startswith(self.base + "/"):
            raise BenchError("the artifact's address is not on the API (%s)" % url[:80])
        try:
            r = self._open(url)
        except urllib.error.HTTPError as e:
            if e.code not in (301, 302, 303, 307, 308) or not e.headers.get("Location"):
                raise
            r = self._open(e.headers["Location"], auth=False)
        with r:
            data = r.read(MAX_ARTIFACT + 1)
        if len(data) > MAX_ARTIFACT:
            raise BenchError("the artifact is larger than %d bytes" % MAX_ARTIFACT)
        return data


def last_green_run(api, repo, ref, run_id):
    """The newest run of <ref> that counts as green with benches, or None. Only this repository's push and dispatch runs: a fork's pull
    request runs with its own branch name as head branch, so the name alone could point at a fork's run and its forged artifact."""
    for run in api.runs(ref):
        if run.get("head_branch") != ref or run.get("event") not in ("push", "workflow_dispatch"):
            continue
        if (run.get("head_repository") or {}).get("full_name") != repo or (run.get("repository") or {}).get("full_name", repo) != repo:
            continue
        if run.get("conclusion") != "success" or str(run.get("id")) == str(run_id):
            continue
        if not any(SIMS_JOB.search(str(j.get("name", ""))) and j.get("conclusion") == "success" for j in api.jobs(run["id"])):
            continue
        return run
    return None


def read_passed(api, run):
    """(the run's sims-passed record, None) or (None, why not)."""
    rid = run["id"]
    arts = [a for a in api.artifacts(rid) if a.get("name") == ARTIFACT and not a.get("expired")]
    if not arts:
        return None, "run %d has no artifact %s (expired, or made before U28): no bench is proven" % (rid, ARTIFACT)
    try:
        data = api.download(arts[0])
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            rec = json.loads(z.read(ARTIFACT_FILE).decode())
        if not isinstance(rec, dict) or rec.get("version") != 1:
            raise BenchError("not version 1")
        if rec.get("run") != rid or rec.get("sha") != run.get("head_sha"):
            raise BenchError("it names run %s at %s, not run %d at %s" % (rec.get("run"), str(rec.get("sha"))[:12], rid,
                                                                           str(run.get("head_sha"))[:12]))
        benches = rec.get("benches")
        if not isinstance(benches, dict):
            raise BenchError("no benches")
        for name, b in benches.items():
            if not isinstance(b, dict) or not HEX16.match(str(b.get("key"))) or not isinstance(b.get("run"), int) \
                    or not SHA40.match(str(b.get("sha"))):
                raise BenchError("bench %s: no key, run and commit" % name)
        return rec, None
    except (BenchError, KeyError, ValueError, zipfile.BadZipFile, urllib.error.URLError, OSError) as e:
        return None, "the artifact %s of run %d is unreadable (%s): no bench is proven" % (ARTIFACT, rid, e)


# --- the selection -----------------------------------------------------------------------------------------------------------------------

def select(root, ref, ref_type="branch", event="push", repo="", run_id="", api=None, integration=INTEGRATION):
    """The dispatcher's answer for HEAD of the checkout at <root> (plan.json's `benches`)."""
    git = Git(root)
    sha = git.out("rev-parse", "HEAD").strip()
    blobs = Blobs(git)
    benches, epoch, image = head_inputs(git, root, blobs)
    notes = ["not selectable: %s (ci/lint.sh tree fails)" % b["fault"] for b in benches.values() if b["fault"]]
    ok = [n for n, b in benches.items() if not b["fault"]]
    proving = ref_type == "tag" or bool(PROVING.match(ref))

    last, rec, last_note = None, None, None
    if event == "pull_request":
        last_note = "a pull request takes no proven benches (its own runs could hand any artifact): every bench of M runs"
    elif api is None:
        last_note = "no API token: no last green run looked up, every bench of M runs"
    else:
        try:
            last = last_green_run(api, repo, ref, run_id)
            if last is None:
                last_note = "no run of %s on %s is green with its sims job run: every bench of M runs" % (ref, WORKFLOW)
            else:
                rec, last_note = read_passed(api, last)
        except (BenchError, urllib.error.URLError, OSError, ValueError) as e:
            last, last_note = None, "the API could not be read (%s): every bench of M runs" % e

    if proving:
        base = last.get("head_sha") if last else None
        rule = "the commit of the last green run of %s" % ref
        if base and not git.is_commit(base):
            notes.append("the last green run's commit %s is not in the checkout: no base" % base[:12])
            base = None
    else:
        r = git.run("merge-base", "HEAD", integration)
        base = r.stdout.strip() if r.returncode == 0 else None
        rule = "the merge-base of HEAD with %s" % integration
        if not base:
            notes.append("no merge-base of HEAD with %s: no base" % integration)

    if base is None:
        m = list(ok)
    else:
        base_txt = parse_sims_txt(git.show(base, "ci/sims.txt"))
        same_runner = epoch_of(git.show(base, "ci/sims.sh")) == epoch and \
            sims_image(git.show(base, ".github/workflows/matrix.yml")) == image
        changed = really_changed(git, blobs, base)
        m = [n for n in ok if in_m(git, base, dict(benches[n], name=n), base_txt, same_runner, changed)]

    passed = (rec or {}).get("benches") or {}
    proven = {}
    for n in m:
        old = passed.get(n)
        if old is not None and old["key"] == benches[n]["key"]:
            proven[n] = {"key": old["key"], "run": old["run"], "sha": old["sha"]}
    run = [n for n in m if n not in proven]
    return {"demanded": True, "sha": sha, "ref": ref, "event": event,
            "base": {"commit": base, "rule": rule},
            "last_green": {"run": last.get("id") if last else None, "sha": last.get("head_sha") if last else None,
                           "used": rec is not None, "note": last_note},
            "epoch": epoch, "image": image,
            "benches": {n: {"tier": b["tier"], "key": b["key"]} for n, b in benches.items() if not b["fault"]},
            "m": m, "proven": proven, "run": run, "notes": notes}


def names(lst):
    return ", ".join(lst) if lst else "none"


def summary_lines(sel):
    if not sel.get("demanded"):
        return ["### Benches (U28: the dispatcher decides)", "", "Not demanded for this run (ci/select.sh sims-demand: 0): no bench runs."]
    lg = sel["last_green"]
    if lg["run"] is not None:
        used = "run %d (%s)%s" % (lg["run"], (lg["sha"] or "")[:12], "" if lg["used"] else ", its list not used")
    else:
        used = "none"
    lines = ["### Benches (U28: the dispatcher decides)", "",
             "- Base: %s (%s)" % ((sel["base"]["commit"] or "none")[:12], sel["base"]["rule"]),
             "- Last green run used: %s" % used]
    if lg["note"]:
        lines.append("- %s" % lg["note"])
    lines += ["- M, the benches whose inputs changed since the base (%d of %d): %s" % (len(sel["m"]), len(sel["benches"]), names(sel["m"])),
              "- Proven, passed in the last green run with the same key (%d): %s" % (len(sel["proven"]), names(sorted(sel["proven"]))),
              "- To run (%d): %s" % (len(sel["run"]), names(sel["run"]))]
    lines += ["- Note: %s" % n for n in sel["notes"]]
    return lines


def passed_record(sel, passed_names, run_id, sha):
    """The artifact sims-passed of this run: what passed here, and the proven benches carried with their (equal) keys."""
    if not sel.get("demanded"):
        raise BenchError("the plan demands no benches")
    if sel["sha"] != sha:
        raise BenchError("the plan is for %s, this run is %s" % (sel["sha"][:12], sha[:12]))
    out = {}
    for n, p in sel["proven"].items():
        if p["key"] != sel["benches"][n]["key"]:
            raise BenchError("proven %s has key %s, the bench %s" % (n, p["key"], sel["benches"][n]["key"]))
        out[n] = dict(p)
    for n in passed_names:
        if n not in sel["run"]:
            raise BenchError("ci/sims.sh passed %s, which the dispatcher did not list" % n)
        out[n] = {"key": sel["benches"][n]["key"], "run": int(run_id), "sha": sha}
    return {"version": 1, "run": int(run_id), "sha": sha, "epoch": sel["epoch"], "image": sel["image"],
            "benches": {n: out[n] for n in sel["benches"] if n in out}}


def plan_benches(path):
    try:
        sel = json.load(open(path)).get("benches")
    except (OSError, ValueError, AttributeError) as e:
        raise BenchError("%s is no plan.json (%s)" % (path, e))
    if not isinstance(sel, dict):
        raise BenchError("%s has no benches section (ci/dispatch.py before U28?)" % path)
    return sel


def main(argv):
    def opt(name):
        if name not in argv or argv.index(name) + 1 >= len(argv):
            raise BenchError("%s is missing" % name)
        return argv[argv.index(name) + 1]
    try:
        root = opt("--root") if "--root" in argv else os.path.dirname(HERE)
        if argv[:1] == ["check"]:
            faults = check(root)
            for f in faults:
                print("benches: %s" % f, file=sys.stderr)
            print("ci/sims.deps: %s" % ("%d faults" % len(faults) if faults else "every bench of ci/sims.txt has its line"))
            return 1 if faults else 0
        if argv[:1] == ["specs"] and len(argv) >= 2:
            entries, err = parse_deps(read(os.path.join(root, "ci", "sims.deps")))
            specs, fault = specs_of(Git(root), entries, err, argv[1])
            if fault:
                print("none")
                print("benches: %s" % fault, file=sys.stderr)
                return 1
            print("\n".join(["declared"] + specs))
            return 0
        if argv[:1] == ["list"]:
            sel = plan_benches(opt("--plan"))
            if not sel.get("demanded"):
                raise BenchError("the plan demands no benches")
            for ln in summary_lines(sel)[2:]:
                print(ln, file=sys.stderr)
            print("\n".join(sel["run"]))
            return 0
        if argv[:1] == ["passed"]:
            sel = plan_benches(opt("--plan"))
            got = [ln.strip() for ln in open(opt("--passed")) if ln.strip()]
            rec = passed_record(sel, got, opt("--run"), opt("--sha"))
            out = opt("--out")
            os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
            with open(out, "w") as f:
                json.dump(rec, f, indent=1, sort_keys=True)
            ran = [n for n in got]
            print("%s: %d benches proven for %s: passed here %s; carried from earlier runs %s" % (
                ARTIFACT, len(rec["benches"]), rec["sha"][:12], names(ran), names(sorted(sel["proven"]))))
            return 0
    except BenchError as e:
        print("benches: %s" % e, file=sys.stderr)
        return 1
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
