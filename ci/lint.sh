#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Stage `lint`: cheap checks that fail before a bench or Vivado runs, in trx64-sim-env (Gitea) or MultiCore's trx64u-sim image (GitHub).
# Every check runs; the stage fails if one did.
#
#   ci/lint.sh [GROUP]     no GROUP: every check (the Gitea stage); GROUP: the checks of one lane of the GitHub matrix
#                          (U20 B, MultiCore T239.5 D7): tree, bits:c64_basic, core:trx64u
#
# tree:
#  - shell: bash -n and shellcheck (errors only) over ci/, tools/, vivado/ and the benches
#  - python: byte-compile and ruff's syntax/undefined-name rules (E9, F63, F7, F82)
#  - the workflows: parse, every `needs:` names a job, every job's `uses:` a file of this tree or a workflow of another repository pinned by a
#    commit (U39; .gitea and .github); tools/check_workflows.py over .github
#    (pinned actions and images, no self-hosted runner, permissions, the pre-release job's guard, the jobs' outputs)
#  - ci/select.sh: its answers for the cases the workflows rely on
#  - cor_version of ci/lib.sh (U38): x.y.z on a v* tag that names VERSION, <x.y.z>-dev+<sha8> elsewhere, refused otherwise; VERSION is x.y.z
#  - ci/vivado.env against the Gitea bitstream stage (tools/check_vivado_env.py); ci/keys.sh against gateware_key of ci/lib.sh
#  - U31: ci/code_hash.py's self-test (ci/test_code_hash.py); one trx64u-build digest in the workflows and ci/ephemeral/codehash.sh (the Hetzner
#    builds take their code-hash libraries from that image, so their keys come from the libraries of the dispatcher's)
#  - the scripts that read and write the builds repository, against a fake API on 127.0.0.1 (ci/test_builds.py)
#  - ci/roms.py: its unit test (no network) and the pins of ci/roms.txt
#  - the public tree (tools/check_public_tree.py, U20 A8): its selftest, the tree, its unit tests (ci/private.txt against ci/roms.txt, the hook)
# bits:c64_basic:
#  - the RTL (designs/*/*.v): syntax only (yosys -defer), no elaboration; the VHDL and the benches are analysed by the benches of stage sims
#  - ci/sims.txt: every bench's script exists
# core:trx64u:
#  - software/trx64u (U18): the pinned SDK's reverse lint (rtl_check.py lint-src) on our libraries' sources and uci/; the SDK from SDK_FETCH
#    (fetch_sdk.sh: --release, the default, the release in sdk.pin's sdk_repository; --download, our Gitea registry, for a pin with sdk_package)
#  - c64_basic's TOML A against designs/c64_basic (the same SDK's rtl_check.py check)
#  - the monitor socket's handshake and gate (U24 T2, U46 P1, P1b): software/trx64u/tests/monsrv/run.sh, a host test against the same SDK's headers
#  - the device's methods of the monitor socket (U46 P2-P7): software/trx64u/tests/devrpc/run.sh, a host test against the same SDK's headers
#  - the bank order of a ring file's cartridge flash (U51): software/trx64u/tests/ringfile/run.sh, a host test
#  - trex_crt's DUMP and FLASH against models of cartridges (issue #75): software/trx64u/tests/trexcart/run.sh, a host test against the same SDK's headers
#  - the Timewarp still's place (U47 part 3): software/trx64u/tests/twgeom/check.py, ring/twgeom.h against hdmi_modes.vh's modes and scales (the
#    still's rectangle is the live picture's, every row and scale), and its selftest
set -uo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
cd "$ROOT"

# hand-over directories of runs that never reached their end (failed stages)
[ ! -d /cache/runs ] || find /cache/runs -mindepth 1 -maxdepth 1 -mtime +2 -exec rm -rf {} + || true

group="${1:-}"
case "$group" in ''|tree|bits:c64_basic|core:trx64u) ;; *) echo "ci/lint.sh: no group $group (tree, bits:c64_basic, core:trx64u)" >&2; exit 2 ;; esac
fails=()
# group_has <group>: true when that group was asked for, or none was
group_has() { [ -z "$group" ] || [ "$group" = "$1" ]; }
check() { # check <name> <command...>
  local name="$1"; shift
  if "$@"; then echo "ok   $name"; else echo "FAIL $name"; fails+=("$name"); fi
}
# ci/keys.sh (the builder's names, U20 A7) prints exactly the gateware key the Gitea bitstream stage computes for the same part
keys_agree() {
  local part k
  part="$(sed -n 's/^  c64u) part=\([^;]*\);.*/\1/p' ci/bitstream.sh)"
  k="$(ci/keys.sh)" || return 1
  echo "    $k (part $part)"
  [ "$k" = "c64u-$(env -u TRX_SID -u T16_SLOT -u TRX_FEATURES bash -c '. ci/lib.sh; gateware_key "$1"' _ "$part")" ]
}

