#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Which optional parts a run does, one answer per call.
#
#   ci/select.sh sims-tier   2 on main, integration branches (integ-*), release/* and tags,
#                            workflow_dispatch; else 1 (Alex, 2026-10-06: tier 2 before main, not after)
#   ci/select.sh sims-demand 2 with SIMS_INPUT=true (the GitHub dispatch input `extra` with sims); else 0 on a tag
#                            (U35: Alex tags main's merge of `integration`, whose push ran tier 2, and a tag run cannot
#                            restore integration's PASS markers); else 2 on integration, integ-*, release/* or with
#                            "[sims]" in HEAD's message; else 0, no benches. The GitHub matrix's rule (U20 B; MultiCore's
#                            sims-tier since 2026-11-08: sims on demand; U34: beside Vivado, spread over runners). The
#                            Gitea pipeline keeps sims-tier until the switch (U20 E).
#
# Read from CI_BRANCH (GitHub's workflows: pr-<number> on a pull request) or GITHUB_REF_NAME, GITHUB_REF_TYPE, GITHUB_EVENT_NAME and the message of
# HEAD, so the same call answers on the Mac for the checkout there. CI_MSG, when set (also empty),
# stands in for that message (ci/lint.sh tests the answers without HEAD's message).
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ref="${CI_BRANCH:-${GITHUB_REF_NAME:-$(git -C "$ROOT" rev-parse --abbrev-ref HEAD)}}"
event="${GITHUB_EVENT_NAME:-}"
release=no
{ [ "${GITHUB_REF_TYPE:-}" = tag ] || [[ "$ref" == release/* ]]; } && release=yes
msg="${CI_MSG-$(git -C "$ROOT" log -1 --format=%B)}"
case "${1:?sims-tier or sims-demand}" in
  sims-tier)
    if [ "$ref" = main ] || [[ "$ref" == integ-* ]] || [ "$release" = yes ] || [ "$event" = workflow_dispatch ] || [[ "$msg" == *"[sims]"* ]]; then echo 2; else echo 1; fi ;;
  sims-demand)
    if [ "${SIMS_INPUT:-}" = true ]; then echo 2
    elif [ "${GITHUB_REF_TYPE:-}" = tag ]; then echo 0
    elif [ "$ref" = integration ] || [[ "$ref" == integ-* ]] || [ "$release" = yes ] || [[ "$msg" == *"[sims]"* ]]; then echo 2
    else echo 0; fi ;;
  *) echo "unknown question $1" >&2; exit 2 ;;
esac
