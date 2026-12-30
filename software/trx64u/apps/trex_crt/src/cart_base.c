/*
 * cart_base.c
 *
 *  Shared functionality for the cartridge dumper, writer and inspector.
 *  Port of the firmware CartBase (software/io/c64/cart_base.cc, removed from the firmware in f4b2d673).
 */

#include "cart_base.h"
#include "trex_ui.h"
#ifndef HOST_TEST
#include "drvtab.h"         // the driver table of c64_basic's TOML A (the Makefile makes it): the debug block, the C64's bus and cartridge port registers
#endif

// The base's io group (base 4.0: api->c64 is gone, MultiCore T239.3 P2-6): the C64's memory window (ram_read, ram_write), the DMA mode (ram_memonly) and
// the cartridge port's page (cart_wr). trex_main checks it before anything runs.
#define IO (g_api->root->io)

// Scratch buffer for one 8K bank read back from the bus
static uint8_t s_bank_buf[0x2000];

// =========================================================================
//  The cores, the slot block and the session (T57)
// =========================================================================

int g_core = CORE_GIDEON;
bool g_cart_touched;

static bool s_bus_open;     // between cart_setup_bus and cart_restore_bus

// The C64's memory window, one byte (the io group's base RAM window)
static uint8_t c64_rd(uint16_t addr)
{
    uint8_t v = 0;
    IO->ram_read(addr, &v, 1);
    return v;
}
static void c64_wr(uint16_t addr, uint8_t v) { IO->ram_write(addr, &v, 1); }
// C64_MODE, the cartridge page's byte 0 (TOML A cart_regs.mode)
static void cart_mode(uint8_t m) { IO->cart_wr(DRV_cart_regs_mode_ADDR - DRV_cart_regs_ADDR, m); }
static bool s_session_live; // the session is open (T104.3: one for the whole application, the three tools share it)
static bool s_touch_on;     // the session is open: accesses count
static bool s_wr_open;      // ROM_WR_EN is raised by slot_wr_open
static uint8_t s_wr0;       // SLOT_STATUS b18 when the session began
static const char *s_status_msg = "";

// The registers of the IO block (the host harness puts a model behind them)
#ifdef HOST_TEST
extern uint8_t mock_trx_rd8(uint32_t off);
extern void mock_trx_wr8(uint32_t off, uint8_t v);
#define TRX_RD8(off)    mock_trx_rd8(off)
#define TRX_WR8(off, v) mock_trx_wr8(off, v)
#else
#define TRX_RD8(off)    (DRV_PTR(uint8_t, DRV_ident_ADDR)[off])
#define TRX_WR8(off, v) (DRV_PTR(uint8_t, DRV_ident_ADDR)[off] = (v))
#endif

// 32-bit registers over the byte bus (ARCH-lean-state-access 10): a read takes byte 0 first, then 1-3; a write
// of byte 3 commits bytes 0-2, so it comes last
static uint32_t trx_rd32(uint32_t off)
{
    uint32_t v = TRX_RD8(off);
    v |= (uint32_t)TRX_RD8(off + 1) << 8;
    v |= (uint32_t)TRX_RD8(off + 2) << 16;
    v |= (uint32_t)TRX_RD8(off + 3) << 24;
    return v;
}

static void trx_wr32(uint32_t off, uint32_t v)
{
    TRX_WR8(off, (uint8_t)v);
    TRX_WR8(off + 1, (uint8_t)(v >> 8));
    TRX_WR8(off + 2, (uint8_t)(v >> 16));
    TRX_WR8(off + 3, (uint8_t)(v >> 24));
}

// Our bitstream's ID block (TOML A ident) reads "TRX2"; Gideon's reads 0
void core_detect(void)
{
    g_core = CORE_GIDEON;
    if (TRX_RD8(0) == 'T' && TRX_RD8(1) == 'R' && TRX_RD8(2) == 'X' && TRX_RD8(3) == '2') {
        g_core = CORE_TRX;
    }
    LOG("[CartBase] core: %s\n", g_core == CORE_TRX ? "TRX64 Ultimate" : "Gideon");
}

// Read until two reads agree: the register is read as four bytes, and another task using the block's byte bus in
// between would tear it
uint32_t slot_status(void)
{
    uint32_t a = trx_rd32(SLOT_STATUS_OFF);
    for (int n = 0; n < 4; n++) {
        uint32_t b = trx_rd32(SLOT_STATUS_OFF);
        if (a == b) {
            break;
        }
        a = b;
    }
    return a;
}

static void wr_en_set(bool on)
{
    uint32_t c = trx_rd32(SLOT_CTRL_OFF);
    trx_wr32(SLOT_CTRL_OFF, on ? (c | 2u) : (c & ~2u));
}

bool slot_wr_open(void)
{
    if (!is_trx()) {
        return true;
    }
    wr_en_set(true);
    for (int n = 0; n < 100; n++) {
        if (slot_status() & SLOT_ST_WR_EN) {
            s_wr_open = true;
            return true;
        }
    }
    wr_en_set(s_wr0 != 0);
    LOG("[CartBase] ROM_WR_EN did not rise\n");
    return false;
}

void slot_wr_close(void)
{
    if (!is_trx() || !s_wr_open) {
        return;
    }
    s_wr_open = false;
    for (int n = 0; n < 3; n++) {
        wr_en_set(s_wr0 != 0);
        if (((slot_status() & SLOT_ST_WR_EN) != 0) == (s_wr0 != 0)) {
            return;
        }
    }
    LOG("[CartBase] ROM_WR_EN did not return to %d\n", s_wr0);
    cart_notify("Write lock did not clear!\n"
                "Power-cycle before playing.");
}

