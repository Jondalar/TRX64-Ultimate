#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Stage `sims`: the benches listed in ci/sims.txt, in trx64-sim-env.
#
#   ci/sims.sh [-t TIER] [-j JOBS] [--passed FILE] [name ...]   TIER 1 (default) or 2; 2 runs both; names: those of the tier only
#   ci/sims.sh --only FILE [-j JOBS] [--passed FILE]            exactly the benches FILE names, one per line, whatever their tier; an
#                                                              empty FILE runs none (U28: the dispatcher's list, ci/benches.py list)
#   ci/sims.sh --whole-tree ...                                 debugging only, refused under CI: the benches run in the checkout
#
# Every bench runs in a copy that holds only the files its ci/sims.deps line declares, and the ROMs of ci/roms.txt it names (U28, Alex
# 2026-12-01: "da sollte eine deterministische Prüfung her, was der Dispatcher kennen muss und was nicht"). A bench that reads a file its
# line lacks fails at once, so no line is silently incomplete and the dispatcher's M (ci/benches.py) is complete by construction; a bench
# without a line cannot run. The log names each copy's size and time.
# Every selected bench runs; nothing is skipped from a cache (U28). Which benches a GitHub run needs is the dispatcher's decision
# (ci/benches.py: the benches whose inputs changed since the base, minus those the last green run of the ref passed with the same key).
# --passed FILE gets the names of the benches that passed, one per line (the sims job turns it into the run's artifact sims-passed); with
# --whole-tree it stays empty: a pass in the checkout proves nothing about the deps line. There, ci/sim_iv.sh's list of the files a bench
# read (SIM_DEPS_LOG) is still checked against the line, as a hint.
#
# The benches that have to run go JOBS at a time (-j, CI_SIMS_JOBS from the runner's config
# envs, default 3 for the NAS's three cores; the longest first). Tier 2 takes at most
# TIER2_JOBS of them at once whatever the runner says: its benches are whole machines. A bench passes
# when its command exits 0, its output has a PASS (or PASSED) line and no FAIL,
# FAILED or TIMEOUT line, and it ends
# within its timeout. A failing bench does not stop the others: the summary
# at the end lists all of them, and the stage fails if one did.
#
# ROMs (U20 A6): the bench ROMs are not tracked. Before a bench runs, the pins of
# ci/roms.txt it names are fetched into the tree (ci/roms.py, size and SHA-256
# checked; store ROMS_STORE, else /cache/roms). A source that cannot be reached
# makes the bench SKIPPED (not red, not passed); a wrong hash makes it FAIL.
set -uo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

# This script is no input of a bench's key: once it was, and a comment here made every bench
# run again (run 1113, 2026-10-31; 40 of them do not fit in the stage's 120 minutes).
# ci/benches.py puts this number into every key instead (U28): raise it by one when a
# change here can change a verdict - the verdict rules, the timeout handling, what a
# bench is given to read, the command it is run with. A comment, a message or a helper
# that cannot change an outcome leaves it alone.
# shellcheck disable=SC2034  # read by ci/benches.py, not here
KEY_EPOCH=1

tier=1 whole="" jobs="${CI_SIMS_JOBS:-3}" jobs_given="" only="" passed_out=""
while [ $# -gt 0 ]; do
  case "$1" in
    -t) tier="$2"; shift 2 ;;
    -j) jobs="$2"; jobs_given=1; shift 2 ;;
    --only) only="$2"; shift 2 ;;
    --passed) passed_out="$2"; shift 2 ;;
    --whole-tree) whole=1; shift ;;
    --check-deps) echo "--check-deps is how every bench runs now (U28); give the names alone" >&2; exit 2 ;;
    -f) echo "-f went with the PASS markers (U28): every selected bench runs" >&2; exit 2 ;;
    *) break ;;
  esac
