# 72. trx64u is built for the XC7A100T too, and Vivado runs on Hetzner only

Date: 2026-12-27

Status: Accepted (supersedes the 100T part of [ADR-0015](0015-no-100t-no-public-release.md))

## Context

MultiCore 0.4.0 is the first host for boards with the XC7A100T (C64C Ultimate, C77). Our Vivado builds have run on a rented Hetzner server since
2026-12-01, with our own builder as the fallback.

## Decision

Alex 2026-12-27: "ab jetzt bauen wir auch für 100T", and no work on the builder any more. One commit gives two bitstreams and one release with
`trx64u.cor` (XC7A50T) and `trx64u_100T.cor` (XC7A100T). The builder is taken out of the pipeline; there is no switch.

## Consequences

A gateware change builds twice, one after the other on one server. A change of the software alone still builds no gateware. No 100T board is here: the
100T file is checked by its timing and in the emulator only, until somebody has run it on a board.

## Links

- [U54](../specs/U54-both-fpga-parts.md), [T53](../specs/T53-ue2-build.md), [U27](../specs/U27-vivado-hetzner-switch.md)