void cart_notify(const char *msg)
{
    LOG("[CartBase] %s\n", msg);
    u2p_ui_popup_buttons(msg, BUTTON_OK);
}

void cart_notify_no_cartridge(void)
{
    if (is_trx()) {
        cart_notify("No cartridge on the pins.\n"
                    "A running program can switch\n"
                    "it off: reset, then freeze at\n"
                    "its start.");
    }
}

const char *cart_session_status(void) { return s_status_msg; }

// What the screens say of the cartridge and the slot: the type, the banks, the slot, the target in one line, the port and the write gate.
void cart_publish_target(const cart_base_t *cb, const char *name, int banks)
{
    char up[40];
    int i = 0;
    for (; name[i] && i < (int)sizeof(up) - 1; i++) {
        up[i] = (name[i] >= 'a' && name[i] <= 'z') ? (char)(name[i] - 32) : name[i];
    }
    up[i] = 0;
    UI_SET(type, "%s", name);
    UI_SET(chip, "%s", up);
    UI_SET(banks_chip, "%d BANK%s", banks, banks == 1 ? "" : "S");
    if (cb->is_ef3) {
        if (cb->ef3_whole) {
            UI_SET(slot, "Full EF3 (all slots, type 90)");
            UI_SET(slot_short, "ALL SLOTS");
            UI_SET(target, "%s / all slots (type 90)", name);
        } else if (cb->ef3_slot) {
            UI_SET(slot, "Slot %d%s%s", cb->ef3_slot, cb->ef3_name[0] ? ": " : "", cb->ef3_name);
            UI_SET(slot_short, "%d%s%s", cb->ef3_slot, cb->ef3_name[0] ? " / " : "", cb->ef3_name);
            UI_SET(target, "%s / Slot %d%s%s", name, cb->ef3_slot, cb->ef3_name[0] ? " / " : "", cb->ef3_name);
        } else {
            UI_SET(slot, "No slot selected");
            UI_SET(slot_short, "NONE");
            UI_SET(target, "%s / no slot selected", name);
        }
    } else {
        UI_SET(slot, "");
        UI_SET(slot_short, "-");
        UI_SET(target, "%s", name);
    }
    UI_SET(is_ef3, "%s", cb->is_ef3 ? "1" : "");
    UI_SET(not_ef3, "%s", cb->is_ef3 ? "" : "1");
    UI_SET(port, "ENABLED");
    UI_SET(gate, "%s", (is_trx() && (slot_status() & SLOT_ST_WR_EN)) ? "OPEN" : "SAFE");
}


static void session_fail(const char *status)
{
    s_status_msg = status;
    UI_SET(port, "NOT READY");
    UI_SET(chip, "NO CARTRIDGE");
    UI_SET(status, "%s", status);
    LOG("[CartBase] session: %s\n", status);
}

// T57 5.1. Gideon's core keeps the order it always had; ours adds the port checks (U9, U4, U3/U2) in front and the
// wait for the masks (U5) behind the bus set-up.
bool cart_session_open(bool gideon_normal)
{
    if (s_session_live) {
        return true;                                    // the tools of the application share one session: opened at the first, closed with the application
    }
    g_cart_touched = false;
    s_touch_on = false;
    s_wr_open = false;
    s_status_msg = "";
    if (!is_trx()) {
        cart_setup_bus();
        if (gideon_normal) {
            cart_mode(MODE_NORMAL);             // Release cart GAME/EXROM pins (freeze sets Ultimax)
            // The mode write only reaches the C64 bus with the next bus cycle; one
            // discarded read through the aperture is that cycle.
            (void)c64_rd(0x8000);
            LOG("[CartDumper] C64_MODE = MODE_NORMAL (was Ultimax from freeze)\n");
        }
        s_session_live = true;
        return true;
    }

    uint32_t s0 = slot_status();
    s_wr0 = (s0 & SLOT_ST_WR_EN) ? 1 : 0;
    if (!(s0 & SLOT_ST_BLOCK)) {
        cart_notify("This bitstream has no cartridge\n"
                    "port support. Update the\n"
                    "TRX64 bitstream.");
        session_fail("No port support in bitstream");
        return false;
    }
    if (s0 & SLOT_ST_FAULT) {
        char msg[64];
        ui_snprintf(msg, sizeof(msg), "Port fault (cause %d).\nReset the C64.", (int)((s0 >> 20) & 15));
        cart_notify(msg);
        session_fail("Port fault: reset the C64");
        return false;
    }
    // Armed at the last reset: the masks then in effect were external ROM, internal ROM off (Auto with a cartridge on
    // the pins, External, Manual). Internal, or a cartridge plugged in later, leaves cart_present unlatched.
    bool latched = (s0 & SLOT_ST_ARMED) && (s0 & SLOT_ST_EXT_ROM) && !(s0 & SLOT_ST_INT_ROM);
    if (!latched) {
        if ((s0 & SLOT_ST_PINS) == SLOT_ST_PINS) {
            cart_notify_no_cartridge();
            session_fail("No cartridge detected.");
        } else {
            cart_notify("The port is not enabled.\n"
                        "Set Cartridge Preference to\n"
                        "Auto or External, reset the\n"
                        "C64 and freeze again.");
            session_fail("Port not armed: reset needed");
        }
        return false;
    }

    cart_setup_bus();
    cart_mode(MODE_NORMAL);             // the freeze's Ultimax keeps ROML/ROMH off the port
    (void)c64_rd(0x8000);               // the mode reaches the bus with the next cycle

    uint32_t want = SLOT_ST_ARMED | SLOT_ST_EXT_IO | SLOT_ST_EXT_ROM;
    bool ok = false;
    uint32_t t0 = g_api->sys->tick_ms();
    for (int n = 0; n < 1000; n++) {
        uint32_t s = slot_status();
        if ((s & want) == want && !(s & SLOT_ST_INT_ROM)) {
            ok = true;
            break;
        }
        if ((g_api->sys->tick_ms() - t0) > 10 && n >= 4) {
            break;
        }
    }
    if (!ok) {
        session_fail("Port did not arm (SLOT_STATUS).");
        return false;
    }
    s_touch_on = true;
    s_session_live = true;
    return true;
}

