# U27 — the bitstream's Vivado switchable between our builder and a rented Hetzner server

**Status:** 🔨 built 2026-12-01 on branch `u27-hetzner` (made from `u24-c64re` f286b9e, rebased onto `integration` after PR #12); workflows, scripts, tests and these
docs. Run for real (§7): server made, taken again twice, held past a busy minute 55, deleted at the next with its runner registration;
parity with the builder proven (e50aee6: the builder's WNS, utilization and bitstream); run 46702376841 green end to end: built on
Hetzner, published as `fw-bit-c64u-3db636b51bf15e4f` in the builder's form, fetched by `bits`, the server deleted at its minute 55. Not on
`main` yet: until the merge the switch is the repository variable `VIVADO_HOST`, set by hand (D1), and the hourly sweep does not run
(GitHub runs a schedule only from the default branch).
**Repo:** TRX64-Ultimate (`.github/workflows`, `ci/`, `ci/ephemeral/`, `tools/check_workflows.py`); the Hetzner project `gh-trx64-ephemeral`
(shared with TRX64-Ultimate-Kawari, D3); the GitHub App `trx64-hetzner-vivado` (installed on TRX64-Ultimate, TRX64-Ultimate-Kawari,
trx64mc-builds).
**Number:** U27 (registry: the TODO table in `TODO.md`).
**Changed by [U54](U54-both-fpga-parts.md) (2026-12-27):** the switch (D1), the builder and its work order are gone: Vivado runs on Hetzner or not at
all, for both FPGA parts. Where this text says "with `builder`" or names `VIVADO_HOST`, the environment `bitstreams` or `vivado-host.yml`, it is history.
The server's cap is 540 min, the margin before it 265 min, the job 260 min; the project's limit is 16 dedicated vCPUs.
**Supersedes:** U20 D26 ("one server per build") and D27 ("the pipeline's Vivado stays on the builder"; its "later spec" is this one).

## 1. Origin (Alex, 2026-12-01, through the TRX64U-FW session)

- *"Also am liebsten umschaltbar .. wenn der Builder voll ist oder ich ruhe brauche im Arbeitszimmer, dann Hetzner"* — switchable: Hetzner
  when the builder is busy or the room needs quiet.
- *"von Hand ist ok, aber halt so dass ich Laie das finde und verstehe"* — by hand, findable and understandable for a non-expert.
- *"die Runner bleiben 55 Minuten oben vor dem Abreißen, wenn ein neuer Lauf kommt und die 60-Minuten-Grenze überschritten wird, dann wieder
  bis 1h55m"* — a server stays 55 minutes before it is torn down; a run that crosses the 60-minute line keeps it until 1:55.
- *"ein Server pro Repo"* — one server per repository.
- *"bau neu via Hetzner"* — build it and use it now.

## 2. Decisions

- **D1 (Alex): the switch, by hand.** A workflow in the Actions tab, **"Vivado: Builder oder Hetzner"** (`vivado-host.yml`, workflow_dispatch,
  a dropdown `builder` / `hetzner`, run name "Vivado → hetzner"). It writes the repository variable `VIVADO_HOST` (unset = `builder`) with an
  installation token of the GitHub App, which needs the repository permission **"Variables: Read and write"** (not granted yet, §6). Every
  pipeline run says at the top of its summary where Vivado runs and how to switch ("umschalten: Actions → Vivado: Builder oder Hetzner").
  workflow_dispatch appears only once the file is on `main`; until then `gh variable set VIVADO_HOST --body hetzner|builder`.
- **D2 (Alex): a server's life.** Hetzner bills every started hour. A server stays until minute 55 of its current paid hour, counted from
  its creation; runs in that window take it again (no new boot). A build that runs past minute 60 keeps it until 1:55, then 2:55 and so on;
  it is deleted only when idle at such a mark.
- **D3 (Alex): one server per repository.** TRX64-Ultimate and later TRX64-Ultimate-Kawari each have their own; they share the Hetzner
  project and the Vivado snapshot. Every server carries its repository in a label, and every teardown or sweep touches only its own
  repository's servers.
- **D4 (this build, from the code; superseded 2026-12-16 by U43: a fork's pull request builds no gateware anywhere, its commit is built
  after the maintainer pushes it to a branch here): a pull request never builds on Hetzner.** With `VIVADO_HOST=hetzner` a run of `pull_request` (a fork's;
  a pull request from a branch of this repository is the push's run) builds on the builder as before (the builder approves it at `vivado`).
  Hetzner jobs run for a push of Alex's account (actor id 682272, as job `approve`) or a push or dispatch after the approval at `vivado`.
- **D5 (this build): the keeper sits beside the matrix, not after it.** The brief asked for a teardown job at the end of the run that sleeps to
  the deadline without delaying Result and the pre-release. Those jobs need the whole called workflow `matrix`, so the keeper is a job of
  `pipeline.yml` beside it. And `pipeline.yml` queues the runs of one ref (`concurrency: queue: max`): a keeper sleeping to minute 55 would hold
  the next push of the same branch for up to an hour. So the keeper hands over: when a newer run of its ref waits and its own run's Result is
  done, it ends, and the newer run's keeper adopts the server.
- **D6 (this build): F-a retired, F-b on the App token.** `ephemeral-a.yml` (the mechanism's proof) went: every Hetzner run of the pipeline
  boots a server and registers a runner. `ephemeral-b.yml` stays the measuring tool (warm and cold builds against the builder's release) and
  takes the App's token; its servers carry `role=vivado-build` and its sweep names that role, so it never touches the pipeline's server
  (`role=vivado-runner`). The 7-day token `RUNNER_REG_TOKEN` is needed by nothing any more.
- **D7 (this build, after the first push): the App's tokens come from our own script.** The brief named `actions/create-github-app-token`;
  this repository's Actions policy runs only the actions of its SHA allowlist (checkout, upload/download-artifact, cache), so the first push
  (run 46672752505) failed at startup ("not allowed"). That list is Alex's setting and stays as it is. `ci/ephemeral/apptoken.sh` mints the
  installation token itself (a JWT of the App signed by openssl, then `POST /app/installations/{id}/access_tokens` with the repositories and
  permissions), masks the JWT and the token, keeps the key in a mode-600 temporary file only. It also answers a second need: an installation
  token lives one hour, the keeper up to six, so `vivado_server.py` mints a new one when its last is 45 minutes old.
- **D8 (Alex, 2026-12-01, through the TRX64U-FW session): Vivado's output live and filtered in the step log** (§3 `hz_vivado`).
- **D9 (TRX64U-FW session, 2026-12-01): environment parity is proven on the server with known-good gateware** before a Hetzner placement
  failure is taken for the design's (§3 `hz_vivado`, §7).

## 3. Design

**The switch and the summary.** The dispatcher (`matrix.yml` job `dispatch`) reads `vars.VIVADO_HOST`: `hetzner` only for `push` and
`workflow_dispatch` (D4), else `builder`; anything else is `builder` with a warning. Its first summary lines: "Vivado: Hetzner (a rented
server) (VIVADO_HOST is hetzner) · umschalten: Actions → Vivado: Builder oder Hetzner", then what this commit needs.

**The work order.** `ci/order.py` with `ORDER_HOST=hetzner` writes the builder's `work-order.json` with no entry and no lane (the builder
idles: an empty order is approved at `bitstreams` and nothing is built) and gives the dispatcher `missing` and `entries` (the missing entries)
for the Hetzner jobs. With `builder` everything is as before.

**The jobs (VIVADO_HOST=hetzner, an entry missing).**
- `hz_start` (GitHub-hosted, 25 min; needs `dispatch`, `approve`): an App token (`apptoken.sh`: this repository, Administration: write);
  `vivado_server.py lease` takes this repository's server when it may be taken (§3 rules) — else the snapshot (`hcloud.sh image`; the step
  fails when it is gone), a registration token (`ghrunner.sh reg-token`, one hour, registers only), the user data
  (`ghrunner.sh runner-data` → `ci/ephemeral/user-data-runner.sh`), `hcloud.sh create` (CCX23 first, then CCX33; nbg1, fsn1; labels below),
  wait until running; then `vivado_server.py attach` waits for the runner online, checks that GitHub lists exactly its one label (else the
  registration is removed and the job fails) and records its id. A failed job deletes a server it made.
- `hz_vivado` (on the server's runner, `runs-on: [<its random label>]`, 90 min; no secret): `ci/ephemeral/vivado_build.sh` runs what the
  builder runs, `ci/bitstream.sh c64u` (every `designs/*/build.tcl`, XC7A50T) in `vivado-env:2024.1` (the snapshot's image, its ID checked),
  with the options of `ci/vivado.env`, the server's Vivado cache as `TRX_CACHE`, the builder's 8 threads (`general.maxThreads`;
  Vivado uses at most the CCX23's 4 cores whatever it says, "maximum of 4 CPUs" in the log; `EPH_VIVADO_THREADS` sets another); the cache entry `c64u-<key>` goes to the artifact `hetzner-bits`; a failed build's
  Vivado log and reports to `hetzner-vivado-failed`.
  - **Live log (D8).** The container runs in the background; `ci/ephemeral/vivado_follow.py` reads every `designs/<design>/build/vivado.log`
    as Vivado writes it and prints, flushed per line and behind the design's name, the progress lines: each step's command, end and time
    (synth_design, opt_design, place_design, phys_opt_design, route_design, write_bitstream), the phases (start lines), the tasks,
    synthesis' Start/Finished lines, every timing summary with WNS/TNS, the router's overlap counts, every ERROR and CRITICAL WARNING, and
    build.tcl's `===` lines; about 150 to 300 lines per design. It ends by itself one read after the container's client is gone (finished,
    failed or killed); the build gives it 15 s, then kills it. The whole log stays in the entry's `reports.tar.gz` and in the failed build's
    artifact.
  - **Parity build (D9).** When `ci/ephemeral/parity.txt` names a commit and its entry (`<sha> c64u-<key>`, a key the builder has
    published), the job first builds that commit's tree (`vivado_build.sh --parity`: fetched by its hash into a repository of its own) and
    `ci/ephemeral/vivado_parity.py` compares it with the builder's release (downloaded, SHA256SUMS checked): key, WNS, LUT/FF/BRAM/DSP and the
    configuration data after the sync word per design; parity allows 8 differing bytes in c64_basic (USR_ACCESS timestamp and CRC). The
    table goes to the summary, the entry and a failed tree's logs to the artifact `hetzner-parity`; nothing is published, and the verdict
    does not stop the commit's own build. Without the file nothing happens.
- `hz_publish` (GitHub-hosted, 20 min): an App token (`apptoken.sh`: trx64mc-builds, Contents: write); `ci/publish_bits.py` checks the entry (a name of this
  tree's `ci/keys.sh` and of the work order, `key`, `from` = this commit, one bitstream per design, timing met, plain files) and publishes it in
  the builder's form: tag and name `fw-bit-c64u-<key>`, a pre-release on the default branch, the body "Cache entry `c64u-<key>`, built from
  `<sha>` of the source repository. …", assets `*.bit`, `from`, `key`, `wns.txt`, `reports.tar.gz` (members mode 644, owner 0, time 0, name
  order), `SHA256SUMS` (every other asset, name order); draft first, every digest compared, then published. A release that exists is left.
- `bits` (as before) needs `hz_publish` as well, runs in the environment `bitstreams-hetzner` (no protection rule: the builder may be off;
  it holds no secret, as `bitstreams`) and fetches the release with `ci/fetch_bits.py` unchanged. With `builder` it waits at `bitstreams`.

**The server.** Labels: `purpose=gh-ephemeral`, `role=vivado-runner`, `repo=Jondalar.TRX64-Ultimate`, `rname`/`rlabel` (runner name and its
one label `viv-<24 hex>`), `rid` (runner id), `lease=<run id>-<attempt>` (the run that holds it), `leased=<epoch>` (the last take),
`state=closing` (while it is deleted). The user data: a power-off cap (360 min), sshd off, user `runner` in the group `docker` (as good as root:
the guards decide which jobs run there; no sudo), the Vivado cache `/var/lib/gh-vivado/cache` seeded from the snapshot's `/opt/trx-cache` and
kept for every build on the server, actions/runner 2.338.2 (SHA-256 checked) registered once with `--labels <label> --no-default-labels` as a
normal runner, a systemd service; the job-started hook fails every job that is not a `push` or `workflow_dispatch` run of this repository's
`pipeline.yml`, before its first step; cloud-init's copies of the user data are removed after the registration (Hetzner's metadata service
answers with it until the registration token expires). No Hetzner token on the server.

**The keeper** (`pipeline.yml` job `vivado_server`, GitHub-hosted, 350 min, `always()`, every run but a
fork's pull request, where the variable `EPH_APP_ID` is set; `vivado_server.py keep`): it
waits for its run's `hz_start` (when its run builds on Hetzner), holds the servers whose lease is its run and adopts those whose holder run
is over (lease = its run), sleeps to their next minute 55 and decides there: idle → runner registration removed, server deleted (the summary
gives the started hours and the cost); busy → kept to the next minute 55. It leaves a server a live run holds to that run's keeper. It ends
when it holds nothing and its start job is over, or hands over (D5). Its summary lists what is left ("No server of … is left").

**The rules** (`vivado_server.py`, constants at the top): a mark is created + 55 min + k hours. A run takes no server less than 3 min before
its next mark or less than 2 min after a mark (the keeper decides in the minute after it), none older than its cap less 75 min, none that is
not running, is closing, or whose runner is offline or never registered; it creates its own instead. Busy is: the runner runs a job, a job of
a live run waits for or runs on its label, or the last take is less than 3 min old; an offline runner is idle. Labels have no
compare-and-swap (PUT replaces all), so taking and closing keep apart in time: a take writes `lease`/`leased`, waits 5 s and reads again (a
closing server is left); a close writes `state=closing` at most 3 s after its read, waits 10 s, reads again and deletes only when nothing
changed and the server is still idle.

**The net.** `vivado-sweep.yml` (hourly, from `main`; by hand too; where `EPH_APP_ID` is set): deletes every idle server of this repository that no live run holds, and
runner registrations named `gh-vr-*` whose server is gone. Last: the server's power-off cap (an off server is still billed until deleted).

**Workflow rules.** `tools/check_workflows.py` rule 6 lists `matrix.yml` `hz_vivado` with its exact label expression; an exception in a
workflow a pull request can reach (a called one: its caller's triggers) must carry `(github.event_name == 'push' || github.event_name ==
'workflow_dispatch')` in its `if:` and no other mention of `pull_request` there (selftest: three faults). `ephemeral-a.yml`'s exception went.
New rule 9: a called workflow declares every secret it uses under `on.workflow_call.secrets`, and its caller passes each one (or `secrets:
inherit`); `pipeline.yml` passes `HCLOUD_TOKEN` and `EPH_APP_KEY` to `matrix.yml` by name (selftest: two faults, two passing forms).
No new action: the installation tokens come from `ci/ephemeral/apptoken.sh` (D7).

## 4. Checks

- `ci/ephemeral/test_dryrun.sh`: 119 checks, no network. The U27 part runs `vivado_server.py` against `--fake` worlds (a simulated Hetzner
  project, GitHub repository and clock): minute 55/115/175/235; reuse; no take 2 min before a mark (the guard is 3), none at minute 56, again at 58; no closing
  server, no offline runner; idle → deleted at 55 with its registration and "none left" in the summary; busy at 55 → deleted at 115; a server a
  newer run leased is left to it; hand-over only once Result is done; adoption; a take during a close wins; the sweep; attach refuses a runner
  with an extra label; the label rule (hz_vivado, the user data's `--no-default-labels`, runner-data refuses `self-hosted`/`X64`); the
  job-started hook (push, dispatch, tag pass; pull_request, pull_request_target, another workflow, another repository fail); the
  registration token only in its 600 file and its mask line; the App token (D7: the JWT's RS256 signature verified with the public half of a
  key made by the test, token and JWT only masked, the key nowhere; `vivado_server.py` mints once, keeps it, mints again after 45 min); no
  token in any log; the live log (the progress lines at once and only those, the design in front, a last line
  without newline, the end with the writer, also a killed one); the parity verdict (8 bytes of c64_basic pass; 9 bytes, another design's
  byte, WNS, LUTs, key, a missing bitstream fail). 35 negative controls: each check run on a copy with
  one planted fault (minute 60, no guards, a closing server taken, no decision window, a busy runner idle, a live run's server adopted, no
  or early hand-over, no adoption, no recheck wait, a held server swept, any labels attached, self-hosted on hz_vivado, default labels, the
  label refusal off, the hook open, the registration token or an API token printed, the JWT unmasked or signed with SHA-1, the App's key
  in the log, any App or registration token form taken, the minted token kept forever or printed, the follower without ERROR, buffered,
  endless, without the last line or unfiltered, the parity blind to 9 bytes, to WNS or to the key) must fail, and does.
- `ci/test_builds.py` (in `ci/lint.sh tree`): `order.py` with `ORDER_HOST=hetzner` (empty builder order, `entries`), an unknown host refused;
  `publish_bits.py` against the fake GitHub API: the release in the builder's form (tag, name, body, pre-release, branch, assets,
  `reports.tar.gz` members, `SHA256SUMS`), `fetch_bits.py` takes it; a foreign entry, a `from` of another commit, a missing bitstream,
  negative WNS, a link, no token: refused and nothing published; a published release left.
- `ci/lint.sh tree` green on the Mac (workflow lint with the new selftest, shellcheck, ruff, keys, public tree).

## 5. Cost

Hetzner (net, the API's prices in nbg1 on 2026-11-25, U20 §6 "F-b"): CCX23 EUR 0.1378 and CCX33 EUR 0.2219 per started hour. The build
has grown since F-b (11-25: all three designs 12:34 on a CCX23): e50aee6's c64_basic needs two place/route passes, Vivado's time 56:23 on
the CCX23 against 37:16 on the builder (ddr2_test 1:19, hdmi_test 0:59); the job about 60 min. So a build on a new server crosses its
minute 55 and the server is billed two hours (EUR 0.28); a second build in that window adds nothing. The first real day: one server, two
started hours, EUR 0.2756 (§7). A CCX33 was 1.3 times faster in F-b, at 1.6 times the price (not measured with today's design).
The snapshot: EUR 0.14 a month (9.88 GB). The keeper and the other GitHub-hosted jobs cost nothing (public repository). The dedicated vCPU
limit of the project is 8: two CCX23 (TRX64-Ultimate and Kawari) fit; F-b's servers count too.

## 6. For Alex

1. GitHub App `trx64-hetzner-vivado` → Permissions → Repository permissions → **Variables: Read and write**, then accept the new permission
   for the installation (Settings → Applications). Without it the switch workflow fails with that hint; the pipeline does not need it.
2. After the merge to `main`: Actions → "Vivado: Builder oder Hetzner" → Run workflow → `builder` or `hetzner`. Before it: `gh variable set
   VIVADO_HOST --body builder` (or `hetzner`) `-R Jondalar/TRX64-Ultimate`.
3. The secret `RUNNER_REG_TOKEN` (expires 2026-12-02) can be deleted: nothing uses it.
4. A server by hand: `HCLOUD_TOKEN=… ci/ephemeral/hcloud.sh list --selector purpose=gh-ephemeral,role=vivado-runner`; delete one with
   `hcloud.sh delete --id ID` (and its runner registration in Settings → Actions → Runners).

## 7. History

- 2026-12-01: built (D1-D6), tests and lint green on the Mac; c5c8021 pushed with `VIVADO_HOST=hetzner`. Run 46672752505: startup failure,
  `actions/create-github-app-token` is not on the repository's action allowlist → D7 (`apptoken.sh`).
- 2026-12-01: db7b4fe (D7). Run 46673922522: `hz_start` failed at its first step, `EPH_APP_KEY` empty: a called workflow sees only the
  secrets its caller passes, and `pipeline.yml` passed none → `matrix.yml` declares `HCLOUD_TOKEN` and `EPH_APP_KEY`, `pipeline.yml` passes
  them; `tools/check_workflows.py` rule 9 checks both sides. No server was made.
- 2026-12-01: 4210b8f. Run 46674588049: `hz_start` got the installation token (HTTP 201) but `apptoken.sh` refused its form (it wanted
  `[A-Za-z0-9_]{20,}`; GitHub does not fix the form). Now: any printable ASCII without quote, backslash or blank, the length in the log;
  test with a longer dotted form and three refused ones. No server was made.
- 2026-12-01: 93cdfaa. Run 46675186370: the App token passed (390 characters, Administration: write), no server to take, the snapshot
  460825305 found; then `ghrunner.sh` refused the registration token's form (it wanted letters and digits, 20 to 100). Now: 20 to 4096
  printable ASCII characters without apostrophe, quote, backslash or blank (the user data quotes it in apostrophes). No server was made.
- 2026-12-01: bf5e619. Run 46675690374: the Hetzner path ran. `hz_start` made server 178521092 (CCX23, nbg1) at 15:10:32 UTC: running
  after 32 s, runner online 85 s after the create request, exactly its one label. `hz_vivado` on it: the job-started hook admitted the push,
  the image ID matched, `ci/bitstream.sh c64u` for key `c64u-bc3a6b7d57b886f0` (the A/V fix f286b9e) with the snapshot's cache (105 entries,
  c64_core and gt_hdmi out of context from it), 4 threads: c64_basic failed in `place_design` after 6 min ("Placer failed with error: 'failed
  to commit all instances'", post-placement WNS -0.358 ns; BUFG insertion on `c64/sb_capture` skipped for a placement conflict). The
  environment is the builder's (F-b: the same placement on this CPU with 3 and 8 threads; the same image, options and scripts), so the
  failure is the design's: the builder's last c64_basic (run 46559760817, 7ae6396) met timing by +0.005 ns, f286b9e changes
  `designs/c64_basic/av_out.v`. `hz_publish` and `bits` skipped; the keeper holds the server to 16:05:32 UTC. A failed build kept only
  `ci/bitstream.sh`'s last lines (no shell on the server, the next checkout cleans): `hz_vivado` now uploads `designs/*/build/vivado.log`
  and `*.rpt` of a failed build as the artifact `hetzner-vivado-failed` (7 days). 65362f0 (docs only) started no run (`paths-ignore`).
- 2026-12-01: 6552e8f. Run 46679526421: the first run's keeper handed the server over at 15:29:19 UTC (a newer run of the branch queued, its
  Result done); the new run's keeper adopted it, `hz_start` took it again at 15:30 ("reused=true", runner online after 0 s, 22 s for the
  job). The same build failed the same way (post-placement WNS -0.358 ns, 'failed to commit all instances'); the artifact
  `hetzner-vivado-failed` now holds the whole log. Its threads: 4 here, and the builder's releases' logs say "maximum of 8 CPUs"
  (35b133af40eab0e3, and 0dce5fff4ef99009 of F-b, whose table said 3: corrected in U20). So the server now runs the builder's 8 threads.
- 2026-12-01: D8 (the live log) and D9 (parity): `ci/ephemeral/parity.txt` names e50aee6 and `c64u-35b133af40eab0e3`, the builder's
  release of run 46559760817 (c64_basic WNS +0.005 ns, 28,504 LUTs). 29a5fab, run 46684299220: the keeper adopted the server (its holder's
  run was over), `hz_start` took it again at 15:54; 8 threads on its 4 cores. The parity build (15:54-16:54, the live log in the step):

  | design | WNS Hetzner | WNS builder | LUT / FF / BRAM / DSP (both) | configuration data after the sync word |
  |---|---|---|---|---|
  | c64_basic | 0.005 | 0.005 | 28504 / 31396 / 64 / 34 | 8 bytes differ: USR_ACCESS timestamp (offsets 76-79) and its CRC |
  | ddr2_test | 2.995 | 2.995 | 2808 / 2974 / 0 / 6 | equal |
  | hdmi_test | none | none | 768 / 594 / 0 / 0 | equal |

  **Parity: yes** (D9): the server's Vivado places and routes the builder's way, both passes of c64_basic included. f286b9e's c64_basic
  then failed in `place_design` as before (16:54-17:04, the third time, 8 threads now): the failure is the design's (the TRX64U-FW session
  takes it; no RTL changed here). At 16:05:32 the server was busy (kept), at 17:05:49 idle: deleted, runner registration 25 removed,
  "2 started hours at EUR 0.1378 = EUR 0.2756 net"; the repository lists no runner. `parity.txt` removed after the run (the tool stays:
  without the file nothing happens); `hz_vivado` gets 150 min (a parity build and this design's own build took 70).
- 2026-12-01: d39685f (the TRX64U-FW session's 5b39924 cherry-picked: a failed placement is a failed pass in c64_basic's build.tcl), key
  `c64u-3db636b51bf15e4f`. Run 46699901713: no server left, a new one (178535744, CCX23, 17:10:58 UTC, running after 27 s, runner online
  after 50 s more); `hz_vivado` was cut at 17:19:28, inside `place_design`: "The runner has received a shutdown signal" (the service was
  stopped; the runner was online again a minute later). Not measured yet what stopped it (no shell on the server). Now: the user data
  switches off apt's daily timers and unattended-upgrades and sets needrestart to list only; `hz_vivado` prints the server's state first
  (uptime, apt timers, the runner service's start time and restarts, apt's history), so the next run shows what ran.
- 2026-12-01: 95302ae. Run 46702376841, **green end to end**. The keeper adopted 178535744 (its holder's run was over), `hz_start` took it
  (made with the old user data). Its state step showed the cause of the cut: `apt-daily-upgrade.timer` last ran 17:17:05 (catching up after
  the boot), `/usr/bin/unattended-upgrade` ran until after 17:22, the runner service was started again at 17:21:20: unattended-upgrades and
  needrestart stopped the runner mid-build. The new user data keeps both off on every new server. The build (17:24-18:04, 40 min; c64_basic
  Vivado 27:26; pass 1 `ExtraTimingOpt` failed placement as before, U23's fallback ran `AltSpreadLogic_high`, which placed and routed:
  its log `=== impl pass (AltSpreadLogic_high): WNS 0.050 ns`): c64_basic WNS +0.050 ns, 28,605 LUTs, 31,356 FFs, 64 BRAM, 34 DSP; ddr2_test 2.995 ns; hdmi_test
  none. `hz_publish` made `fw-bit-c64u-3db636b51bf15e4f` (pre-release, body and assets in the builder's form), `bits` fetched it, Result
  green. The keeper deleted the server at 18:06:16, 55 min after its creation: 1 started hour, EUR 0.1378; no runner left. Hetzner on
  2026-12-01 in all: two servers, three started hours, EUR 0.4134 net.
- 2026-12-23: issue #64 (enver-haase): a push in a fork ran the keeper, which failed for want of `HCLOUD_TOKEN` and turned the run red. The
  keeper and the sweep now ask `vars.EPH_APP_ID != ''` (Alex: the variable, not the repository's name): `hz_start` makes no server without
  it (`apptoken.sh`), so no server lacks a keeper for it, and a fork with its own Hetzner server gets both.
