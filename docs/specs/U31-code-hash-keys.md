# U31 — CI keys hash code only: a comment never starts a build, a simulation or a bench

**Status:** 🔨 built 2026-12-05 on branch `ci-codehash` (from `integration` 5616359): MultiCore's T215 normaliser, the keys and the
"changed" decisions on it, the libraries on every machine that makes a key; proofs 1-3 green (§4); CI run 47523772526 green (0c96563,
new key `c64u-4460a69eb7947d00` built once on Hetzner, WNS +0.033 ns, §4). Merged into `integration` 2026-12-05 (PR #23, Alex); its first
integration run 47535706668 ran every bench once, green. On `main` (PR #28, 20e62b36, v0.4.0, 2026-12-08) without the builder's
key-code list (§5): a `VIVADO_HOST=builder` run fails until that list has `ci/code_hash.py`; `VIVADO_HOST` is `hetzner`.
**Repo:** TRX64-Ultimate: `ci/code_hash.py`, `ci/test_code_hash.py`, `ci/install_codehash.sh`, `ci/codehash-requirements.txt` (new, from
MultiCore); `ci/lib.sh` (`tree_key`, `files_key`), `ci/lane.sh` (`differs`), `ci/dispatch.py`; `ci/ephemeral/codehash.sh` (new),
`ci/ephemeral/vivado_build.sh`, `ci/ephemeral/vivado.sh`; `.github/workflows/matrix.yml` (`hz_publish`), `ephemeral-b.yml` (`report`);
`ci/lint.sh`; comments in `ci/sims.sh`, `ci/sims.deps`, `ci/bootstate.sh`, `ci/bitstream.sh`.
**Number:** U31 (registry: the TODO table in `TODO.md`). **Port of:** TRX64U-MultiCore T215 (`docs/specs/T215-ci-hash-code-only.md`
there; commits e99bbe0fb, 7737ff284, 7cac8ed17, 9924f1449, 235e4c7ea, e4d6b538c, 701955634).

## 1. Origin

Alex, 2026-12-05: "Kommentare sollten GAR KEINE Builds, keine Simulationen UND keine Benches starten." Approved the same day, to be
built completely.

Before U31 every content key hashed raw bytes: `tree_key` (the bitstream key `c64u-<K>`) the git blob ids of `git ls-files -s`,
`files_key` (the bench keys of `ci/sims.sh`, the boot-state keys of `ci/bootstate.sh`) `git hash-object` of the working tree. A comment
in a `.v`, `.vhd` or `.xdc` moved the bitstream key, so Vivado ran (about an hour on Hetzner), and moved the bench keys, so the benches
ran again. `ci/lane.sh` (`differs`) and `ci/dispatch.py` (the count of changed files) asked `git diff`, which sees every byte.

MultiCore solved the same problem in T215 (Alex there, 2026-11-12: "The hash should only concern code. Always."). U31 takes that code.

## 2. Decisions

- **D1 (Alex 2026-12-05):** a comment starts nothing: no Vivado run, no bench, no boot. A documentation file starts nothing either
  (MultiCore's rule of 2026-11-15, `is_doc`: `FROM`, `*.md`, `README*`, `PROVENANCE*`, `LICENSE*`/`LICENCE*`, `COPYING*`; README or
  LICENSE with a code extension, such as `README.v`, stays code).
- **D2:** one normaliser for keys and "changed": `ci/code_hash.py`, MultiCore's, its normalising part byte for byte (tree-sitter 0.26.1,
  tree-sitter-language-pack 1.23.1, `ci/codehash-requirements.txt`). The two repositories hash alike; an upgrade of the pins changes keys
  in both and is decided with Alex and MultiCore.
- **D3 (MultiCore's behaviour, kept):** every comment node of the parse is cut; a comment that carries a tool directive (`synthesis`,
  `synopsys`, `pragma`, `translate_off/on`, `xilinx`, `lint_off/on`, `verilator`, `full_case`, `parallel_case`, `coverage`, `vivado`,
  `cadence`, `coding:` ...) is a token and is never cut. A file of a type without a grammar (`.mem`, `.bin`, `.patch`, `.txt` ...) is
  hashed as it is. A parse that cannot be trusted (the text without its comments does not parse to the same tokens; errors in Tcl, bash,
  python, toml) hashes the file raw and logs it: such a file's comments still move keys (the safe side).
- **D4 fail-closed:** `ci/lib.sh` runs `code_hash.py check` before every key; without the pinned libraries there is no key (exit 2,
  never a silent raw hash). Every stage inside `tree_key`/`files_key` ends in its own `|| exit 1`. `code_hash.py changed` checks the
  install the same way; `differs` and the dispatcher are red when it fails, never "unchanged".
- **D5 switches:** `CODE_HASH=raw` turns the normalising off (documentation files still drop out); `CODE_HASH_DOCS=keep` puts them
  back. Both together give the keys as they were before U31, bit for bit (§4, proof h).
- **D6 "changed" by code:** `ci/code_hash.py changed BASE HEAD -- <pathspecs>` (new here; MultiCore asks the same in `ci/plan.py`
  `code_differs`): git names the candidates (`--no-renames`), a documentation file never counts, an added or deleted file, a mode change
  (the keys hash the mode) and a moved submodule always count, a blob counts when its normalised content differs. `ci/lane.sh`
  `differs` (core lane step 3: gateware, TOML A, app) and the dispatcher's count (`plan.json` `changed`, the summary) use it, so "the
  gateware changed: yes" means a new key.
- **D7 where the libraries come from** (every machine that makes a key):

  | Where | Python | Libraries |
  |---|---|---|
  | GitHub jobs in `trx64u-build@sha256:706a976b…` (dispatch, bits, core, prerelease) | 3.10 | the image's `/opt/codehash` (`CODE_HASH_LIBS` set by the image) |
  | GitHub jobs in `trx64u-sim@sha256:3e366a08…` (lint, sims, nightly) | 3.12 | the image's system install, grammars in `/opt/tslp-grammars` |
  | Hetzner server, `vivado-env:2024.1` (hz_vivado: `ci/keys.sh` and `ci/bitstream.sh`; ephemeral-b `work`) | 3.10 | `/opt/codehash` copied out of the trx64u-build image by its digest (`ci/ephemeral/codehash.sh`), mounted, checked in the image before the build |
  | GitHub-hosted jobs without an image (matrix `hz_publish`, ephemeral-b `report`) | runner's | `ci/install_codehash.sh "$RUNNER_TEMP/codehash"` |
  | The builder (FW row: `ci/bitstream.sh c64u` in vivado-env, `/cache` mounted) | 3.10 | MultiCore's `/cache/multicore/pylibs-cp310` (code_hash.py's default), on loan |

  The two images are MultiCore's, by the digests MultiCore's main uses; both carry the pins (read from the registry: the build image's
  history runs `install_codehash.sh /opt/codehash`, the sim image's `pip3 install tree-sitter==0.26.1 tree-sitter-language-pack==1.23.1`).
  No image change here. `ci/lint.sh` checks that every trx64u-build digest of the workflows equals the one in `ci/ephemeral/codehash.sh`.
- **D8 no key migration:** MultiCore's `ci/key_alias.sh` is not taken. It copies cache directories on the builder from the old key to
  the new one. Our cache of a bitstream is the release `fw-bit-c64u-<key>` in `Jondalar/trx64mc-builds`: immutable, published only by CI
  after `ci/publish_bits.py` checked the entry (its `key` file is the entry's key, its `from` this commit, every bitstream, timing met),
  so an alias release would hold a `key` and a `from` of another build and is refused by design; GitHub's cache `bit-<entry>` is filled
  from the release. So the new key costs one Vivado run, once (`c64u-99e88288ab52aed9` -> `c64u-4460a69eb7947d00` for the same RTL), and
  that run is a fresh timing proof. The bench markers and boot states are not migrated either (as in MultiCore): every bench key moves
  once (49 of 49, §4), so the first sims run after the switch (the merge into `integration`, tier 2) runs every bench once.

## 3. What was taken from MultiCore, and what not

- **Taken:** `ci/code_hash.py` (normaliser, `is_doc`, `index`, `hash-paths`, `keep`, `sha256`, `check`, `show`), `ci/test_code_hash.py`
  (cases a-k), `ci/install_codehash.sh`, `ci/codehash-requirements.txt`; `tree_key`/`files_key` in MultiCore's form (check first, the
  body into a file, every stage `|| exit 1`, `keep` before `hash-paths`).
- **Adapted:** `code_hash.py` gained `changed` (D6) and our header; `test_code_hash.py` case g reads our `cores/icepi/T65/T65_ALU.vhd`
  (`-- pragma translate_off`), case l (new) tests `changed`; `install_codehash.sh` wants DIR (MultiCore's default is its builder
  directory) and runs `python3 -m pip`.
- **Not taken:** MultiCore's `tree_key` excludes `cores/*/logo/**` and `cores/*/app/**` and hashes a `find` list of `vendor/gideon`
  (fpga, simulation and four files): MultiCore-only. Our `GATEWARE_SPECS` already name `vendor/gideon` by pathspec, with
  `VENDOR.md` and `software/io/audio` excluded; the exclude of `VENDOR.md` stays although `is_doc` drops it too, so that
  `CODE_HASH=raw CODE_HASH_DOCS=keep` reproduces the old key. `ci/key_alias.sh`: D8. `ci/test_key_failstop.sh` (MultiCore's test of
  the `|| exit 1` stages with a fake `code_hash.py`): not taken; the fail-closed path is shown in §4 (no install: no key, red lane).
  MultiCore's `ci/plan.py` (`is_noncode`, `changed_names`): we have no plan.py; `changed` covers our two questions. There is no
  content key over the application here (the core lane builds `trx64u` on every push), so there was none to normalise (U32 step 1 names
  "app" among the keys: nothing to do for it in U31).

## 4. Checks

Local checks on a Mac (Python 3.12, the pins installed by `ci/install_codehash.sh` into a scratch directory, never system-wide).

1. **Self-test:** `python3 -I ci/test_code_hash.py`: 0 failed (cases a-k of MultiCore, g on our `T65_ALU.vhd`, l for `changed`).
   `ci/lint.sh tree` green locally (with the two new checks: the self-test, one trx64u-build digest).
2. **Key negative controls** (scratch clone of the branch, one commit per case, `ci/keys.sh` and all 49 bench keys of `ci/sims.txt`
   with the tree's own `ci/sims.sh` functions): base `219da28`, key `c64u-4460a69eb7947d00`.

   | Commit (from) | Edit | Gateware key | Bench keys moved (of 49) |
   |---|---|---|---|
   | C1 (base) | comments only: in `designs/c64_basic/top.v`, `uci_unit.vhd`, `pins.xdc` one new comment line and one edited comment each | **same** | **0** |
   | C2 (C1) | one token: `top.v` `CIA_PWR_EN 1'b1` -> `1'b0` | moved | 3 (`statebus ultsys ring_core`: the whole-tree benches) |
   | C2 (C1) | one token: `uci_unit.vhd` `io_read <= '0'` -> `'1'` | moved | 8 (`uci uci_core dma_bus eth input` + the 3) |
   | C2 (C1) | one token: `pins.xdc` `LVCMOS18` -> `LVCMOS33` | moved | 3 |
   | C3 (C1) | the text of `-- pragma translate_off` in `cores/icepi/T65/T65_ALU.vhd` edited | moved | 10 (the T65 readers + the 3) |
   | C3 (C1) | that `translate_off` line removed | moved | 10 |
   | C4 (C1) | documentation only: `cores/icepi/ORIGIN.md`, `vendor/gideon/VENDOR.md`, `cores/icepi/hdmi/LICENSE-MIT` edited, a new `designs/c64_basic/README.md` | **same** | **0** |

   Tcl/XDC, measured on the way: a comment is a comment only where a command may start. `set_property ... ;# text` is cut to
   `set_property ... ;`, so **adding** such a trailing comment adds the `;` token and moves the key (C1t); editing the text of one that is
   there moves nothing (key and the 49 bench keys equal to C1t's). A `#` after a command without `;` is no comment at all: Tcl reads it as
   arguments, the normaliser keeps it, the key moves (C1x). Our `.xdc` files carry no trailing comments today.
   The digest check of `ci/lint.sh` fails when one workflow's or `codehash.sh`'s trx64u-build digest differs (negative control).
3. **"changed"** (same commits; `code_hash.py changed` over `GATEWARE_SPECS`, `ci/dispatch.py` with `BASE_SHA`, `ci/lane.sh core:trx64u
   changed`): C1 and C4 (comments only, documentation only): `changed` lists nothing,
   the dispatcher counts `changed=0`, the lane says "the gateware: no, its TOML A: no, the app: no". Every C2/C3 case: `changed` names the
   one file, `changed=1`, "the gateware: yes". `test_code_hash.py` case l covers add, delete, mode, pathspec and a bad revision.
- **h, the old keys:** old `ci/lib.sh` (5616359) against the new one with `CODE_HASH=raw CODE_HASH_DOCS=keep`, same tree: gateware key
  `99e88288ab52aed9` both (the released `fw-bit-c64u-99e88288ab52aed9`), 49 of 49 bench keys equal. Normalised: `4460a69eb7947d00`, 49 of
  49 bench keys moved (once).
- **Fail-closed:** with `CODE_HASH_LIBS` pointing nowhere, `code_hash.py check` and `changed` exit 2 with the message, `ci/keys.sh`
  exits 1 with it, `ci/lane.sh core:trx64u changed` is red ("LANE RED ... failed"), `files_key` prints no key. A fake `code_hash.py` that
  fails one stage (`index`, `hash-paths`, `keep`) gives no key from the function that runs that stage (exit 1, nothing printed).
- **Coverage of the gateware key:** 413 tracked files, 12 documentation files dropped, 349 parsed; 8 of those hash raw (the cut does not
  re-parse to the same tokens or Tcl errors: `tools/vivado_lib.tcl`, `designs/c64_basic/build.tcl`, `hdmi_enc/packet_picker.sv`,
  `vicii-kawari` `sprites.v`, `registers_scaled.v`, `common.vh`, `c64_redip_sid/sid_multi.sv`, `reDIP-CIA` `cia_control.sv`): a comment
  there still moves the key. Time: `ci/keys.sh` 2 s, all 49 bench keys 30 s (Mac).
- **CI:** GitHub run 47523772526 (0c96563, branch push: no sims): every job green. The dispatcher (trx64u-build, Python 3.10) named
  `c64u-4460a69eb7947d00`, the key of the Mac (Python 3.12, arm64): the key does not depend on the platform. Lint tree (trx64u-sim, 3.12):
  the self-test and the digest check green. Hetzner: `codehash.sh` copied `/opt/codehash` and checked it in vivado-env:2024.1, `ci/keys.sh`
  in the image and `ci/bitstream.sh` both gave `4460a69eb7947d00` (the same 8 raw-hashed files logged); Vivado ran once for the new key
  (110 min, third pass `ExtraNetDelay_high`): c64_basic **WNS +0.033 ns** (the WNS of the same RTL under the old key, U29 D9), ddr2_test
  +2.995 ns, 28,564 Slice LUTs (87.62 %). `hz_publish` installed the pins on the hosted runner (`ci/install_codehash.sh`) and published
  `fw-bit-c64u-4460a69eb7947d00`; the bitstream lane fetched it, the core lane and the emulator test green.

## 5. Open

- **The builder's key code (FW row):** the builder (`trx64mc-builder`) runs `ci/keys.sh` with the files its list `pull/keycode-fw.txt`
  names (`ci/keys.sh`, `ci/lib.sh`) from our trusted ref `main`. U31 is on `main` (2026-12-08), so `ci/lib.sh` calls `ci/code_hash.py`, which that
  list lacks: the builder's key run fails (`builder/order` error) until the list gains `ci/code_hash.py` (and `ci/codehash-requirements.txt`,
  as MultiCore's list has), or `FW_KEYCODE_LIST` names such a list. Between the merge into `integration` and `main`, a builder build
  (`VIVADO_HOST=builder`) of an `integration` commit computes the old raw key with `main`'s code against the work order's normalised one:
  key drift, nothing built. Today `VIVADO_HOST` is `hetzner`, which does not involve the builder. That repository is not ours to change
  here; MultiCore/Alex.
- The Gitea workflows (`.gitea/workflows`, run by hand only, U20 E) use images without these libraries except where `/cache/multicore`
  serves them; not checked.
- The first sims run after the switch runs every bench once (D8).

## 6. History

- **2026-12-05:** built on `ci-codehash` after Alex's decision; proofs 1-3 and h on a Mac.
- **2026-12-05:** CI run 47523772526 green; the new key built once on Hetzner (WNS +0.033 ns). Waits for Alex's merge; the builder's
  key-code list (§5) before `main`.
- **2026-12-05:** merged into `integration` (PR #23, Alex); run 47535706668 green (every bench once, the new keys).
- **2026-12-08:** on `main` (PR #28, 20e62b36, v0.4.0) with the builder's key-code list still open (§5, named in PR #28);
  the `main` run 47990491689 and the tag run 47992000066 took the bitstream on the Hetzner path, not the builder.