if group_has tree; then
check "bash -n" bash -c 'for f in $(git ls-files -- "ci/*.sh" "tools/*.sh" "vivado/*.sh" "designs/*/sim/*/*.sh"); do bash -n "$f" || exit 1; done'
check "shellcheck" bash -c 'git ls-files -- "ci/*.sh" "tools/*.sh" "vivado/*.sh" "designs/*/sim/*/*.sh" | xargs shellcheck -S error'

check "python compile" bash -c 'git ls-files -- "*.py" | xargs python3 -m py_compile'
check "ruff" bash -c 'git ls-files -- "*.py" | xargs ruff check --no-cache --select E9,F63,F7,F82'

check "select.sh" bash -c '
  t() { [ "$(env -i HOME="$HOME" PATH="$PATH" CI_MSG= "${@:2}" ci/select.sh $1)" = "$EXPECT" ]; }
  EXPECT=no  t ue2 GITHUB_REF_NAME=main GITHUB_EVENT_NAME=push &&
  EXPECT=no  t ue2 GITHUB_REF_NAME=main GITHUB_EVENT_NAME=workflow_dispatch UE2_INPUT=false &&
  EXPECT=yes t ue2 GITHUB_REF_NAME=main GITHUB_EVENT_NAME=workflow_dispatch UE2_INPUT=true &&
  EXPECT=yes t ue2 GITHUB_REF_NAME=main GITHUB_EVENT_NAME=workflow_call UE2_INPUT=true &&
  EXPECT=no  t ue2 GITHUB_REF_NAME=main GITHUB_EVENT_NAME=workflow_call UE2_INPUT= &&
  EXPECT=yes t ue2 GITHUB_REF_NAME=v1.0 GITHUB_REF_TYPE=tag GITHUB_EVENT_NAME=push &&
  EXPECT=yes t ue2 GITHUB_REF_NAME=release/1 GITHUB_EVENT_NAME=push &&
  EXPECT=1   t sims-tier GITHUB_REF_NAME=t40 GITHUB_EVENT_NAME=push &&
  EXPECT=2   t sims-tier GITHUB_REF_NAME=main GITHUB_EVENT_NAME=push &&
  EXPECT=2   t sims-tier GITHUB_REF_NAME=integ-m1 GITHUB_EVENT_NAME=push &&
  EXPECT=2   t sims-tier GITHUB_REF_NAME=t40 GITHUB_EVENT_NAME=push "CI_MSG=x [sims]" &&
  EXPECT=0   t sims-demand GITHUB_REF_NAME=main GITHUB_EVENT_NAME=push &&
  EXPECT=0   t sims-demand GITHUB_REF_NAME=t40 GITHUB_EVENT_NAME=push &&
  EXPECT=2   t sims-demand GITHUB_REF_NAME=integration GITHUB_EVENT_NAME=push &&
  EXPECT=0   t sims-demand GITHUB_REF_NAME=v0.4.0 GITHUB_REF_TYPE=tag GITHUB_EVENT_NAME=push &&
  EXPECT=0   t sims-demand GITHUB_REF_NAME=v0.4.0 GITHUB_REF_TYPE=tag GITHUB_EVENT_NAME=push "CI_MSG=x [sims]" &&
  EXPECT=2   t sims-demand GITHUB_REF_NAME=v0.4.0 GITHUB_REF_TYPE=tag GITHUB_EVENT_NAME=workflow_dispatch SIMS_INPUT=true &&
  EXPECT=2   t sims-demand GITHUB_REF_NAME=release/1 GITHUB_EVENT_NAME=push &&
  EXPECT=2   t sims-demand CI_BRANCH=pr-7 GITHUB_REF_NAME=7/merge SIMS_INPUT=true &&
  EXPECT=0   t sims-demand CI_BRANCH=pr-7 GITHUB_REF_NAME=7/merge SIMS_INPUT=false &&
  EXPECT=2   t sims-demand GITHUB_REF_NAME=t40 GITHUB_EVENT_NAME=push "CI_MSG=x [sims]"'