done
# The tier-2 benches are whole-machine Verilator and GHDL runs; too many at once
# starve each other and die in their own timeouts instead of failing on their
# content. Run 1116 (2026-10-31) started all 16 at once on the builder's
# CI_SIMS_JOBS=16 and ultsys, which had passed in 103 s four-up, timed out after
# 900 s, as did flash_gate, flash_boot, input and redip_new. So a selection with a
# tier-2 bench runs TIER2_JOBS at a time and the runner's number is a ceiling, not an
# order; -j on the command line still wins, for a machine that can take more.
TIER2_JOBS=4
# A bench whose timeout is this long gets the machine to itself (Alex, 2026-11-01:
# "Die Langlaeufer nur alleine und nicht parallel"). turbo measured it: 2043 s alone,
# and a timeout after 2400 s with three others beside it. The long ones run after the
# others, one at a time, longest first.
SOLO_TIMEOUT=2400
# CI_SIMS_TMO_PCT: every timeout of ci/sims.txt in percent on this runner (default 100), the solo lane still chosen by the listed
# value. GitHub's hosted runner (4 vCPU, its speed varies by a third: scaler alone 1368 s, then 1825 s) takes 150, matrix.yml.
TMO_PCT="${CI_SIMS_TMO_PCT:-100}"
case "$TMO_PCT" in ''|*[!0-9]*) echo "CI_SIMS_TMO_PCT=$TMO_PCT is no percentage" >&2; exit 2 ;; esac
want=" $* "
if [ -n "$whole" ] && { [ "${CI:-}" = true ] || [ -n "${GITHUB_ACTIONS:-}" ] || [ -n "${GITEA_ACTIONS:-}" ]; }; then
  echo "--whole-tree is for debugging on a desk, not under CI: the benches run in their copies (U28)" >&2; exit 2
fi
if [ -n "$only" ]; then
  [ "$want" = "  " ] || { echo "--only takes no bench names" >&2; exit 2; }
  [ -f "$only" ] || { echo "--only: no file $only" >&2; exit 2; }
  only_list=" $(tr '\n' ' ' < "$only") "
fi
logdir="${CI_SIM_LOGS:-$ROOT/.ci/sims}"
mkdir -p "$logdir"
cd "$ROOT"

# declare_specs <bench>: its kind on the first line (declared: its own files; tree: the whole tree), then its pathspecs, one per line.
# ci/benches.py reads ci/sims.deps for the dispatcher and for this script alike (U28): one reader, one answer.
declare_specs() { python3 -I "$CI_CODE/ci/benches.py" specs "$1" --root "$ROOT"; }

# verdict_of <log> <rc> <tmo>
verdict_of() {
  if [ "$2" -eq 124 ]; then echo "TIMEOUT after ${3}s"
  elif [ "$2" -ne 0 ]; then echo "FAIL (exit $2)"
  elif grep -qE 'FAIL|TIMEOUT' "$1"; then echo "FAIL (output)"
  elif ! grep -qE '(^|[^A-Za-z])PASS(ED)?([^A-Za-z]|$)' "$1"; then echo "FAIL (no PASS line)"
  else echo PASS
  fi
}

# sandbox <bench>: a directory with the files the bench declares and nothing else.
sandbox() {
  local dir s kind specs=() k
  dir="$(mktemp -d)"
  { read -r kind; while IFS= read -r k; do specs+=("$k"); done; } < <(declare_specs "$1")
  [ "$kind" = declared ] || { echo "$1 has no ci/sims.deps line: no copy to run it in" >&2; return 1; }
  git -C "$ROOT" ls-files -s -z -- "${specs[@]}" | python3 -c '
import os, shutil, sys
root, dst = sys.argv[1:3]
for ent in sys.stdin.buffer.read().split(b"\0"):
    if not ent: continue
    meta, path = ent.split(b"\t", 1)
    path = path.decode()
    src, to = os.path.join(root, path), os.path.join(dst, path)
    os.makedirs(os.path.dirname(to), exist_ok=True)
    shutil.copy2(src, to, follow_symlinks=False)
' "$ROOT" "$dir" || return 1
  printf '%s\n' "$dir"
}

# plan: what to run - the --only list, else the tier (and the names given)
names=() tmos=() cmds=() tiers=() kinds=()
max_tier=1
while IFS='|' read -r t name tmo cmd; do
  case "$t" in ''|'#'*) continue ;; esac
  if [ -n "$only" ]; then
    [[ "$only_list" == *" $name "* ]] || continue
  else
    [ "$t" -le "$tier" ] || continue
    [ "$want" = "  " ] || [[ "$want" == *" $name "* ]] || continue
  fi
  kind="$(declare_specs "$name" | awk 'NR == 1')"
  names+=("$name"); tmos+=("$tmo"); cmds+=("$cmd"); tiers+=("$t"); kinds+=("$kind")
  [ "$t" -le "$max_tier" ] || max_tier="$t"
