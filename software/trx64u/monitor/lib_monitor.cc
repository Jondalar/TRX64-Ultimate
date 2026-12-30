// The entry of the monitor library (U18 D5) and its platform. monitor_register hands the base the monitor's operations, its state value, its poll and its
// export "textgrid" (the F4 screen); the platform calls trxmon's engine makes (mach.h, rpc.h: what trxmon's main.c gives the firmware's trxmon) go to the
// base's tables (api->sys, api->mem, api->fs, api->ops) and to the base 3.3 groups (api->sync, api->ctx) and members appended to SvcSys (yield,
// app_version, app_git).
// PROVENANCE: monitor.cc of MultiCore's core application (TRX64U-MultiCore 3b8e2955, coreapp/src): its operations, monitor_register() and the plat_*
// calls moved here.
#include "libapi.h"
#include "libfmt.h"
#include "libslot.h"
#include "libslots.h"
#include "drvtab.h"
#include "textgrid.h"
#include "monitor.h"
#include "monlib.h"
#include "devrpc.h"

extern "C" {
#include "../trxmon/mach.h"
#include "../trxmon/rpc.h"
}

const LibApi *g_mon_api;

// The groups sync and ctx are tested for null before a call. A member appended to a table (SvcSys's yield, app_version, app_git; SvcNet's announce) is
// called only when SVC_HAS says the table has it: its size covers the member and the member is set (api.md 3.2.2).
#define SVC_HAS(T, t, m) ((t) && (t)->size >= offsetof(T, m) + sizeof(((T *)0)->m) && (t)->m)

// ---- what monitor.cc takes of the core (monlib.h) ----------------------------------------------------------------------------------------------------------
// Base 4.0 has no trx table (MultiCore T239.3 P2-6): the debug block is the core's, reached through the driver table of c64_basic's TOML A (drvtab.h), and
// what the base's SvcTrx did with it is done here.
// PROVENANCE: dbg_acquire, dbg_release and monlib_trx_video follow MultiCore's coreapp/src/appsvc.cc trx_acquire, trx_release and ring_video (TRX64U-MultiCore
// t239.3), which follow vendor/gideon/software/app_loader/app_api_net.cc api_trx_*, api_video (GPL-3.0, submodule commit aa2ef5dc). Changed: the registers
// by name from the driver table, the video format read here (c64_video_format, as the ring's fmt_60hz reads it).
static bool s_owned;

// Hold the machine first, then take run control from C64_STOP: the gate never opens in between.
static int dbg_acquire(uint32_t)
{
    if (!g_mon_api->io) {
        return OPE_UNSUPPORTED;
    }
    DRV_trx_debug_cmd_WR(DRV_trx_debug_cmd_pause_cb);
    DRV_trx_dbg_run_owner_WR(1);
    s_owned = true;
    return 0;
}

static void dbg_release(void)
{
    if (!s_owned || !g_mon_api->io) {
        return;
    }
    DRV_trx_debug_dbg_ctrl_WR(0);                   // the exec bitmap off
    DRV_trx_debug_watch_ctrl_WR(0, 0);              // watch unit 0 off
    DRV_trx_debug_watch_ctrl_WR(1, 0);              // watch unit 1 off
    DRV_trx_debug_drv_cmp_WR(0);                    // the drive comparator off
    DRV_trx_dbg_run_cmp_en_WR(0);                   // CYC_CMP disarmed
    DRV_trx_dbg_run_owner_WR(0);                    // C64_STOP rules the gate again
    DRV_trx_debug_cmd_WR(DRV_trx_debug_cmd_run);    // drop the debugger's hold and the stop record
    s_owned = false;
}

static void dbg_announce(uint16_t port)
{
    if (SVC_HAS(SvcNet, g_mon_api->net, announce)) {
        g_mon_api->net->announce(port);
    }
}

bool monlib_trx(MonTrxBase *t)
{
    if (!g_mon_api->io) {
        return false;                                   // the core is not handed over yet: no register window
    }
    volatile uint8_t *regs = DRV_PTR(uint8_t, DRV_ident_ADDR);
    if (regs[0] != 'T' || regs[1] != 'R' || regs[2] != 'X' || regs[3] != '2') {
        return false;
    }
    t->regs = regs;
    t->caps = DRV_ident_caps_RD();
    t->acquire = dbg_acquire;
    t->release = dbg_release;
    t->announce = dbg_announce;
    return true;
}

