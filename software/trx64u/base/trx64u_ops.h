// Operations and states of the TRX64U menu beyond the C64U's registers (trx64u_ops.cc), in the trx64u library (U18).
#ifndef TRX64U_OPS_H
#define TRX64U_OPS_H

#include <stdint.h>
#include "ops.h"

// ---- the handlers of the library's record: lib_trx64u.cc gives them their names and arguments
int fx_ui(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_io(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_power(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_drive_misc(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_dma_prg(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_dma_mount(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_dma_crt(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_dma_reu(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_dma_power_off(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_reu_load(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_reu_preload(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_insert_blank(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_swap(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_after_roms(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_kernal_rom(CoreCtx *c, const OpArgs &a, OpOut &o);      // U45 D3: the operations of the six ROM file rows, F3's "Set as ..." too (D4)
int op_set_basic_rom(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_char_rom(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_1541_rom(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_1571_rom(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_1581_rom(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_jiffy_kernal(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_jiffy_rom(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_jiffy_rom1571(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_set_jiffy_rom1581(CoreCtx *c, const OpArgs &a, OpOut &o);
int fx_romset(CoreCtx *c, const OpArgs &a, OpOut &o);              // U42: the apply of "ROM Set"
int op_unlink(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_load_kernal(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_run_disk(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_save_mp3(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_load_mp3(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_pause_toggle(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_clear_reboot(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_save_ram(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_save_reu(CoreCtx *c, const OpArgs &a, OpOut &o);
int op_save_cart(CoreCtx *c, const OpArgs &a, OpOut &o);
const char *state_mp3_a(CoreCtx *c);
const char *state_mp3_b(CoreCtx *c);
const char *state_mp3_c(CoreCtx *c);
const char *state_mp3_d(CoreCtx *c);
const char *state_nomp3_a(CoreCtx *c);
const char *state_nomp3_b(CoreCtx *c);
const char *state_nomp3_c(CoreCtx *c);
const char *state_nomp3_d(CoreCtx *c);
const char *state_reu_on(CoreCtx *c);
const char *state_port_taken(CoreCtx *c);
const char *state_cartridge(CoreCtx *c);
const char *state_cartridge_path(CoreCtx *c);
const char *state_jiffy(CoreCtx *c);                               // U42
const char *state_jiffy_std(CoreCtx *c);
const char *state_pause_label(CoreCtx *c);
const char *state_machine(CoreCtx *c);
const char *state_suggest_ram(CoreCtx *c);
const char *state_suggest_reu(CoreCtx *c);
const char *state_suggest_cart(CoreCtx *c);
const char *state_suggest_tw(CoreCtx *c);
const char *state_suggest_ring(CoreCtx *c);

// The machine's side of the command interface (trxuci_api.h UciHooks), handed to uci.start by the start hook (lib_trx64u.cc).
struct UciHooks;
const struct UciHooks *trx64u_uci_hooks(void);

// ---- what the C64 descriptor's code (c64core.cc: its program and cartridge runs, its ROM put operations) calls
void trx64u_load_assoc_cfg(CoreCtx *c, const char *path, bool usr_too);   // the .cfg (a PRG: or .usr) beside a file, loaded before it runs

// Every KERNAL image c64.put_kernal puts into the aperture (the fast reset patch is made against that copy).
void trx64u_kernal_put(CoreCtx *c, const uint8_t *data, uint32_t n);

#endif
