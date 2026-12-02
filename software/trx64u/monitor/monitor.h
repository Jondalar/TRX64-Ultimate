// The machine code monitor of F4 in the monitor library (U18 D5): trxmon's own engine and screen model (mon.c, mach.c, trxmon_ring.c, trace.c, trxmon_rpc.c, trxmon_ui.c, ...;
// ../trxmon, moved from the firmware fork by U20 A2: the only copy this tree builds, no longer one source with the firmware's) and the session the menu's monitor tab and the RPC clients share. monitor.cc
// gives trxmon what the firmware's app loader gave it, the trx table with the frame ring; lib_monitor.cc gives it the platform calls (time, files, settings)
// and registers the operations below. The verbs, their texts, the keys of the line editor and the rows are trxmon's; nothing of them is written here.
#ifndef TRX64U_MONITOR_H
#define TRX64U_MONITOR_H

#include <stdint.h>

// The monitor's screen wants the session (the textgrid's enter, a key, mon.run; lib_monitor.cc): the poll's next pass starts it (once, until
// mon_release()). Nothing here reaches the machine.
void mon_open(void);
// The poll has the session's start to do (mon_open). A key waits for it before it is taken (lib_monitor.cc).
bool mon_starting(void);
// The poll has something of the screen's to do: the session's start, a typed line, the release of `diag`. A key waits for it after it was taken.
bool mon_pending(void);
// A key typed while the monitor has the focus (every key is the monitor's): it edits the line, a line it runs waits for the poll. Dropped before the
// session started. True when the monitor took it.
bool mon_key(int k);
// Does RUN/STOP belong to the monitor now? While the machine runs it pauses it, while a line or a ring file job of the screen waits for the poll or runs
// there it cancels that (trxmon's trxmon_ui.c); else RUN/STOP closes the menu.
bool mon_wants_stop(void);
// `x` ran (resume and leave): read once.
bool mon_leave_requested(void);
// The line `diag` was typed: the menu goes to Diagnostics (read once; the poll ends the monitor session).
bool mon_diag_requested(void);
// The library's poll (monitor.serve), the one place that reaches the machine and the ring, under the core lock: the RPC server on TCP 4312 (monsrv.h)
// and what its clients ask; for the screen its session's start and `diag`'s release, the line it typed, one step of a ring file verb (dump, ringdump:
// trxmon's ring.h), and its machine rows read again each pass (trxmon's ui_poll). The session is claimed for the RPC only when a client sends a command.
void mon_serve(void);
// An RPC client sent a command: the engine is needed now (monsrv.cc calls this before rpc_request). False: the debug block is not there.
bool mon_claim(void);
// Called each pass of the menu loop while the screen is shown (the textgrid's tick): true when the poll changed the screen (output, stops, run-tos that
// finished, the live log) or, every 250 ms, when the rows built from what it read last differ.
bool mon_tick(void);
// The menu closes (any way): the debugger's hold is given back, breakpoints and observers are disarmed, the next open starts a new session; a line
// that waits for the poll is dropped. The operation monitor.release (lib_monitor.cc), which the base library's core hook menu_closed calls on the menu
// task, and the poll after `diag`.
void mon_release(void);
// The window, the export "textgrid" (lib_monitor.cc) the base draws for a node with the layout "terminal": mon_render() builds the rows of the screen as
// trxmon_ui.c has them now, its machine rows as the poll read them last; the accessors read them.
void mon_render(void);
int mon_cols(void);
int mon_rows(void);
const char *mon_line(int r);
int mon_attr(int r);                    // UA_* of trxmon's ui.h
int mon_blank_rows(void);
void mon_cursor(int *x, int *y);
uint32_t mon_sig(void);                 // a hash of what mon_render() built

// A command typed as if on the screen (the session started; the poll runs it).
void mon_run(const char *line);

#endif