int monlib_trx_video(MonVideo *x)
{
    if (!g_mon_api->io) {
        return OPE_UNSUPPORTED;
    }
    memset(x, 0, sizeof(*x));
    bool hz60 = (DRV_c64_video_format_RD() & DRV_c64_video_format_hz60_MASK) != 0;
    x->frame_cycles = hz60 ? 17095 : 19656;             // 65 x 263, 63 x 312
    x->fps_x100 = hz60 ? 5983 : 5012;
    x->hz60 = hz60;
    x->lines = hz60 ? 263 : 312;
    x->cycles_per_line = hz60 ? 65 : 63;
    x->cpu_hz = hz60 ? 1022727 : 985248;
    return 0;
}

// The ring library's exports, at the slots the app is linked with (libslot.h; the TOML B's [[library]] monitor needs ring).
static_assert(LIBSLOT_ring_MAJOR == 1 && LIBSLOT_ringsteps_MAJOR == 1, "the majors monitor.cc reads");
const void *monlib_ring(uint32_t *size) { return lib_slot(LIBSLOT_ring, size); }
const void *monlib_ring_steps(uint32_t *size) { return lib_slot(LIBSLOT_ringsteps, size); }

void monlib_log(const char *text)
{
    char t[240];
    sbuf_t b;
    sb_init(&b, t, sizeof(t));
    sb_put(&b, "monitor: ");
    sb_put(&b, text);
    g_mon_api->log(sb_str(&b));
}

