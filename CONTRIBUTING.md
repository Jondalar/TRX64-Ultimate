# Contributing

TRX64 Ultimate is maintained by a very small team. These rules keep issues something we can actually
finish.

## How we work

- **An issue needs no fix.** Nobody can be expected to debug a bitstream, so a report we can reproduce
  is enough. A pull request is welcome, not required.
- **We group issues by topic and plan them**: when we look at them, and in which release the fix ships.
  A fix waits for its topic's turn.
- **There is no service level.** No response time, no fix time, no release date.
- **This is not Commodore's firmware and not Gideon Zweijtzer's.** It is a core of TRX64U-MultiCore, and
  installing MultiCore leaves their warranty ([README.md](README.md)). Report what happens in the core here,
  never to them; installing and updating go to [TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore/issues).

## Before you open an issue

- **Update to the current MultiCore release first** (it carries the current `trx64u.cor`) and try it again. If an open issue already covers it, comment
  there instead of opening another one.
- **One defect per issue.** Do not bundle findings, and do not add new ones to an issue that was closed
  after a fix. Open a new issue for each.
- **Read the manual for the function** ([MultiCore manual, 11.2](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/11-cores.md#112-trx64-c64)).
  What this core deliberately does differently is listed in the [README](README.md#compatibility) — no analog video, reDIP SID instead of UltiSID, no
  lighting, no internal I/O devices while a cartridge is active, and Gideon's unmodified application
  does not run on this bitstream. None of that is a defect.
- **Accuracy for its own sake is not a goal** ([what this core is for](README.md#what-this-core-is-for-and-what-it-is-not)). We do not take reports
  that a test program or a corner case differs from a real C64 when nothing we use the core for depends on it.
- **The machine has to run MultiCore with the core `trx64u`.** We cannot look at a fault on the stock firmware,
  nor on the old stand-alone firmware (0.3.1 and before).

## What an issue must contain

We take an issue only if we can reproduce it **end to end, exactly as you saw it**. If we cannot, we
close it and ask for what is missing. We do not fix half of an issue on a guess.

- **Release:** the version of `trx64u` (MultiCore's core list, or `GET /v1/info` on the board, e.g. `0.4.2`) and
  the MultiCore release it came with.
- **Board:** C64 Ultimate or Ultimate 64 Elite II.
- **The exact steps, from switching on**, one per line: menus, keys, files. A fault that needs a
  cartridge in the port, a drive or a network says so.
- **What you expected, and what happened.**
- **Photos or a short video of the screen**, showing the fault and the menu settings.
- **The media you used, by name only:** title, release, file name and sha256. We use our own copy.
- For the monitor or the RPC server: the request you sent and the answer you got, as text.
- **Acceptance criteria** we can check, numbered.

If you cannot share an input, say so. We will then decide whether the issue can be reproduced at all
before anyone starts on it.

## What must not go into an issue or a pull request

- **No ROMs**, no disk, tape or cartridge images, and nothing made from them: dumps, extracted payloads,
  listings. Name them and where they came from, that is all we need.
- **No firmware package of Commodore's or Gideon's**, and no part of one.

## Retests

We close an issue as soon as the fix is in `main`. Retest it with the release that carries the fix; if it
does not hold, reopen the issue and report only that. Anything new from a retest is a new issue.

## Pull requests

The work happens here on GitHub. Changes go from a feature branch to `integration`, and from there to `main`; only the
maintainer merges into `integration` and `main`. Open your pull request against `integration`.

- **CI runs on your pull request**, once the maintainer has approved the workflow run (every pull request from a fork needs that
  approval): lint and the benches, and the bitstream, core and emulator lanes when your change leaves the gateware as it is. A run
  from a fork builds no bitstream. Once the maintainer has read your change, they push your commit, unchanged and with you as its
  author, to a branch of this repository; that run builds the bitstream, and its checks show on your pull request because they belong
  to the same commit. You do not need Vivado for a software change.
- **The public-tree check** runs on every push and pull request (`tools/check_public_tree.py`): no internal host names, private
  addresses or paths, no personal mail addresses, no ROM bytes. Run it before you push, or let git run it for you with
  `git config core.hooksPath .githooks`.
- **Closed does not mean refused.** A refusal says so in words, with the reason.
- The specifications (`docs/specs`), the decisions (`docs/adr`) and the task list (`TODO.md`) are written by us, with the code they
  describe. Point the pull request at the spec it touches and describe the behaviour you want; we change the spec.
- The history before release 0.2.0 is not here, because it carries ROMs. Gideon's application is not
  in the tree and not built here; the bench ROMs are fetched by the benches themselves (`roms/README.md`).

The rules for the patch itself:

- One change per PR, with a link to its issue.
- **Gateware** (`designs/`, `cores/`): a change to VHDL or Verilog is only reviewable with a Vivado run
  behind it. Put the worst slack and the LUT count of your run in the PR
  ([BUILD.md](BUILD.md) has the build). A design that does not close timing does not go in.
- **Software**: the checks are `ci/lint.sh`, `ci/sims.sh` and, for `software/trx64u`, its `build.sh` and
  `pack_cor.sh`. Run what your change touches, and say in the PR which you ran and what came out.
- Add or adapt the simulation bench that fails without your change.
- Never make a check weaker so that it passes.
- A change that alters what the user sees updates [docs/manual](docs/manual/README.md) in the same PR.
- Our code is GPL-3.0-or-later; parts that keep their own licence are listed in
  [LICENSING.md](LICENSING.md). By opening a pull request you put your change under that licence.