// What a tool's close called in the old application, one session for each: now the tools stay for the life of the application and share the session, which
// ends in cart_session_end() when the application does.
void cart_session_close(void)
{
}

void cart_session_end(void)
{
    if (!s_session_live) {
        return;
    }
    s_session_live = false;
    slot_wr_close();
    cart_restore_bus();
    s_touch_on = false;
    // Bank registers and the EasyFlash mode are write-only: a running program cannot be put back into its bank, so
    // the cartridge restarts through the C64's reset. The reset is carried out after the app returned.
    if (is_trx() && g_cart_touched && U2P_HAS(g_api->media, reset)) {
        LOG("[CartBase] Resetting C64 (the cartridge was touched)\n");
        g_api->media->reset();
    }
}

uint8_t cart_peek(uint16_t addr)
{
    if (s_touch_on && addr >= 0xDE00 && addr < 0xE000) {
        g_cart_touched = true;
    }
    return c64_rd(addr);
}

void cart_poke(uint16_t addr, uint8_t val)
{
    if (s_touch_on && addr >= 0x8000) {
        g_cart_touched = true;
    }
    c64_wr(addr, val);
}

int cart_read(uint16_t addr, void *dst, int len)
{
    if (s_touch_on && addr < 0xE000 && (uint32_t)addr + (uint32_t)len > 0xDE00u) {
        g_cart_touched = true;
    }
    IO->ram_read(addr, dst, (uint32_t)len);
    return len;
}

// =========================================================================
//  Bus management
// =========================================================================
// PROVENANCE: cart_setup_bus and cart_restore_bus follow MultiCore's coreapp/src/appsvc.cc c64_cart_setup_bus, c64_cart_restore_bus (TRX64U-MultiCore
// t239.3), which follow vendor/gideon/software/app_loader/app_api_impl.cc api_c64_* (GPL-3.0, submodule commit aa2ef5dc). Changed: the registers by name
// from the driver table; no write of the cartridge page's byte 0x0D ("serve while stopped"): c64_basic decodes no such register (ultimate_sys.vhd:1089-1121
// writes 0x00, 0x01, 0x05, 0x06, 0x08, 0x09, 0x0E of the page; 0x0D is page RAM only).
static struct {
    uint8_t bus_bridge, bus_internal, bus_external;
    uint8_t cpu_ddr, cpu_port;
    uint8_t dma_memonly;
} s_saved;

void cart_setup_bus(void)
{
    s_saved.bus_bridge = DRV_c64_bus_bridge_RD();
    s_saved.bus_internal = DRV_c64_bus_internal_RD();
    s_saved.bus_external = DRV_c64_bus_external_RD();
    s_saved.cpu_ddr = c64_rd(0x00);
    s_saved.cpu_port = c64_rd(0x01);
    s_saved.dma_memonly = DRV_c64_dma_mode_memonly_RD();
    IO->ram_memonly(false);                             // DMA has to see the C64's memory map (I/O, the cartridge), not raw RAM
    DRV_c64_bus_bridge_WR(0x03);                        // dynamic + writes
    DRV_c64_bus_internal_WR(0);
    DRV_c64_bus_external_WR(15);
    c64_wr(0x00, 0x2F);
    c64_wr(0x01, 0x37);                                 // LORAM = HIRAM = CHAREN = 1
    s_bus_open = true;
    LOG("[CartBase] Bus setup: bridge=03 int=0 ext=15 $01=37\n");
}

void cart_restore_bus(void)
{
    if (s_bus_open) {
        c64_wr(0x00, s_saved.cpu_ddr);
        c64_wr(0x01, s_saved.cpu_port);
        DRV_c64_bus_bridge_WR(s_saved.bus_bridge);
        DRV_c64_bus_internal_WR(s_saved.bus_internal);
        DRV_c64_bus_external_WR(s_saved.bus_external);
        IO->ram_memonly(s_saved.dma_memonly != 0);
        s_bus_open = false;
    }
}

// When the U64 boots with an external cartridge and Cartridge Preference Auto or
// External, the cartridge init is skipped, and on the v3.15 core DMA then no longer
// reaches the cartridge in normal mode: dumping and flashing read raw RAM. Only a
// boot with Cartridge Preference Internal (or Manual) gives access. Our core serves the
// cartridge in the pause whatever the preference says (the session checked the port).
bool cart_check_dma_access(void)
{
    return true;                                        // the TRX64 core serves the cartridge in the pause (the session checked the port)
}

// =========================================================================
//  Bank switching
// =========================================================================

void cart_switch_bank(int bank, int crt_hw_type)
{
    switch (crt_hw_type) {
    case 15: // C64 Game System — bank encoded in address ($DE00+N)
        C64_POKE(0xDE00 + (bank & 0x3F), 0);
        break;
    case 8: // Super Games — write to $DF00, bits 1:0 = bank
        C64_POKE(0xDF00, (uint8_t)(bank & 0x03));
        break;
    case 32: // EasyFlash — bank to $DE00, Ultimax mode via $DE02
    case 90: // EasyFlash 3 (all slots): the same, the slot is $DE01
        C64_POKE(0xDE00, (uint8_t)bank);
        C64_POKE(0xDE02, 0x05);
        break;
    default: // Ocean, Magic Desk, GMOD2, MegaByter, MegaCart
        C64_POKE(0xDE00, (uint8_t)bank);
        break;
    }
}