// ---- what trxmon's main.c gave the engine (mach.h, rpc.h) ------------------------------------------------------------------------------------------------------
extern "C" {
uint32_t plat_ms(void) { return g_mon_api->sys->ms(); }

// sys.yield (base 3.3). Without the member nothing happens here: sleep_ms(0) sleeps a whole 5 ms tick, and the waits that yield (mach.c wait_status)
// sleep one PLAT_SLEEP_MIN_MS every 20 ms of waiting on their own (breathe).
void plat_yield(void)
{
    const SvcSys *s = g_mon_api->sys;
    if (SVC_HAS(SvcSys, s, yield)) {
        s->yield();
    }
}
void plat_sleep(uint32_t ms) { g_mon_api->sys->sleep_ms(ms < PLAT_SLEEP_MIN_MS ? PLAT_SLEEP_MIN_MS : ms); }

// A file through the base's file table: reads and writes at the position the calls before left. "w" makes the file new and empty first: SvcFs opens only
// files that are there, and opens them as they are.
struct PlatFile {
    SvcFile *f;
    uint64_t pos, size;
};

void *plat_fopen(const char *path, const char *mode)
{
    const SvcFs *fs = g_mon_api->fs;
    if (!fs) {
        return 0;
    }
    bool w = mode[0] == 'w';
    if (w) {
        uint8_t none = 0;
        if (!fs->save(path, &none, 0)) {
            return 0;
        }
    }
    SvcFile *sf = fs->open(path, w);
    if (!sf) {
        return 0;
    }
    PlatFile *f = (PlatFile *)g_mon_api->mem->malloc(sizeof(PlatFile));
    if (!f || (w && !fs->writable(sf))) {           // a medium that is read only gives a read only file
        if (f) {
            g_mon_api->mem->free(f);
        }
        fs->close(sf);
        return 0;
    }
    f->f = sf;
    f->pos = 0;
    f->size = w ? 0 : fs->fsize(sf);
    return f;
}

int plat_fread(void *buf, int n, void *fp)
{
    PlatFile *f = (PlatFile *)fp;
    uint64_t left = f->size > f->pos ? f->size - f->pos : 0;
    uint32_t k = n <= 0 ? 0 : (left < (uint64_t)n ? (uint32_t)left : (uint32_t)n);
    if (!k) {
        return 0;
    }
    if (!g_mon_api->fs->read(f->f, f->pos, buf, k)) {
        return -1;
    }
    f->pos += k;
    return (int)k;
}

int plat_fwrite(const void *buf, int n, void *fp)
{
    PlatFile *f = (PlatFile *)fp;
    if (n <= 0) {
        return n < 0 ? -1 : 0;
    }
    if (!g_mon_api->fs->write(f->f, f->pos, buf, (uint32_t)n)) {
        return -1;
    }
    f->pos += (uint32_t)n;
    return n;
}

void plat_fclose(void *fp)
{
    PlatFile *f = (PlatFile *)fp;
    g_mon_api->fs->close(f->f);
    g_mon_api->mem->free(f);
}

int plat_mkdir(const char *path) { return g_mon_api->fs && g_mon_api->fs->mkdir(path) ? 0 : -1; }

int plat_exists(const char *dir, const char *name)
{
    char p[FS_PATH_MAX];
    sbuf_t b;
    sb_init(&b, p, sizeof(p));
    sb_put(&b, dir);
    sb_putc(&b, '/');
    sb_put(&b, name);
    uint64_t sz;
    bool d;
    return g_mon_api->fs && !b.full && g_mon_api->fs->stat(sb_str(&b), &sz, &d) ? 1 : 0;
}

// The first PLAT_DIR_MAX entries of a directory (the base lists into a buffer of that many): the monitor prints the names, and the 55 characters of a
// SvcFsEntry are enough there. The buffer is taken for the call.
#define PLAT_DIR_MAX 64
int plat_dir(const char *path, plat_dir_cb cb, void *ctx)
{
    if (!g_mon_api->fs) {
        return -1;
    }
    SvcFsEntry *e = (SvcFsEntry *)g_mon_api->mem->malloc(PLAT_DIR_MAX * sizeof(SvcFsEntry));
    if (!e) {
        return -1;
    }
    int n = g_mon_api->fs->list(path, e, PLAT_DIR_MAX);
    for (int i = 0; i < n; i++) {
        if (cb(ctx, e[i].name, fs_size32(e[i].size), e[i].dir ? 1 : 0)) {
            break;                                  // the callback stops the listing (as fs->dir of the firmware)
        }
    }
    g_mon_api->mem->free(e);
    return n < 0 ? -1 : 0;
}

int plat_rmdir(const char *path) { return g_mon_api->fs && g_mon_api->fs->remove(path) ? 0 : -1; }

// The firmware's configuration items the verbs read: here the settings of the core, the state value "set.<item>" (its display text).
int plat_config(const char *, const char *item, char *buf, int len)
{
    if (!g_mon_api->ops || !g_mon_api->ops->state || len <= 0) {
        return -1;
    }
    char key[96];
    sbuf_t k;
    sb_init(&k, key, sizeof(key));
    sb_put(&k, "set.");
    sb_put(&k, item);
    const char *v = k.full ? 0 : g_mon_api->ops->state(sb_str(&k), 0);
    if (!v) {
        return -1;
    }
    sbuf_t b;
    sb_init(&b, buf, len);
    sb_put(&b, v);
    sb_str(&b);
    return b.len;
}

// The file behind a medium (rpc.h: role 0 cartridge, 1 drive A, 2 drive B; the full path and its length, 0 when the slot holds nothing). The base
// answers by the slot's name in the core's descriptor (ctx.media_source). The names are the mount slots of MultiCore's C64 descriptor (c64.cc,
// slot_names: "Drive A", "Cartridge", T239.3 boundary d6afb393); it has no drive B, so role 2 answers 0. media_source gives the engine's spec, which may
// carry a word before the path ("ro /usb0/x.d64"): the path starts at the first '/'.
static const char *const s_media_slot[] = { "Cartridge", "Drive A" };

int plat_media(int role, char *buf, int len)
{
    const SvcCtx *c = g_mon_api->ctx;
    if (role < 0 || role >= (int)(sizeof(s_media_slot) / sizeof(s_media_slot[0])) || !c || !c->media_source || len <= 0) {
        return 0;
    }
    char spec[FS_PATH_MAX + 16];
    if (!c->media_source(s_media_slot[role], spec, (int)sizeof(spec))) {
        return 0;
    }
    const char *p = spec;
    while (*p && *p != '/') {
        p++;
    }
    int n = 0;
    while (p[n] && n < len - 1) {
        buf[n] = p[n];
        n++;
    }
    buf[n] = 0;
    return n;
}

// The application image's version and the short hash of its commit (sys.app_version, sys.app_git; base 3.3). "" without the members (rpc.h).
const char *plat_firmware_git(void)
{
    const SvcSys *s = g_mon_api->sys;
    return SVC_HAS(SvcSys, s, app_git) ? s->app_git() : "";
}

const char *plat_firmware_version(void)
{
    const SvcSys *s = g_mon_api->sys;
    return SVC_HAS(SvcSys, s, app_version) ? s->app_version() : "";
}
}