check "cor_version (U38)" bash -c '
  d="$(mktemp -d)"; trap "rm -rf \"\$d\"" EXIT
  git -C "$d" init -q && git -C "$d" -c user.name=t -c user.email=t@t.invalid commit -q --allow-empty -m t || exit 1
  s="$(git -C "$d" rev-parse HEAD)"
  v() { printf "%s\n" "$1" > "$d/VERSION"; }
  t() { env -i HOME="$HOME" PATH="$PATH" CI_DATA_ROOT="$d" "$@" bash -c ". ci/lib.sh && cor_version" 2>/dev/null; }
  v 0.4.2 &&
  [ "$(t CI_BRANCH=main CI_REF_TYPE=branch)" = "0.4.2-dev+${s:0:8}" ] &&
  [ "$(t GITHUB_REF_NAME=u38-cor-semver GITHUB_REF_TYPE=branch)" = "0.4.2-dev+${s:0:8}" ] &&
  [ "$(t CI_BRANCH=v0.4.2 CI_REF_TYPE=tag)" = 0.4.2 ] &&
  ! t CI_BRANCH=v0.4.3 CI_REF_TYPE=tag && ! t CI_BRANCH=0.4.2 CI_REF_TYPE=tag &&
  v 0.4 && ! t CI_BRANCH=main && v 00.4.2 && ! t CI_BRANCH=main && v "0.4.2-rc1" && ! t CI_BRANCH=main &&
  v 1000.1000.1000 && ! t CI_BRANCH=main && [ "$(t CI_BRANCH=v1000.1000.1000 CI_REF_TYPE=tag)" = 1000.1000.1000 ] &&
  rm "$d/VERSION" && ! t CI_BRANCH=main &&
  grep -q -x -E "(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)" VERSION'
check "workflow" python3 - <<'PY'
import glob, os, re, sys, yaml
ok = True
REMOTE = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/\.github/workflows/[A-Za-z0-9_.-]+\.ya?ml@[0-9a-f]{40}")
for p in glob.glob(".gitea/workflows/*.yml") + glob.glob(".github/workflows/*.yml"):
    jobs = yaml.safe_load(open(p))["jobs"]
    for name, j in jobs.items():
        needs = j.get("needs", [])
        for n in [needs] if isinstance(needs, str) else needs:
            if n not in jobs:
                print(f"{p}: job {name} needs {n}, which does not exist"); ok = False
        u = str(j.get("uses", ""))
        if u.startswith("./") and not os.path.exists(u):
            print(f"{p}: job {name} uses {u}, which does not exist"); ok = False
        elif u and not u.startswith("./") and not REMOTE.fullmatch(u):
            print(f"{p}: job {name} uses {u}: neither a file of this tree nor a workflow of another repository pinned by a commit"); ok = False
sys.exit(0 if ok else 1)
PY
check "workflow lint (.github, U20 B)" bash -c 'python3 tools/check_workflows.py --selftest && python3 tools/check_workflows.py'
check "vivado env (U20 A7)" bash -c 'python3 tools/check_vivado_env.py --selftest && python3 tools/check_vivado_env.py'
check "keys (U20 A7)" keys_agree
check "code hash self-test (U31)" python3 -I ci/test_code_hash.py
check "code-hash image (U31)" bash -c '
  d="$(grep -h -o -E "trx64u-build@sha256:[0-9a-f]{64}" .github/workflows/*.yml ci/ephemeral/codehash.sh | sort -u)"
  [ "$(printf "%s\n" "$d" | wc -l)" -eq 1 ] && grep -q -F "$d" ci/ephemeral/codehash.sh || { printf "%s\n" "$d"; exit 1; }'
check "builds repository scripts (U20 B)" python3 -I ci/test_builds.py
check "bench ROMs fetch test (U20 A6)" python3 -I ci/test_roms.py
# The same check runs in .github/workflows/public-tree.yml on every push and in .githooks/pre-push before a push to GitHub (U20 A8)
check "public tree (U20 A8)" bash -c 'python3 -I tools/check_public_tree.py --selftest >/dev/null && python3 -I tools/check_public_tree.py'
check "public-tree check unit tests (U20 A8)" python3 -I -W ignore tools/test_check_public_tree.py
fi

if group_has bits:c64_basic; then
check "verilog syntax" bash -c '
  rc=0
  for f in $(git ls-files | grep -E "^designs/[^/]+/[^/]+\.v$"); do
    yosys -q -p "read_verilog -sv -defer -I cores/icepi -I cores/icepi/vicii-kawari/hdl $f" >/tmp/lint.log 2>&1 || { echo "$f"; tail -5 /tmp/lint.log; rc=1; }
  done; exit $rc'