// =========================================================================
//  Cart presence detection
// =========================================================================

// The GAME (b0) and EXROM (b1) pins as they are now
static uint8_t cart_pins(void) { return DRV_u64_sys_cart_detect_RD() & 3; }

// Writes a cartridge register that moves GAME/EXROM and reads the pins once they had time to follow
static uint8_t poke_then_pins(uint16_t addr, uint8_t val)
{
    C64_POKE(addr, val);
    (void)C64_PEEK(0x8000); // the write is on the bus before this read
    for (volatile int d = 0; d < 100; d++) {
    }
    return cart_pins();
}

bool cart_detect_present(cart_base_t *cb)
{
    uint8_t detect = cart_pins();
    if (detect == 3 && s_session_live) {
        // Both lines high: nothing there, or a program switched the cartridge off. Its registers still listen.
        C64_POKE(0xDE00, 0x00);
        detect = poke_then_pins(0xDF00, 0x00);
        LOG("[CartBase] no lines low; after $DE00 = $DF00 = 0: %d\n", detect);
    }
    cb->det_game = detect & 1;
    cb->det_exrom = (detect >> 1) & 1;

    if (is_trx() && (slot_status() & SLOT_ST_PINS) != (uint32_t)(detect & 3)) {
        LOG("[CartBase] CART_DETECT %d and SLOT_STATUS pins %d differ\n", detect & 3, (int)(slot_status() & 3));
    }
    LOG("[CartBase] GAME=%d EXROM=%d → %s\n", cb->det_game, cb->det_exrom,
        (cb->det_exrom == 0 && cb->det_game == 1)   ? "8K"
        : (cb->det_exrom == 0 && cb->det_game == 0) ? "16K"
        : (cb->det_exrom == 1 && cb->det_game == 0) ? "Ultimax"
                                                    : "No cart");

    return (detect & 3) != 3;
}

// Forward declaration (defined below in EEPROM section)
static uint16_t eeprom_read_word(int address);

// =========================================================================
//  EasyFlash detection — $DF00 RAM test
// =========================================================================

bool cart_detect_easyflash(void)
{
    // EasyFlash has 256 bytes of RAM at $DF00, always visible.
    // No other cart has RAM at $DF00. Write a pattern and read back.
    uint8_t old = C64_PEEK(0xDF00);
    C64_POKE(0xDF00, 0xA5);
    for (volatile int d = 0; d < 10; d++) {
    } // settle
    uint8_t back = C64_PEEK(0xDF00);
    C64_POKE(0xDF00, old); // restore
    if (back != 0xA5) {
        C64_POKE(0xDF00, 0x00); // no RAM: $DF00 can be a register ($A5 switches a C64MegaCart off), and `old` was an open bus
    }

    LOG("[CartBase] $DF00 RAM test: wrote $A5, read $%02X → %s\n", back, (back == 0xA5) ? "EasyFlash!" : "no RAM");
    if (back != 0xA5 || g_core != CORE_TRX) {
        return (back == 0xA5);
    }

    // Our board: a cart that drives nothing at $DF00 leaves the bus as the last cycle left it, and the last cycle
    // is our own write, so the read above returns $A5 on a MegaByter, GMod2 or ROM cart too. Two neighbouring
    // cells with different values, read in the order an echo of the last cycle cannot satisfy, then swapped.
    uint8_t old1 = C64_PEEK(0xDF01);
    C64_POKE(0xDF00, 0xA5);
    C64_POKE(0xDF01, 0x5A);
    uint8_t a0 = C64_PEEK(0xDF00); // an echo shows $5A here
    uint8_t a1 = C64_PEEK(0xDF01);
    C64_POKE(0xDF00, 0x5A);
    C64_POKE(0xDF01, 0xA5);
    uint8_t b0 = C64_PEEK(0xDF00);
    uint8_t b1 = C64_PEEK(0xDF01);
    C64_POKE(0xDF00, old);
    C64_POKE(0xDF01, old1);
    bool ram = (a0 == 0xA5 && a1 == 0x5A && b0 == 0x5A && b1 == 0xA5);
    if (!ram) {
        C64_POKE(0xDF00, 0x00); // as above: a register, not a cell to put back
    }
    LOG("[CartBase] $DF00/$DF01 echo test: %02X %02X / %02X %02X → %s\n", a0, a1, b0, b1,
        ram ? "RAM" : "open bus");
    return ram;
}

// =========================================================================
//  C64MegaCart: $DF00 bits 7:6 = 00 8K, 10 off, 11 writes to $E000 reach the
//  flash (reads there stay the C64's own memory, so they tell nothing)
// =========================================================================

bool cart_detect_megacart(const cart_base_t *cb)
{
    if (!(cb->det_exrom == 0 && cb->det_game == 1)) {
        return false;
    }
    uint8_t on0 = poke_then_pins(0xDF00, 0x00);
    uint8_t off = poke_then_pins(0xDF00, 0x80);
    uint8_t on1 = poke_then_pins(0xDF00, 0x00);
    C64_POKE(0xDE00, 0x00);
    bool mega = (on0 == 1 && off == 3 && on1 == 1);
    LOG("[CartBase] $DF00 = 00/80/00: pins %d/%d/%d → %s\n", on0, off, on1, mega ? "C64MegaCart" : "no C64MegaCart");
    return mega;
}

