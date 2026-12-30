# U54: trx64u for both FPGA parts, Vivado on Hetzner only

**Status:** built 2026-12-27, CI green with both parts 2026-12-28; a board test on an XC7A100T is open (§5).
**Decision:** [ADR-0072](../adr/0072-both-fpga-parts-vivado-on-hetzner.md). Takes up [T53](T53-ue2-build.md), replaces the switch of
[U27](U27-vivado-hetzner-switch.md) D1.

## 1. What comes out

| File | Part | IDCODE | FPGA type |
|---|---|---|---|
| `trx64u.cor` | XC7A50T | 0362C093 | 2 |
| `trx64u_100T.cor` | XC7A100T | 03631093 | 3 |

Both hold the same app, description, icon and sub-app; only the bitstream and the manifest differ. On the card the file is always named `trx64u.cor`;
the host refuses one for the other part.

## 2. The bitstreams

- `ci/bitstream.sh c64u` builds every design for the XC7A50T, `c64u_100t` builds `designs/c64_basic` for the XC7A100T (`TRX_PART`, `TRX_BUILD=build_100t`).
  `ddr2_test` and `hdmi_test` are test designs and stay with the 50T.
- `ci/keys.sh` prints two entries, `c64u-<key>` and `c64u_100t-<key>`. The part is in the key. The 50T's key did not change with this work, so its
  bitstream was not built again.
- The design is unchanged. The pins are the same on both parts (T53 §2).
- The build stops when Vivado reports a constraint on a site the part does not have (Vivado itself only warns).

## 3. The pipeline

- Vivado runs on a rented Hetzner server or not at all: not for a fork's pull request (U43), and not in a repository without the variable
  `EPH_APP_ID` (a fork builds on its own machine). The builder, its work order, the environment `bitstreams` and the workflow
  "Vivado: Builder oder Hetzner" are gone from the pipeline.
- `hz_vivado` builds the 50T first, then the 100T on the same server, only what is missing. Each entry is its own artifact, and `hz_publish` publishes
  what is there: a 100T build that fails does not cost the finished 50T. The run is red then, and no `.cor` is packed.
- Times: the job may take 260 min, the server powers itself off after 540 min, and a run takes no server older than 540 - 265 min.
- The core lane links the app once and packs both files (`pack_cor.sh --bit --bit-100t`). `software/trx64u/tools/cor_part.py` lets SDK 0.8.1's
  `cor_pack.py`, which knows the 50T only, pack and check the 100T; an SDK that knows both parts is used as it is.
- The emulator lane starts both files, each with its FPGA type.
- The pre-release and the release hold both files; `tools/release_trx64u.sh` refuses a pair whose apps differ or whose parts are swapped.
  `registry.yml` calls a version of the registry's workflow that knows both parts.
- The Gitea workflows are the archive; they start by hand only.

## 4. Checked

- `ci/lint.sh tree`, `ci/test_builds.py` (both entries; one missing; swapped and unequal `.cor` pairs refused), `ci/ephemeral/test_dryrun.sh`.
- Both `.cor` files in ue2emu, the 100T's with FPGA type 3 and a stand-in bitstream (the 50T's with the 100T's part name and IDCODE): each app starts
  and registers the 441 operations and states of the list. The emulator does not run the bitstream.

- The first XC7A100T build of today's gateware (run 52188396388, 2026-12-28, 14 min on Hetzner, release `fw-bit-c64u_100t-9b98ce89e56a88e6`): timing met in the
  first pass, WNS +0.082 ns, WHS +0.053 ns; 28,975 LUTs (45.7 %), 64 block RAMs (47.4 %), 34 DSPs. Both real `.cor` files passed the emulator lane.

## 5. Open

- A board test on an XC7A100T. There is none here.