// ---- the engine, one task at a time -----------------------------------------------------------------------------------------------------------------------------
// trxmon's state, the session and the RPC holder are used from two tasks: the library's poll (monitor.serve), which the base runs on a task of its own
// under the core lock, with the menu open too (when_frozen), and the menu task, which calls the monitor's operations (monitor.key runs there without the
// core lock, KF_DIRECT; monitor.release from the base library's menu_closed hook, also without it) and every call of the export "textgrid" (textgrid.h:
// enter, tick and the drawing calls, one after the other). The poll and the textgrid's calls skip their pass while the other task has the engine, so the
// menu never waits in them; the operations sleep until it is free. sync.enter / sync.leave guard only the flag; the sync group is there on every base
// this library loads on, and should it be null the flag is tested and set unguarded. Of the menu task's calls only monitor.release reaches the machine (the
// debugger's hold, core_hooks.h menu_closed): the session starts in the poll, every line typed on the screen waits for the poll and runs there (a ring
// file one step per pass), and the screen's machine rows are what the poll read last (monitor.cc).
static volatile bool s_engine;
// The textgrid's enter found the engine taken: mon_open (the session is wanted; the poll starts it) comes with the next tick or render that gets it. Read
// and written on the menu task only.
static bool s_open_due;

static bool engine_try(void)
{
    const SvcSync *s = g_mon_api->sync;
    if (s) {
        s->enter();
    }
    bool got = !s_engine;
    s_engine = true;
    if (s) {
        s->leave();
    }
    return got;
}

static void engine_take(void)
{
    while (!engine_try()) {
        plat_sleep(PLAT_SLEEP_MIN_MS);
    }
}

static void engine_give(void) { s_engine = false; }

// A key or a command waits here for what the screen left to the poll, at most KEY_WAIT_MS: before it is taken for the session's start (monitor.h
// mon_starting), after it for the line, the release of `diag` (mon_pending). The poll takes it within a pass or two, and the answer of monitor.key then
// knows whether the line left the screen (`x`, `/quit`; the answer is the only way to close the menu) and the base draws the screen with the line's
// output. A ring file runs on in the poll after its first pass. True with the engine held; false when the time ran out, and the engine is not held then.
static const uint32_t KEY_WAIT_MS = 100;

static bool pending_wait(bool (*pending)(void))
{
    uint32_t t0 = plat_ms();
    while (pending()) {
        engine_give();
        do {
            if (plat_ms() - t0 >= KEY_WAIT_MS) {
                return false;
            }
            plat_sleep(PLAT_SLEEP_MIN_MS);
        } while (!engine_try());
    }
    return true;
}

// ---- operations ------------------------------------------------------------------------------------------------------------------------------------------------
static void put_msg(OpOut &o, const char *s)
{
    sbuf_t b;
    sb_init(&b, o.msg, o.msglen);
    sb_put(&b, s);
    sb_str(&b);
}

// The Help node of the tab runs a command in the monitor: the session started (by the poll), the line typed; the poll runs it.
static int op_run(CoreCtx *, const OpArgs &a, OpOut &o)
{
    engine_take();
    mon_open();
    if (pending_wait(mon_starting)) {
        mon_run(a.s(0));
        engine_give();
    }
    put_msg(o, a.s(0));
    return OPE_OK;
}
static const ArgSpec line_arg[] = { ARG_STRING("line", 60) };

// T192.3 leak 2: the monitor's keys are an operation, not a branch of the menu controller. The key table (menukeytab.cc) sends every key of the monitor's
// screen to it; the answer is what the controller does next: "goto F8" (the line `diag`: the System tab, F8; the poll releases the session first, or
// later when the wait ran out), "close" (`x`, `/quit`: the poll ran the line), else nothing. A key before the poll started the session is dropped; a line
// that the poll has not taken when the wait runs out runs all the same, and a leave it asks for closes the menu with the next key. While it waits, the
// keys are trxmon's rule for it (trxmon_ui.c ui_key): RUN/STOP cancels it, PageUp and PageDown scroll, the others are dropped.
static int op_key(CoreCtx *, const OpArgs &a, OpOut &o)
{
    o.msg[0] = 0;
    engine_take();
    mon_open();
    if (!pending_wait(mon_starting)) {
        return OPE_OK;
    }
    mon_key(a.i(0));
    bool held = pending_wait(mon_pending);
    if (mon_diag_requested()) {                     // set and read on this task only
        put_msg(o, "goto F8");
    } else if (held && mon_leave_requested()) {
        put_msg(o, "close");
    }
    if (held) {
        engine_give();
    }
    return OPE_OK;
}
static const ArgSpec key_arg[] = { ARG_INT("key", 0, 0x1FFF) };

// The menu closed (any way): the base library's core hook menu_closed calls this, where MultiCore's run.cc called mon_release. It runs on the menu task
// without the core lock while the poll (when_frozen) may be in a pass: it waits for the engine like the other operations. The one call of the menu task
// that reaches the machine: the release gives the debugger's hold back (core_hooks.h menu_closed).
static int op_release(CoreCtx *, const OpArgs &, OpOut &o)
{
    o.msg[0] = 0;
    s_open_due = false;                             // the screen is gone: an open still due is not wanted any more
    engine_take();
    mon_release();
    engine_give();
    return OPE_OK;
}