bool cart_megacart_is_large(void)
{
    static uint8_t ref[256], buf[256];
    bool large = false;
    C64_POKE(0xDE00, 0x00);
    C64_POKE(0xDF00, 0x00);
    C64_READ(0x8000, ref, 256);
    for (int hi = 1; hi <= 2 && !large; hi++) {     // banks 256 and 512
        C64_POKE(0xDF00, (uint8_t)hi);
        C64_READ(0x8000, buf, 256);
        large = (memcmp(ref, buf, 256) != 0);
    }
    C64_POKE(0xDF00, 0x00);
    LOG("[CartBase] C64MegaCart: %s\n", large ? "more than 256 banks" : "256 banks");
    return large;
}

// =========================================================================
//  EasyFlash 3 — slot register and EF-Directory
//
//  In EasyFlash mode the EF3 CPLD answers a $DE01 read with "00000" & slot
//  (ef3-vhdl cart_easyflash.vhdl). An EF1 leaves IO1 undriven and takes a
//  $DE01 write as a bank number. The EF-Directory in slot 0, bank $10, ROML
//  holds the signature, 16 slot names, 8 KERNAL names and a checksum word,
//  all names PETSCII (EF3BootImage directory.s, EasyProg slots.h).
// =========================================================================

// "EF-Directory V1:" in PETSCII, as the EF3 menu and EasyProg compare it
static const uint8_t ef3_dir_signature[EF3_DIR_SIGN_LEN] = { 0xC5, 0xC6, 0x2D, 0xC4, 0x49, 0x52, 0x45, 0x43,
                                                             0x54, 0x4F, 0x52, 0x59, 0x20, 0xD6, 0x31, 0x3A };

bool cart_detect_ef3(cart_base_t *cb)
{
    cb->is_ef3 = false;

    // A read with any of the upper 5 bits set cannot be the slot register: no write at all then
    uint8_t start = C64_PEEK(EF3_SLOT_REG);
    if (start & 0xF8) {
        LOG("[CartBase] EF3 test: $DE01 reads $%02X → not EF3\n", start);
        return false;
    }

    // An undriven bus can read like a slot number too. Write two different slots and read each back; in between
    // the $DF00 RAM drives a value with the upper bits set, so a bus that keeps its last value fails the test.
    static const uint8_t probe[2] = { 5, 2 };
    uint8_t ram_old = C64_PEEK(0xDF00);
    bool match = true;
    for (int i = 0; i < 2 && match; i++) {
        C64_POKE(EF3_SLOT_REG, probe[i]);
        C64_POKE(0xDF00, (uint8_t)(0xF8 | (~probe[i] & 7)));
        (void)C64_PEEK(0xDF00);
        uint8_t back = C64_PEEK(EF3_SLOT_REG);
        LOG("[CartBase] EF3 test: $DE01=%d, read $%02X\n", probe[i], back);
        match = (back == probe[i]);
    }
    C64_POKE(0xDF00, ram_old);

    if (!match) {
        C64_POKE(0xDE00, 0x00); // an EF1 selected banks 5 and 2
        LOG("[CartBase] Not EF3\n");
        return false;
    }

    C64_POKE(EF3_SLOT_REG, start);
    cb->is_ef3 = true;
    cb->ef3_start_slot = start;
    cb->ef3_slot = 0;
    cb->ef3_name[0] = 0;
    LOG("[CartBase] EasyFlash 3, slot %d active\n", start);
    return true;
}

void cart_ef3_select_slot(const cart_base_t *cb)
{
    if (cb->is_ef3) {
        // all slots (the dumper): the scan shows the system area, slot 0
        C64_POKE(EF3_SLOT_REG, cb->ef3_whole ? 0 : cb->ef3_slot ? cb->ef3_slot : cb->ef3_start_slot);
    }
}

void cart_ef3_restore_slot(const cart_base_t *cb)
{
    if (cb->is_ef3) {
        C64_POKE(EF3_SLOT_REG, cb->ef3_start_slot);
        LOG("[CartBase] EF3 slot %d restored\n", cb->ef3_start_slot);
    }
}

bool cart_ef3_read_dir(const cart_base_t *cb, uint8_t *dir)
{
    C64_POKE(0xDE02, 0x05); // Ultimax: ROML at $8000
    C64_POKE(EF3_SLOT_REG, 0);
    C64_POKE(0xDE00, EF3_DIR_BANK);
    C64_READ(0x8000, dir, EF3_DIR_SIZE);
    cart_ef3_select_slot(cb);
    C64_POKE(0xDE00, 0x00);

    bool valid = (memcmp(dir, ef3_dir_signature, EF3_DIR_SIGN_LEN) == 0);
    LOG("[CartBase] EF-Directory: %s\n", valid ? "valid" : "no signature");
    return valid;
}

// The system area of an EasyFlash 3 holds the EF-Directory in bank $10. Seeing its signature identifies the
// cartridge without writing to $DE01, which is what the Cart Inspector needs: on a cartridge that is not an EF3
// the slot register is a bank register. Slot 0 must be the active slot, so this only answers for a cartridge
// still showing its menu; a game slot is recognised by its EAPI instead.
bool cart_ef3_dir_visible(void)
{
    uint8_t sign[EF3_DIR_SIGN_LEN];
    C64_POKE(0xDE00, EF3_DIR_BANK);
    C64_READ(0x8000, sign, sizeof(sign));
    C64_POKE(0xDE00, 0x00);

    bool valid = (memcmp(sign, ef3_dir_signature, EF3_DIR_SIGN_LEN) == 0);
    LOG("[CartBase] EF-Directory in bank $%02X: %s\n", EF3_DIR_BANK, valid ? "found" : "absent");
    return valid;
}

