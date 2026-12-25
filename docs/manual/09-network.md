# 9. Network

> **Old state, no longer built.** This manual describes release 0.3.1, the stand-alone firmware with Gideon's
> application, installed with its own updater. TRX64 Ultimate now runs only as the core `trx64u` of
> [TRX64U-MultiCore](https://github.com/Jondalar/TRX64U-MultiCore): its menu is MultiCore's
> ([manual, 11.2](https://github.com/Jondalar/TRX64U-MultiCore/blob/main/docs/manual/11-cores.md#112-trx64-c64)),
> installing and updating are MultiCore's ([INSTALL.md](../../INSTALL.md)).

Wired Ethernet or Wi-Fi ([4. Settings](04-settings.md#network)). Each service can be switched off in
**Network Settings**; **Network Password** protects them.

| Service | Port | Use |
|---|---|---|
| REST API | HTTP 80 | Remote control, below |
| FTP | 21 (passive 51000-61000) | Files on all drives |
| Telnet | 23 | The menu in a terminal (Ultimate look) |
| DMA service | TCP 64 | Load and run programs, keyboard, reset: the protocol of the Ultimate's tools |
| Discovery | UDP 64 | Answers with product, versions and host name; on our bitstream also a `trx64` block (core, capabilities, board, and the monitor's RPC port) |
| Monitor | TCP 4312 | The monitor for C64RE ([6.](06-monitor.md)); served from the start, one connection at a time |
| Streams | UDP, multicast | Video and audio of the C64 ([3.](03-action-menu.md#streams)) |

## REST API

This is the API of release 0.3.1. The core `trx64u` has none of these routes but `/v1/info` (issue #69): they
answer 404. Programs drive `trx64u` over the RPC on TCP 4312 ([Connecting C64RE](06-monitor.md#connecting-c64re)).

All routes start with `/v1`. `GET /v1/help` lists them.

| Route | Methods | Effect |
|---|---|---|
| `/version`, `/info` | GET | Versions; `/info` has a `trx64` block on our bitstream |
| `/configs`, `/configs/{category}`, `/configs/{category}/{item}` | GET, PUT, POST | Read and change settings; POST uploads a `.cfg` |
| `/configs:save_to_flash`, `:load_from_flash`, `:reset_to_default` | PUT | As in the Configuration menu |
| `/machine:reset`, `:reboot`, `:pause`, `:resume`, `:poweroff`, `:menu_button` | PUT | Machine control |
| `/machine:readmem`, `:writemem` | GET, PUT/POST | C64 memory |
| `/machine:menu_screen` | GET | The menu's text while it is open |
| `/machine:input` | GET, POST | Keyboard and joystick input |
| `/machine:debugreg` | GET, PUT | The `$D7FF` debug register |
| `/runners:sidplay`, `:load_prg`, `:run_prg`, `:run_crt`, `:modplay` | PUT (file on the machine), POST (upload) | Play or run a file |
| `/drives`, `/drives/{drive}:mount`, `:remove`, `:reset`, `:on`, `:off`, `:unlink`, `:load_rom`, `:set_mode` | GET, PUT, POST | Drive A |
| `/files/{path}:info`, `:create_d64`, `:create_d71`, `:create_d81`, `:create_dnp` | GET, PUT | Files and blank images |
| `/streams/{video\|audio}:start`, `:stop` | PUT | Streams |
| `/apps`, `/apps/{id}` | GET | Installed apps |
| `/apps/{id}:run`, `/apps:run_file` | PUT | Run an app (only actions its manifest allows; of the three here only `softboot` `run`) |
| `/timewarp:status`, `:frame` | GET | Timewarp ring state |
| `/timewarp:start`, `:stop`, `:rewind`, `:scrub`, `:scrubend` | PUT | Timewarp control |

`/machine:measure` exists but answers that the bitstream cannot measure the bus.