done < "$ROOT/ci/sims.txt"
if [ -n "$only" ]; then
  for n in $only_list; do
    [[ " ${names[*]:-} " == *" $n "* ]] || { echo "--only: $n is no bench of ci/sims.txt" >&2; exit 2; }
  done
  if [ ${#names[@]} -eq 0 ]; then
    echo "no bench to run: $only is empty (the dispatcher's list: every bench of M is proven, or M is empty)"
    [ -z "$passed_out" ] || : > "$passed_out"
    exit 0
  fi
fi
[ ${#names[@]} -gt 0 ] || { echo "no bench selected"; exit 1; }
if [ "$max_tier" -ge 2 ] && [ -z "$jobs_given" ] && [ "$jobs" -gt "$TIER2_JOBS" ]; then
  echo "tier 2: $jobs at a time would starve the heavy benches, taking $TIER2_JOBS"
  jobs=$TIER2_JOBS
fi

heavy_lock

# roms_gate <bench> <dir>: the pinned upstream ROMs the bench reads (ci/roms.txt, U20 D14) are made to exist under <dir>.
# Sets rom_verdict: empty = go on; "SKIPPED (no ROM: <path>)" = a source could not be reached (not red, not passed);
# "FAIL (ROM: <path>)" = size or SHA-256 wrong. MultiCore's form (T239.1 D12, S16).
roms_gate() {
  local out rc
  rom_verdict=""
  [ -n "$(python3 -I "$ROOT/ci/roms.py" need "$1")" ] || return 0
  out="$(python3 -I "$ROOT/ci/roms.py" fetch --root "$2" --bench "$1" --strict 2>&1)"; rc=$?
  printf '%s\n' "$out" >> "$logdir/$1.out"
  case $rc in
    0) ;;
    3) rom_verdict="SKIPPED (no ROM: $(printf '%s\n' "$out" | sed -n 's/^roms: MISSING \([^ ]*\) .*/\1/p' | head -1))" ;;
    *) rom_verdict="FAIL (ROM: $(printf '%s\n' "$out" | sed -n 's/^roms: BAD \([^ ]*\) .*/\1/p' | head -1))" ;;
  esac
}

# run_one <bench>: in a worker. What the stage prints for the bench goes to
# $logdir/<bench>.out, the verdict to <bench>.result (verdict|seconds|kind|note).
run_one() {
  local name="$1" tmo cmd kind verdict note="" rc start secs sb specs k missing log copy
  # shellcheck disable=SC1090
  source "$logdir/$name.job"
  tmo=$(( tmo * TMO_PCT / 100 ))
  start=$(date +%s)
  log="$logdir/$name.log"
  rm -f "$logdir/$name.deps" "$logdir/$name.out"
  if [ -z "$whole" ]; then
    if ! sb="$(sandbox "$name" 2> "$logdir/$name.out")"; then echo "no copy|0|$kind|" > "$logdir/$name.result"; printf -- '--- done %s: no copy\n' "$name"; return 0; fi
    copy="$(( $(date +%s) - start ))s, $(find "$sb" -type f | wc -l | tr -d ' ') files, $(du -sk "$sb" | cut -f1) KiB"
    echo "copy: $copy" >> "$logdir/$name.out"
    echo "--- start $name (timeout ${tmo}s; its copy: $copy)"
    roms_gate "$name" "$sb"
    if [ -n "$rom_verdict" ]; then rm -rf "$sb"; printf '%s|0|%s|\n' "$rom_verdict" "$kind" > "$logdir/$name.result"; printf -- '--- done %s: %s\n' "$name" "$rom_verdict"; return 0; fi
    (cd "$sb" && timeout "$tmo" bash -c "set -o pipefail; $cmd") > "$log" 2>&1 < /dev/null
    rc=$?
    rm -rf "$sb"
  elif echo "--- start $name (timeout ${tmo}s, in the checkout)"; roms_gate "$name" "$ROOT"; [ -n "$rom_verdict" ]; then
    printf '%s|0|%s|\n' "$rom_verdict" "$kind" > "$logdir/$name.result"; printf -- '--- done %s: %s\n' "$name" "$rom_verdict"; return 0
  else
    SIM_DEPS_LOG="$logdir/$name.deps" timeout "$tmo" bash -c "set -o pipefail; $cmd" > "$log" 2>&1 < /dev/null
    rc=$?
  fi
  secs=$(( $(date +%s) - start ))
  verdict="$(verdict_of "$log" "$rc" "$tmo")"
  if [ "$verdict" = PASS ] && [ -n "$whole" ] && [ "$kind" = declared ] && [ -s "$logdir/$name.deps" ]; then
    # the files the bench says it read, against what its deps cover
    specs=()
    { read -r _; while IFS= read -r k; do specs+=("$k"); done; } < <(declare_specs "$name")
    git -C "$ROOT" ls-files -- "${specs[@]}" | sort -u > "$logdir/$name.covered"
    missing="$(sort -u "$logdir/$name.deps" | grep -vxFf "$logdir/$name.covered" || true)"
    if [ -n "$missing" ]; then
      { echo "DEPS INCOMPLETE: $name read, and ci/sims.deps does not list:"; printf '  %s\n' $missing; } >> "$logdir/$name.out"
      note=" (deps incomplete: it fails in its copy)"
      kind=incomplete
    fi
  fi
  [ "$verdict" = PASS ] || tail -25 "$log" >> "$logdir/$name.out"
  printf '%s|%s|%s|%s\n' "$verdict$note" "$secs" "$kind" "$note" > "$logdir/$name.result"
  printf -- '--- done %s: %s, %ds\n' "$name" "$verdict$note" "$secs"
}

run_names=()
for i in "${!names[@]}"; do
  name="${names[$i]}"
  rm -f "$logdir/$name.result"
  printf 'tmo=%q cmd=%q kind=%q\n' "${tmos[$i]}" "${cmds[$i]}" "${kinds[$i]}" > "$logdir/$name.job"
  run_names+=("${tmos[$i]} $name")
done
if [ ${#run_names[@]} -gt 0 ]; then
  export ROOT CI_CODE logdir whole TMO_PCT
  export -f run_one verdict_of declare_specs sandbox roms_gate
  solo=() para=()
  for entry in "${run_names[@]}"; do
    if [ "${entry%% *}" -ge "$SOLO_TIMEOUT" ]; then solo+=("$entry"); else para+=("$entry"); fi
  done
  echo "=== ${#run_names[@]} of ${#names[@]} benches to run: ${#para[@]} at $jobs at a time, ${#solo[@]} alone"
  if [ ${#para[@]} -gt 0 ]; then
    printf '%s\n' "${para[@]}" | sort -rn | cut -d' ' -f2 | xargs -P "$jobs" -I{} bash -c 'run_one "$1"' _ {}
  fi
  if [ ${#solo[@]} -gt 0 ]; then
    echo "=== the long benches, one at a time (timeout >= ${SOLO_TIMEOUT}s)"
    printf '%s\n' "${solo[@]}" | sort -rn | cut -d' ' -f2 | xargs -P 1 -I{} bash -c 'run_one "$1"' _ {}
  fi
fi

failed=()
summary=()
passed=()
for i in "${!names[@]}"; do
  name="${names[$i]}"
  echo "=== $name (tier ${tiers[$i]}) ${kinds[$i]}"
  [ ! -f "$logdir/$name.out" ] || cat "$logdir/$name.out"
  if [ ! -f "$logdir/$name.result" ]; then
    failed+=("$name"); summary+=("$(printf '%-16s %-22s' "$name" "no result")"); continue
  fi
  IFS='|' read -r verdict secs _ < "$logdir/$name.result"
  note=""
  case "$verdict" in
    PASS*) [ -n "$whole" ] || passed+=("$name") ;;
    SKIPPED*) note="  (no ROM source reached: not red, not passed)" ;;
    *) failed+=("$name") ;;
  esac
  summary+=("$(printf '%-16s %-22s %4ss%s' "$name" "$verdict" "$secs" "$note")")
done

echo
if [ -n "$only" ]; then echo "=== summary (the list $only, ${#names[@]} benches)"; else echo "=== summary (tier $tier)"; fi
printf '%s\n' "${summary[@]}"
if [ -n "$passed_out" ]; then
  { [ ${#passed[@]} -eq 0 ] || printf '%s\n' "${passed[@]}"; } > "$passed_out"
fi
if [ ${#failed[@]} -gt 0 ]; then echo "FAILED: ${failed[*]}"; exit 1; fi
echo "=== sims done in $(lap)"