void cart_ef3_slot_name(const uint8_t *dir, int slot, char *name)
{
    cart_petscii_to_ascii(name, dir + EF3_DIR_SIGN_LEN + slot * EF3_NAME_LEN, EF3_NAME_LEN);
}

int cart_ef3_pick_slot(cart_base_t *cb, int extra)
{
    uint8_t dir[EF3_DIR_SIZE];
    bool valid = cart_ef3_read_dir(cb, dir);

    // Slot 0 is the system area and not offered as a slot
    char items[EF3_NUM_SLOTS - 1][24];
    const char *list[EF3_NUM_SLOTS + 1];
    int n = EF3_NUM_SLOTS - 1;
    for (int slot = 1; slot < EF3_NUM_SLOTS; slot++) {
        char name[EF3_NAME_LEN + 1];
        cart_ef3_slot_name(dir, slot, name);
        if (!valid) {
            ui_snprintf(items[slot - 1], sizeof(items[0]), "Slot %d", slot);
        } else {
            // EasyProg shows an empty name as '-'
            ui_snprintf(items[slot - 1], sizeof(items[0]), "%d: %s", slot, name[0] ? name : "-");
        }
        list[slot - 1] = items[slot - 1];
    }
    const int whole_at = (extra & EF3_PICK_WHOLE) ? n : -1;
    if (extra & EF3_PICK_WHOLE)
        list[n++] = "Full EF3 (all slots, type 90)";
    const int erase_at = (extra & EF3_PICK_ERASE) ? n : -1;
    if (extra & EF3_PICK_ERASE)
        list[n++] = "ERASE WHOLE CART...";

    int choice = u2p_ui_menu("EasyFlash 3 slot", list, n);
    if (choice < 0 || choice >= n) {
        return EF3_PICKED_NONE;
    }
    if (choice == whole_at) {
        cb->ef3_whole = true;
        cb->ef3_slot = 0;
        cb->ef3_name[0] = 0;
        cart_ef3_select_slot(cb);
        LOG("[CartBase] EF3: full EF3 picked\n");
        return EF3_PICKED_WHOLE;
    }
    if (choice == erase_at)
        return EF3_PICKED_ERASE;
    cb->ef3_whole = false;
    cb->ef3_slot = (uint8_t)(choice + 1);
    if (valid) {
        cart_ef3_slot_name(dir, cb->ef3_slot, cb->ef3_name);
    } else {
        cb->ef3_name[0] = 0;
    }
    cart_ef3_select_slot(cb);
    LOG("[CartBase] EF3 slot %d picked: '%s'\n", cb->ef3_slot, cb->ef3_name);
    return EF3_PICKED_SLOT;
}

void cart_petscii_to_ascii(char *dst, const uint8_t *src, int len)
{
    int n = 0;
    for (; n < len && src[n]; n++) {
        uint8_t c = src[n];
        if (c >= 0x41 && c <= 0x5A) {
            c += 0x20; // lower case
        } else if (c >= 0x61 && c <= 0x7A) {
            c -= 0x20; // upper case (shifted letters)
        } else if (c >= 0xC1 && c <= 0xDA) {
            c -= 0x80; // upper case
        } else if ((c < 0x20 || c > 0x40) && c != 0x5B && c != 0x5D) {
            c = '?';
        }
        dst[n] = (char)c;
    }
    dst[n] = 0;
}

void cart_ascii_to_petscii(uint8_t *dst, const char *src, int len)
{
    int n = 0;
    for (; n < len && src[n]; n++) {
        uint8_t c = (uint8_t)src[n];
        if (c >= 'a' && c <= 'z') {
            c -= 0x20;
        } else if (c >= 'A' && c <= 'Z') {
            c += 0x80;
        }
        dst[n] = c;
    }
    for (; n < len; n++) {
        dst[n] = 0;
    }
}

// =========================================================================
//  GMod2 detection
// =========================================================================

bool cart_detect_gmod2(void)
{
    // GMod2 detection: two-stage approach.
    //
    // Stage 1: EEPROM presence test (M93C86 serial read via $DE00).
    //   GMod2 is the only cart type with a serial EEPROM.
    //   Read word 0 twice — consistent = EEPROM present.
    //
    // Stage 2 (fallback): If EEPROM reads all-zero or all-FF (empty/absent),
    //   check if "high" banks (64, 128) show identical data.
    //   On GMod2, $DE00 bits 6-7 are control signals (not banking),
    //   so banks 64/128 read the same.
    //   On a real large cart (Ocean/GMod3), they'd have different content.

    // --- Stage 1: EEPROM ---
    uint16_t w0 = eeprom_read_word(0);
    uint16_t w1 = eeprom_read_word(1);
    uint16_t w0_verify = eeprom_read_word(0);
    C64_POKE(0xDE00, 0x00);

    LOG("[CartBase] GMod2 EEPROM test: word0=$%04X word1=$%04X verify=$%04X\n", w0, w1, w0_verify);

    if (w0 == w0_verify && w0 != w1) {
        LOG("[CartBase] GMod2 confirmed (EEPROM present)\n");
        return true;
    }

    if (w0 == w0_verify && w0 != 0xFFFF && w0 != 0x0000) {
        LOG("[CartBase] GMod2 likely (EEPROM uniform data)\n");
        return true;
    }

    // --- Stage 2: High-bank duplicate test ---
    LOG("[CartBase] GMod2 EEPROM unclear, trying high-bank test...\n");

    uint8_t ref[256], b64[256], b128[256];

    cart_switch_bank(0, 0);
    C64_READ(0x8000, ref, 256);

    C64_POKE(0xDE00, 64); // bit 6 = EEPROM CS on GMod2, bank 64 on Ocean
    C64_READ(0x8000, b64, 256);

    C64_POKE(0xDE00, 128); // bit 7 = flash WE on GMod2, bank 128 on Ocean
    C64_READ(0x8000, b128, 256);

    C64_POKE(0xDE00, 0x00);

    bool b64_same = (memcmp(b64, b128, 256) == 0);
    bool b64_is_b0 = (memcmp(ref, b64, 256) == 0);

    LOG("[CartBase] High-bank test: b64==b128: %s, b64==b0: %s\n", b64_same ? "YES" : "NO",
        b64_is_b0 ? "YES" : "NO");

    if (b64_same && !b64_is_b0) {
        // Banks 64 and 128 are identical but different from bank 0.
        // → $DE00 bits 6-7 are control signals, not banking.
        // → Upper bits disturb the bus equally → same garbage.
        // → This is GMod2 behavior.
        LOG("[CartBase] GMod2 confirmed (high banks identical, control bits)\n");
        return true;
    }

    LOG("[CartBase] Not GMod2\n");
    return false;
}

