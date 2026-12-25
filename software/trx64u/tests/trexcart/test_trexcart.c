/* The cartridge tools of trex_crt (apps/trex_crt/src, the files the sub-app is built from) against models of cartridges on the port: what DUMP and FLASH
   take a cartridge for, a whole dump and a whole write (issue #75). The models follow docs/specs/PROP-002-cartridge-mapping-descriptor.md §8; a read
   nothing drives returns the value of the last bus cycle. A model is not the cartridge: the board test stays. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cart_dumper.h"
#include "cart_writer.h"
#include "trex_ui.h"

enum { NONE, MEGA, MEGA8, GMOD2, MAGICDESK, MEGABYTER, EASYFLASH };
static int kind;
static uint8_t ram[65536], *rom;            // rom: ROML banks of 8 KB, for the EasyFlash followed by its ROMH banks
static uint32_t rom_size;
static uint8_t de00, de02, df00, bus, efram[256];
static uint32_t slot_ctrl, now;
static int resets;

// ---- the flash of the C64MegaCart: AMD commands at $AAA/$555, status while busy --------------------------------------------------------------------------
static int fl_state, fl_busy;
static uint8_t fl_status;
static void flash_write(uint32_t a, uint8_t v)
{
    uint32_t c = a & 0xFFF;
    if (fl_busy)
        return;
    switch (fl_state) {
    case 0: fl_state = (c == 0xAAA && v == 0xAA) ? 1 : 0; break;
    case 1: fl_state = (c == 0x555 && v == 0x55) ? 2 : 0; break;
    case 2: fl_state = (c == 0xAAA && v == 0xA0) ? 3 : (c == 0xAAA && v == 0x80) ? 4 : 0; break;
    case 3: rom[a] &= v; fl_status = (uint8_t)(~v & 0x80); fl_busy = 2; fl_state = 0; break;
    case 4: fl_state = (c == 0xAAA && v == 0xAA) ? 5 : 0; break;
    case 5: fl_state = (c == 0x555 && v == 0x55) ? 6 : 0; break;
    case 6:
        if (c == 0xAAA && v == 0x10) {
            memset(rom, 0xFF, rom_size);
            fl_status = 0x00;
            fl_busy = 5;
        }
        fl_state = 0;
        break;
    }
}

// ---- the EEPROM of the GMod2, READ only -------------------------------------------------------------------------------------------------------------------
static uint32_t ee_in;
static int ee_n, ee_out;
static uint8_t ee_do(void) { return ee_out > 0 && ee_out <= 16 ? (uint8_t)(((0x1234 + (ee_in & 0x3FF)) >> (16 - ee_out)) & 1) : 0; }
static void ee_reg(uint8_t v)
{
    if (!(v & 0x40)) {
        ee_n = ee_out = 0;
        ee_in = 0;
    } else if ((v & 0x20) && !(de00 & 0x20)) {
        if (ee_n < 13) {
            ee_in = (ee_in << 1) | ((v >> 4) & 1);
            ee_n++;
        } else {
            ee_out++;
        }
    }
}

// ---- the lines and the bus --------------------------------------------------------------------------------------------------------------------------------
uint8_t model_pins(void)                    // b1 EXROM, b0 GAME, as they read outside a write cycle
{
    switch (kind) {
    case MEGA: case MEGA8: return (df00 & 0x80) ? 3 : 1;
    case GMOD2: return (de00 & 0xC0) == 0xC0 ? 2 : (de00 & 0x40) ? 3 : 1;
    case MAGICDESK: return (de00 & 0x80) ? 3 : 1;
    case MEGABYTER: return (de02 & 3) == 3 ? 2 : 1;
    case EASYFLASH: return (de02 & 7) == 4 ? 3 : (de02 & 7) == 7 ? 0 : (de02 & 7) == 6 ? 1 : 2;
    }
    return 3;
}
static uint32_t rom_at(uint16_t a)
{
    uint32_t bank = de00;
    if (kind == MEGA8)
        bank |= (uint32_t)(df00 & 0x3F) << 8;
    if (kind == GMOD2 || kind == MAGICDESK || kind == EASYFLASH)
        bank &= 0x3F;
    if (kind == MEGABYTER)
        bank &= 0x7F;
    uint32_t o = bank * 0x2000u + (a & 0x1FFF);
    if (kind == EASYFLASH && a >= 0xA000)
        o += 64 * 0x2000u;
    return o % rom_size;
}
static uint8_t rd(uint16_t a)
{
    uint8_t p = model_pins();
    if (a >= 0xDE00 && a < 0xE000) {
        if (kind == EASYFLASH && a >= 0xDF00)
            return efram[a & 255];
        if (kind == GMOD2 && a == 0xDE00)
            return (uint8_t)((bus & 0x7F) | (ee_do() << 7));
        return bus;
    }
    if (a >= 0x8000 && a < 0xA000 && p != 3) {
        uint32_t o = rom_at(a);
        if ((kind == MEGA || kind == MEGA8) && fl_busy) {
            fl_busy--;
            return fl_status;
        }
        return rom[o];
    }
    if ((a >= 0xE000 && p == 2) || (a >= 0xA000 && a < 0xC000 && p == 0))
        return rom[rom_at(a)];
    return ram[a];                          // stands for the KERNAL and BASIC as well
}
static void wr(uint16_t a, uint8_t v)
{
    if (a >= 0xDE00 && a < 0xE000) {
        switch (kind) {
        case MEGA: case MEGA8:              // each register answers in its whole page
            if (a < 0xDF00) de00 = v; else df00 = v;
            break;
        case GMOD2: if (a == 0xDE00) { ee_reg(v); de00 = v; } break;
        case MAGICDESK: if (a < 0xDF00) de00 = v; break;
        case MEGABYTER: if (a == 0xDE00) de00 = v; else if (a == 0xDE02) de02 = v; break;
        case EASYFLASH: if (a >= 0xDF00) efram[a & 255] = v; else if (a & 2) de02 = v; else de00 = v; break;
        }
        return;
    }
    if ((kind == MEGA || kind == MEGA8) && a >= 0xE000 && (df00 & 0xC0) == 0xC0) {
        if (slot_ctrl & 2)                  // ROM_WR_EN
            flash_write(rom_at(a), v);
        return;
    }
    ram[a] = v;
}

// ---- the application's tables -----------------------------------------------------------------------------------------------------------------------------
static void ram_read(uint32_t a, void *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        ((uint8_t *)p)[i] = bus = rd((uint16_t)(a + i));
}
static void ram_write(uint32_t a, const void *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        bus = ((const uint8_t *)p)[i];
        wr((uint16_t)(a + i), bus);
    }
}
static void memonly(bool on) { (void)on; }
static void cart_wr(uint32_t r, uint8_t v) { (void)r; (void)v; }

static uint32_t slot_reg(uint32_t off)
{
    if ((off & ~3u) == 0)
        return 0x32585254;                  // "TRX2"
    if ((off & ~3u) == SLOT_CTRL_OFF)
        return slot_ctrl;
    if ((off & ~3u) == SLOT_STATUS_OFF)
        return SLOT_ST_BLOCK | SLOT_ST_ARMED | SLOT_ST_EXT_ROM | SLOT_ST_EXT_IO | model_pins() | ((slot_ctrl & 2) ? SLOT_ST_WR_EN : 0);
    return 0;
}
uint8_t mock_trx_rd8(uint32_t off) { return (uint8_t)(slot_reg(off) >> (8 * (off & 3))); }
void mock_trx_wr8(uint32_t off, uint8_t v)
{
    if ((off & ~3u) == SLOT_CTRL_OFF)
        slot_ctrl = (slot_ctrl & ~(0xFFu << (8 * (off & 3)))) | ((uint32_t)v << (8 * (off & 3)));
}

static int verbose;
static int t_log(const char *f, ...)
{
    if (verbose) {
        va_list ap;
        va_start(ap, f);
        vprintf(f, ap);
        va_end(ap);
    }
    return 0;
}
static void t_delay(uint32_t ms) { now += ms; }
static uint32_t t_tick(void) { return now += 1; }
static int t_reset(void) { resets++; return 0; }
static void *f_open(const char *p, const char *m) { return fopen(p, strchr(m, 'w') ? "wb" : "rb"); }
static int f_read(void *b, int s, int n, void *f) { return (int)fread(b, (size_t)s, (size_t)n, f); }
static int f_write(const void *b, int s, int n, void *f) { return (int)fwrite(b, (size_t)s, (size_t)n, f); }
static int f_seek(void *f, long o, int w) { return fseek(f, o, w); }
static long f_tell(void *f) { return ftell(f); }
static int f_close(void *f) { return fclose(f); }
static int f_exists(const char *p, const char *n)
{
    char s[600];
    snprintf(s, sizeof s, "%s/%s", p, n);
    FILE *f = fopen(s, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

static char popups[2000], tmpdir[300];
static int menu_pick = -1;
int u2p_ui_popup_buttons(const char *msg, uint8_t b)
{
    strncat(popups, msg, sizeof(popups) - strlen(popups) - 2);
    strcat(popups, "|");
    if (menu_pick >= 0 && !strncmp(msg, "Detected", 8))
        return BUTTON_NO;                   // the person wants the list
    return (b & BUTTON_YES) ? BUTTON_YES : BUTTON_OK;
}
void u2p_ui_popup(const char *t, const char *m) { (void)t; u2p_ui_popup_buttons(m, BUTTON_OK); }
int u2p_ui_confirm(const char *m) { (void)m; return 1; }
static char picked[64];
int u2p_ui_menu(const char *t, const char **it, int n)
{
    (void)t;
    if (menu_pick < 0 || menu_pick >= n)
        return -1;
    snprintf(picked, sizeof picked, "%s", it[menu_pick]);
    return menu_pick;
}
int u2p_ui_menu_keys(const char *t, const char **it, int n, const char *k) { (void)k; return u2p_ui_menu(t, it, n); }
int u2p_ui_string_input(const char *t, char *b, int m) { (void)t; (void)m; strcpy(b, "dump"); return 4; }
int u2p_ui_path_input(char *b, int m) { snprintf(b, (size_t)m, "%s", tmpdir); return (int)strlen(b); }
int u2p_vsnprintf(char *b, int s, const char *f, __builtin_va_list ap) { return vsnprintf(b, (size_t)s, f, ap); }
int u2p_snprintf(char *b, int s, const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(b, (size_t)s, f, ap);
    va_end(ap);
    return n;
}

static SvcIo io;
static LibApi root;
static const u2p_sys_api_t sys = { sizeof sys, t_log, t_delay, t_tick, 0, 0 };
static const u2p_mem_api_t mem = { sizeof mem, malloc, free, realloc };
static const u2p_fs_api_t fs = { sizeof fs, f_open, f_read, f_write, f_seek, f_tell, f_close, f_exists, 0, 0 };
static const u2p_media_api_t media = { sizeof media, t_reset };
static u2p_ui_api_t ui;
static u2p_api_t api;
const u2p_api_t *g_api = &api;

// ---- the cases --------------------------------------------------------------------------------------------------------------------------------------------
static int fails, checks;
static void check(bool ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("  FAIL %s\n", what);
    }
}
static uint8_t pat(uint32_t o) { return (uint8_t)((o * 7 + (o >> 13) * 31 + (o >> 8)) ^ (o >> 16)); }

// blank_from: the banks from here on are erased ($FF); -1 none
static void plug(int k, uint32_t banks, int blank_from)
{
    cart_session_end();                     // the last case's session
    kind = k;
    free(rom);
    rom_size = banks * 0x2000u;
    rom = malloc(rom_size ? rom_size : 1);
    for (uint32_t i = 0; i < rom_size; i++)
        rom[i] = (blank_from >= 0 && i / 0x2000 >= (uint32_t)blank_from) ? 0xFF : pat(i);
    for (int i = 0; i < 65536; i++)
        ram[i] = (uint8_t)(i * 13 + (i >> 8));
    de00 = de02 = df00 = 0;
    fl_state = fl_busy = 0;
    ee_n = ee_out = 0;
    slot_ctrl = 0;
    resets = 0;
    popups[0] = 0;
    menu_pick = -1;
    memset(&g_ui, 0, sizeof g_ui);
}
static cart_dumper_t dmp;
static cart_writer_t wrt;

static void probe(const char *name, int type, int banks)
{
    char m[160];
    cart_dumper_init(&dmp);
    printf("%s: %s, type %d, %d banks\n", name, dmp.probe_result.type_name ? dmp.probe_result.type_name : "not found", dmp.probe_result.hw_type, dmp.det_banks);
    snprintf(m, sizeof m, "%s is type %d with %d banks", name, type, banks);
    check(dmp.det_banks == banks && dmp.probe_result.hw_type == type, m);
}
static bool dump_ok(int type, int banks)
{
    char p[400];
    snprintf(p, sizeof p, "%s/dump.crt", tmpdir);
    remove(p);
    cart_dumper_poll(&dmp, KEY_F3);
    FILE *f = fopen(p, "rb");
    if (!f)
        return false;
    static uint8_t h[0x40], c[0x10], b[0x2000];
    bool ok = fread(h, 1, 0x40, f) == 0x40 && h[0x17] == type && h[0x16] == 0 && h[0x18] == 0 && h[0x19] == 1;
    int n = 0;
    while (ok && fread(c, 1, 16, f) == 16) {
        uint32_t bank = (uint32_t)c[10] << 8 | c[11];
        ok = !memcmp(c, "CHIP", 4) && fread(b, 1, 0x2000, f) == 0x2000 && c[12] == 0x80 && !memcmp(b, rom + bank * 0x2000u, 0x2000);
        n++;
    }
    fclose(f);
    printf("  dump: %d chips\n", n);
    return ok && n == banks;
}

int main(int argc, char **argv)
{
    snprintf(tmpdir, sizeof tmpdir, "%s", argc > 1 ? argv[1] : "/tmp");
    verbose = argc > 2;
    io.size = sizeof io;
    io.ram_read = ram_read;
    io.ram_write = ram_write;
    io.ram_memonly = memonly;
    io.cart_wr = cart_wr;
    root.io = &io;
    ui.size = sizeof ui;
    api.size = sizeof api;
    api.sys = &sys;
    api.mem = &mem;
    api.fs = &fs;
    api.media = &media;
    api.ui = &ui;
    api.root = &root;
    core_detect();
    check(is_trx(), "the core is ours");

    plug(MEGA, 256, -1);
    probe("C64MegaCart, full", 88, 256);
    check(dump_ok(88, 256), "C64MegaCart: 256 chips of type 88 with the cartridge's bytes");
    cart_session_end();
    check(resets == 1, "the C64 is reset after the tool");

    plug(MEGA, 256, 32);
    df00 = 0x80;                            // the program switched it off, as on the cartridge of issue #75
    probe("C64MegaCart, switched off, banks 32-255 blank", 88, 256);
    check(!strstr(popups, "No cartridge"), "no 'No cartridge' for a C64MegaCart that is off");
    check(dump_ok(88, 256), "C64MegaCart, off: the dump");

    plug(MEGA, 256, 0);
    probe("C64MegaCart, erased", 88, 256);
    plug(MEGA8, 1024, -1);
    probe("C64MegaCart, 8 MB", 88, 256);
    check(strstr(popups, "more\nthan 256 banks") != NULL, "the 8 MB board is said to be read in part");

    plug(GMOD2, 64, -1);
    probe("GMod2", 60, 64);
    plug(MAGICDESK, 64, -1);
    probe("Magic Desk", 5, 64);
    menu_pick = 3;
    cart_dumper_poll(&dmp, KEY_F3);
    check(!strcmp(picked, "C64MegaCart (88)") && dmp.crt_hw_type == 88 && dmp.det_banks == 256, "C64MegaCart picked from the list");
    plug(MEGABYTER, 128, -1);
    probe("MegaByter", 86, 128);
    plug(EASYFLASH, 128, -1);
    probe("EasyFlash", 32, 64);
    plug(NONE, 0, -1);
    cart_dumper_init(&dmp);
    printf("nothing in the port: %s\n", g_ui.status);
    check(dmp.det_banks == 0 && strstr(popups, "No cartridge on the pins"), "an empty port is 'No cartridge'");

    // the writer: a CRT made by a dump goes onto a cartridge with other contents
    plug(MEGA, 256, 200);
    cart_dumper_init(&dmp);
    check(dump_ok(88, 256), "the CRT for the write");
    uint8_t *want = malloc(rom_size);
    memcpy(want, rom, rom_size);
    plug(MEGA, 256, -1);
    for (uint32_t i = 0; i < rom_size; i++)
        rom[i] = (uint8_t)~pat(i + 99);
    df00 = 0x80;
    memset(&wrt, 0, sizeof wrt);
    cart_writer_init(&wrt, tmpdir, "dump.crt");
    printf("FLASH sees: %s\n", wrt.chip ? wrt.chip->name : "nothing");
    check(wrt.chip && wrt.chip->crt_type == 88, "FLASH finds the C64MegaCart");
    if (wrt.chip) {
        cart_writer_poll(&wrt, KEY_F3);
        cart_writer_poll(&wrt, KEY_TREX_WRITE);
        printf("  write: %s\n", g_ui.status);
        check(!memcmp(rom, want, rom_size), "FLASH: the whole chip is the CRT");
        check(!(slot_ctrl & 2) && model_pins() == 1, "FLASH: the write gate is shut and the cartridge is on");
        cart_writer_poll(&wrt, KEY_F5);
        printf("  verify: %s\n", g_ui.status);
        check(strstr(g_ui.status, "FAIL") == NULL && strstr(g_ui.status, "rror") == NULL, "FLASH: verify");
        rom[77 * 0x2000 + 5] ^= 1;
        cart_writer_poll(&wrt, KEY_F5);
        printf("  verify with one wrong bit: %s\n", g_ui.status);
    }
    free(want);
    plug(MEGA8, 1024, -1);
    cart_writer_init(&wrt, "", "");
    check(!wrt.chip && strstr(popups, "not supported"), "FLASH refuses the 8 MB board");
    plug(GMOD2, 64, -1);
    cart_writer_init(&wrt, "", "");
    check(wrt.chip && wrt.chip->crt_type == 60, "FLASH finds the GMod2");
    plug(MEGABYTER, 128, -1);
    cart_writer_init(&wrt, "", "");
    check(wrt.chip && wrt.chip->crt_type == 86, "FLASH finds the MegaByter");
    plug(EASYFLASH, 128, -1);
    cart_writer_init(&wrt, "", "");
    check(wrt.chip && wrt.chip->crt_type == 32, "FLASH finds the EasyFlash");
    plug(NONE, 0, -1);

    printf("trexcart: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