check "sims.txt" python3 - <<'PY'
import os, re, sys
ok = True
names = set()
for n, line in enumerate(open("ci/sims.txt"), 1):
    if not line.strip() or line.startswith("#"):
        continue
    f = line.rstrip("\n").split("|", 3)
    if len(f) != 4 or f[0] not in "12" or not f[2].isdigit():
        print(f"ci/sims.txt:{n}: want tier|name|timeout|command"); ok = False; continue
    if f[1] in names:
        print(f"ci/sims.txt:{n}: {f[1]} twice"); ok = False
    names.add(f[1])
    for path in re.findall(r"designs/[\w./-]+", f[3]):
        if not os.path.exists(path):
            print(f"ci/sims.txt:{n}: {path} does not exist"); ok = False
sys.exit(0 if ok else 1)
PY
fi

# U18 (MultiCore T239.3 P1-3, D30 condition 1): no literal I/O address in the sources of our three libraries and of our UCI library (uci/, linked into
# the app); every address comes from c64_basic's TOML A through the driver table. The pinned SDK's rtl_check.py, from SDK_FETCH (above). The one --allow
# is SHA-256's K[47], which lies in the I/O space by chance.
# Then c64_basic's TOML A against its RTL: rtl_check.py check, every block and property (the command MultiCore gave, T239.3 round 4 of the tool, in
# SDK 0.6.0), on the SDK the first check unpacked (build.sh --check: the pinned one). A property whose read the RTL answers with a decoded constant 0
# counts as no read; cmd_if's command_start was such a one and left the TOML A (U18 §5).
if group_has core:trx64u; then
check "reverse lint (software/trx64u)" bash -c '
  T="$PWD/software/trx64u"
  [ -f "$T/sdk.pin" ] || exit 0
  GITEA_URL="${GITEA_URL:-${GITHUB_SERVER_URL:-}}" sh "$T/fetch_sdk.sh" "${SDK_FETCH:---release}" >/tmp/lint-sdk.log 2>&1 || { cat /tmp/lint-sdk.log; exit 1; }
  S="$T/.sdk/trx64-sdk-$(sed -n "s/^sdk_version=//p" "$T/sdk.pin")"
  cd "$T" && python3 -I "$S/tools/rtl_check.py" lint-src base ring monitor uci --toml-a gateware/c64_basic.toml --maps "$S/maps" \
      --allow trx_sha256.c:0x106aa070u'
check "rtl_check (c64_basic's TOML A against the RTL)" bash -c '
  T="$PWD/software/trx64u"
  [ -f "$T/sdk.pin" ] || exit 0
  sh "$T/build.sh" --check || exit 1
  S="$T/.sdk/trx64-sdk-$(sed -n "s/^sdk_version=//p" "$T/sdk.pin")"
  python3 -I "$S/tools/rtl_check.py" check --design designs/c64_basic --toml-a software/trx64u/gateware/c64_basic.toml --maps "$S/maps"'
check "the monitor socket's handshake and gate (host test, U24 T2, U46 P1, P1b)" bash -c '
  T="$PWD/software/trx64u"
  [ -f "$T/sdk.pin" ] || exit 0
  sh "$T/build.sh" --check || exit 1
  sh "$T/tests/monsrv/run.sh"'
check "the device methods of the monitor socket (host test, U46 P2-P7)" bash -c '
  T="$PWD/software/trx64u"
  [ -f "$T/sdk.pin" ] || exit 0
  sh "$T/build.sh" --check || exit 1
  sh "$T/tests/devrpc/run.sh"'
check "a ring file's cartridge flash in TRX64's bank order (host test, U51)" sh software/trx64u/tests/ringfile/run.sh
check "the cartridge tools against cartridge models (host test, issue #75)" bash -c '
  T="$PWD/software/trx64u"
  [ -f "$T/sdk.pin" ] || exit 0
  sh "$T/build.sh" --check || exit 1
  sh "$T/tests/trexcart/run.sh"'
check "the Timewarp still's place (host test, U47 part 3)" bash -c '
  python3 -I software/trx64u/tests/twgeom/check.py && python3 -I software/trx64u/tests/twgeom/check.py --selftest'
fi

if [ ${#fails[@]} -gt 0 ]; then echo "FAILED: ${fails[*]}"; exit 1; fi
echo "=== lint${group:+ $group} done in $(lap)"