// =========================================================================
//  GMod2 EEPROM read — M93C86 serial protocol via $DE00
//
//  $DE00 bit layout for EEPROM access:
//    Bit 7 (read):  Data Out (DO)
//    Bit 6 (write): Chip Select (CS)
//    Bit 5 (write): Clock (CLK)
//    Bit 4 (write): Data In (DI)
//
//  M93C86 in 16-bit word mode (ORG=1):
//    READ command: opcode "110" + 10-bit address → 16 data bits out
// =========================================================================

#define EEPROM_CS  0x40
#define EEPROM_CLK 0x20
#define EEPROM_DI  0x10
#define EEPROM_DO  0x80

static void eeprom_clock_bit(int di_bit)
{
    uint8_t val = EEPROM_CS | (di_bit ? EEPROM_DI : 0);
    C64_POKE(0xDE00, val);
    C64_POKE(0xDE00, val | EEPROM_CLK);
    C64_POKE(0xDE00, val);
}

static uint16_t eeprom_read_word(int address)
{
    C64_POKE(0xDE00, EEPROM_CS);

    // Send READ: opcode "110" + 10-bit address = 13 bits (MSB first)
    uint16_t cmd = (0x6 << 10) | (address & 0x3FF);
    for (int bit = 12; bit >= 0; bit--) {
        eeprom_clock_bit((cmd >> bit) & 1);
    }

    // Read 16 data bits (MSB first)
    uint16_t data = 0;
    for (int bit = 15; bit >= 0; bit--) {
        C64_POKE(0xDE00, EEPROM_CS);
        C64_POKE(0xDE00, EEPROM_CS | EEPROM_CLK);
        if (C64_PEEK(0xDE00) & EEPROM_DO) {
            data |= (1 << bit);
        }
    }

    C64_POKE(0xDE00, 0x00);
    return data;
}

bool cart_read_gmod2_eeprom(uint8_t *buf)
{
    // Verify EEPROM is present by reading word 0 twice
    uint16_t w0 = eeprom_read_word(0);
    uint16_t w0_verify = eeprom_read_word(0);
    if (w0 != w0_verify) {
        LOG("[CartBase] EEPROM: inconsistent reads — no EEPROM\n");
        C64_POKE(0xDE00, 0x00);
        return false;
    }

    LOG("[CartBase] Reading 2KB EEPROM (word0=$%04X)...\n", w0);
    for (int addr = 0; addr < 1024; addr++) {
        uint16_t w = eeprom_read_word(addr);
        buf[addr * 2] = (uint8_t)(w >> 8);
        buf[addr * 2 + 1] = (uint8_t)(w & 0xFF);
    }
    LOG("[CartBase] EEPROM read complete\n");

    C64_POKE(0xDE00, 0x00);
    return true;
}

// =========================================================================
//  GMod2 EEPROM write — M93C86 EWEN, EWDS and WRITE
//
//  Every command starts with CS rising while CLK is low (eeprom_read_word
//  and the deselect before each command ensure that). A WRITE starts when
//  CS goes low; with CS high again DO reads 0 while the word is written and
//  1 when ready (up to about 10 ms on the real chip; VICE and TRX64 show
//  busy for one read).
// =========================================================================

#define EEPROM_READY_TIMEOUT_MS 100

uint16_t cart_gmod2_eeprom_read_word(int address) { return eeprom_read_word(address); }

// Clocks count bits in, MSB first
static void eeprom_send(uint32_t bits, int count)
{
    for (int bit = count - 1; bit >= 0; bit--) {
        eeprom_clock_bit((bits >> bit) & 1);
    }
}

void cart_gmod2_eeprom_write_enable(bool enable)
{
    C64_POKE(0xDE00, 0x00);
    C64_POKE(0xDE00, EEPROM_CS);
    // Start bit, opcode 00, address 11xxxxxxxx (EWEN) or 00xxxxxxxx (EWDS)
    eeprom_send((1UL << 12) | (enable ? (3UL << 8) : 0), 13);
    C64_POKE(0xDE00, 0x00);
    LOG("[CartBase] EEPROM %s\n", enable ? "EWEN" : "EWDS");
}

bool cart_gmod2_eeprom_write_word(int address, uint16_t data)
{
    C64_POKE(0xDE00, 0x00);
    C64_POKE(0xDE00, EEPROM_CS);
    // Start bit, opcode 01, 10-bit address, 16 data bits
    eeprom_send((1UL << 28) | (1UL << 26) | ((uint32_t)(address & 0x3FF) << 16) | data, 29);
    C64_POKE(0xDE00, 0x00);
    C64_POKE(0xDE00, EEPROM_CS);

    bool ready = false;
    uint32_t start = g_api->sys->tick_ms();
    for (int reads = 1; !ready; reads++) {
        ready = (C64_PEEK(0xDE00) & EEPROM_DO) != 0;
        if (!ready && reads >= 2 && (g_api->sys->tick_ms() - start) > EEPROM_READY_TIMEOUT_MS) {
            break;
        }
    }
    C64_POKE(0xDE00, 0x00);
    if (!ready) {
        LOG("[CartBase] EEPROM write of word %d timed out\n", address);
    }
    return ready;
}