// The library's poll (LibPollDecl): the RPC on TCP 4312, meant to answer whatever the menu does (MultiCore's main loop called mon_serve() on every pass),
// and everything of the screen that reaches the machine: the session's start, the lines typed, a ring file's steps, the machine's rows. It is declared
// when_frozen, so the base (3.3: LibPollDecl::when_frozen, api.md 6.10.9) runs it with the menu open too; without that the screen's session would not
// start while the menu is open (F4 empty, a key waiting KEY_WAIT_MS and dropped).
static int op_serve(CoreCtx *, const OpArgs &, OpOut &o)
{
    o.msg[0] = 0;
    if (engine_try()) {
        mon_serve();
        // the taps of session/type that wait (U46 §3.2), a power off that session/power answered (§3.5), a download's next frame and the media's write
        // counts (U52); while a transfer runs the base calls again without the pause of period_ms
        o.more = devrpc_poll();
        engine_give();
    }
    return OPE_OK;
}

static const char *st_wants_stop(CoreCtx *) { return mon_wants_stop() ? "yes" : 0; }

static const LibOpDecl s_ops[] = {
    { "mon.run", line_arg, 1, op_run },
    { "monitor.key", key_arg, 1, op_key },
    { "monitor.serve", 0, 0, op_serve },
    { "monitor.release", 0, 0, op_release },
};
static const LibStateDecl s_states[] = {
    { "monitor.wants_stop", st_wants_stop },
};

// ---- the export "textgrid" (major 1, textgrid.h): the F4 screen ----------------------------------------------------------------------------------------------
// Every call runs on the base's menu task, one after the other: enter asks for the session, tick reports what the poll changed, render builds the rows
// from the session (its machine rows as the poll read them last) and the other calls read what it built (s_scr of monitor.cc, which only render and tick
// write). None of them reaches the machine, and none may block: while the poll has the engine, enter leaves the open due (s_open_due), tick reports no
// change and render builds nothing (the rows and sig stay those of the last build); the next pass of the menu loop tries again. The row attributes are
// trxmon's UA_* (ui.h), the same numbers as TG_*.
static void open_due(void)
{
    if (s_open_due) {
        s_open_due = false;
        mon_open();
    }
}

// The node was entered (what the operation monitor.open did): the session starts in the poll's next pass, once until mon_release().
static void tg_enter(void)
{
    s_open_due = true;
    if (engine_try()) {
        open_due();
        engine_give();
    }
}

// A pass of the menu loop while the screen is shown (what the operation monitor.tick did): true (redraw) when the poll changed the screen (the session
// started, a line's output, stops, finished run-tos, the live log) or the rows built from its last read differ.
static bool tg_tick(void)
{
    if (!engine_try()) {
        return false;
    }
    bool opened = s_open_due;
    open_due();
    bool d = mon_tick() || opened;
    engine_give();
    return d;
}

static void tg_render(void)
{
    if (engine_try()) {
        open_due();
        mon_render();
        engine_give();
    }
}

static const TextGrid s_grid = {
    sizeof(TextGrid), tg_render, mon_cols, mon_rows, mon_line, mon_attr, mon_blank_rows, mon_cursor, mon_sig, tg_enter, tg_tick,
};

// The library's named exports (LibRecord::export_list); the TOML B's `exports` of [[library]] monitor lists the same names and majors, and the base
// refuses the start when monitor_register does not return each of them.
static const LibExportDecl s_exports[] = {
    { "textgrid", 1, &s_grid, sizeof(s_grid) },
};

// The library's entry: the TOML B's [[library]] monitor names it (`register`); the base calls it at the start, after the ring library (base 4.0, MultiCore
// T239.3 D58: the library is linked into the app).
extern "C" int monitor_register(const LibApi *api, LibRecord *out)
{
    if (api->abi_major != U2A_ABI_MAJOR || !api->sys || !api->mem) {
        return 1;
    }
    g_mon_api = api;
    out->ops = s_ops;
    out->nops = (int)(sizeof(s_ops) / sizeof(s_ops[0]));
    out->states = s_states;
    out->nstates = (int)(sizeof(s_states) / sizeof(s_states[0]));
    out->poll.op = "monitor.serve";
    out->poll.period_ms = 5;
    out->poll.when_frozen = true;                   // the RPC answers while the menu holds the machine (base 3.3)
    out->export_list = s_exports;
    out->nexport_list = (int)(sizeof(s_exports) / sizeof(s_exports[0]));
    return 0;
}
