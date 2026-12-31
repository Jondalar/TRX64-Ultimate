// The C64U's own hardware configuration, written by the trx64u library (T104.2 UI, Alex 2026-10-28 decision 5; U18: the library, not the core application):
// video, audio mixer, SID sockets and addressing, joystick, turbo, serial bus, LEDs, power. Gideon's U64Config::effectuate_settings() reads a settings store
// and writes the registers of the U64 block; this is the same sequence reading the core's settings (the core's .cfg, the menu.toml groups video, audio, sid,
// input, expert).
//
// One operation per group, each takes the setting's value (ignored: the group is written as a whole, as Gideon's effectuate does, so a value changed by
// REST, by the menu or at the start gives the same registers). PROVENANCE: TRX64U-MultiCore vendor/gideon/software/u64/u64_config.cc (Gideon Zweijtzer, GPL-3.0), the
// register sequences and tables of its effectuate_settings functions; the keys are the item names of its stores.
#ifndef TRX64U_U64CFG_H
#define TRX64U_U64CFG_H

#include <stdint.h>
#include "ops.h"

// ---- the handlers of the library's record: lib_trx64u.cc gives them their names and arguments
int fx_video(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_audio(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_sid(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_fsid(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_chip(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_arm_read1(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_arm_read2(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_fsid_q10(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_fsid_q11(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_fsid_q20(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_fsid_q21(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_misc(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_palette_apply(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_palette_default(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_power_off(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_power_cycle(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_pad_mode(CoreCtx *c, const OpArgs &a, OpOut &o);         // U26: c64.pad_mode, "USB Controller Mode"
int op_pad_port(CoreCtx *c, const OpArgs &a, OpOut &o);         // U26: c64.pad_port, "USB Controller Port" (the base's pad.port, then the mode)
int op_pad_pace(CoreCtx *c, const OpArgs &a, OpOut &o);         // U26: c64.pad_pace, menu.toml [poll] (the base's pad.poll, the mouse)
const char *state_palette(CoreCtx *c);
const char *state_palettes(CoreCtx *c);
const char *state_sid1(CoreCtx *c);
const char *state_sid2(CoreCtx *c);
const char *state_s1_swin(CoreCtx *c);
const char *state_s2_swin(CoreCtx *c);
const char *state_s1_arm(CoreCtx *c);
const char *state_s2_arm(CoreCtx *c);
const char *state_s1_pd(CoreCtx *c);
const char *state_s2_pd(CoreCtx *c);
const char *state_s1_kick(CoreCtx *c);
const char *state_s2_kick(CoreCtx *c);
const char *state_s1_noarm(CoreCtx *c);
const char *state_s2_noarm(CoreCtx *c);
const char *state_s1_armver(CoreCtx *c);
const char *state_s2_armver(CoreCtx *c);
const char *state_fsid1_uid(CoreCtx *c);
const char *state_fsid2_uid(CoreCtx *c);
const char *state_fsid1_rev(CoreCtx *c);
const char *state_fsid2_rev(CoreCtx *c);
const char *state_fsid1_none(CoreCtx *c);
const char *state_fsid2_none(CoreCtx *c);
const char *state_fsid1_new(CoreCtx *c);
const char *state_fsid2_new(CoreCtx *c);
const char *state_sid_map0(CoreCtx *c);
const char *state_sid_map1(CoreCtx *c);
const char *state_sid_map2(CoreCtx *c);
const char *state_sid_map3(CoreCtx *c);

// U56: a SIDKick in a SID socket. _hold(true) before the machine is held in RESET, _hold(false) when a hold did not come about; _release in the release hook,
// before RESET goes up; _poll from c64.service writes the chip's mode after a reset. A task that holds the core lock.
void u64cfg_sock_hold(bool on);
void u64cfg_sock_release(void);
void u64cfg_kick_poll(void);

// The mute of the SIDs and the speaker (U47, issue #58): silent while any holder holds it, the settings' gains once none does (u64cfg.cc). The freeze
// holds it from the core hook freeze_start to menu_closed (lib_trx64u.cc), the ring's scrub through the operation u64.mute_sids (ring.cc scrub_hold).
// u64cfg_mute_init makes the mutex that orders the holders (the init hook, c64core.cc). Any task.
#define U64_MUTE_FREEZE 1u
#define U64_MUTE_SCRUB 2u
void u64cfg_mute_init(void);
void u64cfg_mute(unsigned holder, bool on);
int op_mute_sids(CoreCtx *c, const OpArgs &a, OpOut &o);
// T228 R21 (FW u64_config.cc:1277-1283): CTRL+P / CTRL+N held at power-on = PAL / NTSC for this start only (the setting is overridden, never stored). Once per
// start; the init hook calls it (c64core.cc).
void u64cfg_power_on_keys(void);

// The command interface's palette and SID map commands (the export "uci" through UciHooks): what 0 reads the 16 colours, 1 sets all, 2 sets colour idx from
// rgb[0], 3 resets; the SID map bytes. The core hook menu_video reads the 16 colours with 0 for the ring library's Timewarp bar (lib_trx64u.cc).
void u64cfg_palette(int what, uint8_t idx, uint8_t (*rgb)[3]);
// Makes the palette in force the source of the colours the base paints the stopped machine's picture in (api->overlay->still_palette), once the base takes
// it; until then each call tries again. Any task; the core's service poll and the hook menu_video call it.
void u64cfg_still_palette(void);
int u64cfg_sid_map(uint8_t *data);

// Which SID sits in a socket (the last detection, 0 none, 1 6581, 2 8580, ...) and the names for the screen.
const char *u64cfg_sid_type_name(int type);

#endif