// =========================================================================
//  Bank count via wrap-around
// =========================================================================

static uint32_t hash_bank(void)
{
    // FNV-1a over full 8K of ROML
    C64_READ(0x8000, s_bank_buf, 0x2000);
    uint32_t h = 0x811C9DC5;
    for (int i = 0; i < 0x2000; i++) {
        h ^= s_bank_buf[i];
        h *= 0x01000193;
    }
    return h;
}

int cart_count_banks(void)
{
    // Hash bank 0 and several probe banks for wrap detection.
    // Strategy: for each candidate size S, check if bank S == bank 0.
    // If not, check if bank S == bank S*2 (higher bit doesn't matter).
    // This catches GMod2-like carts where control bits make bank 64+
    // look different from bank 0, but bank 128==256==512 (bit 7+8 same effect).

    cart_switch_bank(0, 0);
    for (volatile int d = 0; d < 100; d++) {
    }
    uint32_t ref = hash_bank();

    static const int boundaries[] = { 8, 16, 32, 64, 128, 256, 512 };
    uint32_t hashes[7];
    LOG("[CartBase] Bank 0 hash: %08X\n", ref);

    // Collect all hashes first
    for (int b = 0; b < 7; b++) {
        cart_switch_bank(boundaries[b], 0);
        for (volatile int d = 0; d < 100; d++) {
        }
        hashes[b] = hash_bank();
        LOG("[CartBase] Bank %d hash: %08X%s\n", boundaries[b], hashes[b], (hashes[b] == ref) ? " == bank0" : "");
    }
    cart_switch_bank(0, 0);

    // Find wrap: first boundary where bank N == bank 0
    int result = 512;
    for (int b = 0; b < 7; b++) {
        if (hashes[b] == ref) {
            result = boundaries[b];
            break;
        }
    }

    // If no direct wrap found, check from the top:
    // if bank 256 == bank 512, the top bit doesn't matter → max 256 banks
    // if bank 128 == bank 256, next bit also doesn't matter → max 128 banks
    // etc. But stop when hashes diverge.
    if (result == 512) {
        for (int b = 5; b >= 0; b--) { // 256 down to 8
            if (hashes[b] == hashes[b + 1]) {
                result = boundaries[b];
            } else {
                break;
            }
        }
    }

    LOG("[CartBase] Bank wrap at %d\n", result);
    return result;
}

// =========================================================================
//  Bank scanning
// =========================================================================

// True if the 8K at addr reads all $FF. Reads in 256-byte steps and stops at
// the first step with data, like the byte loop in the firmware.
static bool chip_empty(uint16_t addr)
{
    uint8_t buf[256];
    for (int offs = 0; offs < 0x2000; offs += 256) {
        C64_READ((uint16_t)(addr + offs), buf, 256);
        for (int i = 0; i < 256; i++) {
            if (buf[i] != 0xFF) {
                return false;
            }
        }
    }
    return true;
}

void cart_scan_all_banks(uint8_t *status_lo, uint8_t *status_hi, int max_banks, bool has_romh, uint16_t romh_addr)
{
    for (int bank = 0; bank < max_banks; bank++) {
        cart_switch_bank(bank, 0);

        // Check ROML ($8000-$9FFF)
        bool roml_empty = chip_empty(0x8000);
        status_lo[bank] = roml_empty ? BANK_EMPTY : BANK_FILLED;

        if (has_romh) {
            bool romh_empty = chip_empty(romh_addr);
            status_hi[bank] = romh_empty ? BANK_EMPTY : BANK_FILLED;
        }

        if (bank < 4 || (bank & 15) == 0) {
            if (has_romh) {
                LOG("[CartBase] Bank %3d: LO=%s HI=%s\n", bank, status_lo[bank] == BANK_EMPTY ? "empty" : "data",
                    status_hi[bank] == BANK_EMPTY ? "empty" : "data");
            } else {
                LOG("[CartBase] Bank %3d: %s\n", bank, status_lo[bank] == BANK_EMPTY ? "empty" : "data");
            }
        }
    }
}

// =========================================================================
//  Endian helpers (big-endian CRT format)
// =========================================================================

void cart_put_word(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v);
}

void cart_put_dword(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

uint16_t cart_get_word(const uint8_t *p) { return ((uint16_t)p[0] << 8) | p[1]; }

uint32_t cart_get_dword(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

// =========================================================================
//  Bank map drawing (shared by Dumper + Writer UIs)
// =========================================================================

int cart_bank_color(uint8_t status)
{
    switch (status) {
    case BANK_UNKNOWN:
        return 11; // dark gray
    case BANK_EMPTY:
        return 12; // medium gray
    case BANK_FILLED:
        return 7; // yellow
    case BANK_ERASING:
        return 8; // orange
    case BANK_WRITING:
        return 3; // cyan
    case BANK_VERIFIED:
        return 5; // green
    case BANK_ERROR:
        return 2; // red
    default:
        return 1; // white
    }
}

// Draw a single 16-column hex grid for one chip
// label: "ROML" or "ROMH" (NULL = no label, used for 8K carts)
// Layout: "ROML 00: X X X ..." or "     10: X X X ..."


