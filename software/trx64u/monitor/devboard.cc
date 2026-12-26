// devboard.h over the base's classes, as the UCI library uses them (../uci): the file manager, the network interfaces and lwIP's address table.
// PROVENANCE: the packet header follows Gideon Zweijtzer's DataStreamer (software/io/network/data_streamer.cc calculate_udp_headers), the RAM volume the
// firmware's filesystem/ramdisk.cc (both GPL-3.0), as MultiCore's netops.cc and tempdisk.cc carry them.
#include "libapi.h"
#include "libslot.h"
#include "libslots.h"
#include "c64cart_api.h"
#include "cbm1541_api.h"
#include "drvtab.h"
#include "monlib.h"
extern "C" {
#include "../trxmon/mlib.h"
}
#include "devboard.h"
#include "filemanager.h"
#include "file_device.h"
#include "filesystem_fat.h"
#include "blockdev_ram.h"
#include "network_interface.h"
#include "u64.h"
#include "lwip/etharp.h"
#include "lwip/inet.h"
#include <stddef.h>
#include <string.h>

extern uint8_t __ram_disk_start;
extern uint8_t __ram_disk_limit;
extern "C" uint32_t get_fattime(void);

// ---- the streams -------------------------------------------------------------------------------------------------------------------------------
// The MAC of an address in the table lwIP keeps for its own answers, whichever interface it stands under
static bool known_mac(uint32_t ip, uint8_t *mac)
{
    bool found = false;
    portENTER_CRITICAL();
    for (size_t i = 0; i < ARP_TABLE_SIZE && !found; i++) {
        ip4_addr_t *a;
        struct netif *n;
        struct eth_addr *e;
        if (etharp_get_entry(i, &a, &n, &e) && a->addr == ip) {
            memcpy(mac, e->addr, 6);
            found = true;
        }
    }
    portEXIT_CRITICAL();
    return found;
}

const char *devboard_stream(int id, const char *ip, uint16_t port)
{
    NetworkInterface *lan = 0;
    for (int i = 0; i < NetworkInterface::getNumberOfInterfaces() && !lan; i++) {
        NetworkInterface *n = NetworkInterface::getInterface(i);
        lan = n && !n->is_wireless() ? n : 0;
    }
    if (!lan || !lan->is_link_up()) {
        return "the board's network cable is not connected (the FPGA sends the picture and the sound through it)";
    }
    union { uint32_t w[3]; uint8_t b[12]; } own;            // address, mask, gateway
    lan->getIpAddr(own.b);
    if (!own.w[0]) {
        return "the board has no address on its network cable yet";
    }
    uint32_t to = inet_addr(ip);
    uint8_t h[42] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x00,                                      // the two MACs, IPv4
                      0x45, 0x00, 0x00, 0x1C, 0xBB, 0xBB, 0x40, 0x00, 0x40, 0x11, 0x00, 0x00,              // the FPGA puts in the lengths
                      0, 0, 0, 0, 0, 0, 0, 0, (uint8_t)(id ? 0xD4 : 0xD0), 0x00, (uint8_t)(port >> 8), (uint8_t)port, 0x00, 0x08, 0x00, 0x00 };
    // the connection's own packets go to this MAC: the computer's, or the router's when the computer is in another network
    if (!known_mac(to, h) && !known_mac(own.w[2], h)) {
        return "the connection's computer is not in the board's address table";
    }
    lan->getMacAddr(h + 6);
    memcpy(h + 26, &own.w[0], 4);
    memcpy(h + 30, &to, 4);
    uint32_t sum = 0;
    for (int i = 14; i < 34; i += 2) {
        sum += (uint32_t)h[i] << 8 | h[i + 1];
    }
    while (sum >> 16) {
        sum = (sum >> 16) + (sum & 0xFFFF);
    }
    h[24] = (uint8_t)~(sum >> 8);
    h[25] = (uint8_t)~sum;
    volatile uint8_t *hw = (volatile uint8_t *)U64_UDP_BASE + 64 * id;
    for (int i = 0; i < 42; i++) {
        hw[i] = h[i];
    }
    U64_ETHSTREAM_ENA |= (uint8_t)(1 << id);
    return 0;
}

// ---- the RAM volume ----------------------------------------------------------------------------------------------------------------------------
// The base's window for its Temp disk (linker.x, 0x02000000-0x02FFFFFF). The base mounts that only without the MultiCore host; our gateware has no master
// there. AM_HID in the root's entry: FileManager::get_directory leaves it out, and the menu, FTP and the file calls list through that.
#define RAM_VOLUME DEVBOARD_RAM_VOLUME
static FileDevice *s_ram;

const char *devboard_ram_folder(void)
{
    if (!s_ram) {
        if (FileDevice::find("Temp")) {
            return 0;                                       // the base uses the window itself
        }
        const int size = (int)(&__ram_disk_limit - &__ram_disk_start);
        BlockDevice *blk = new BlockDevice_Ram(&__ram_disk_start, 512, size / 512);
        {
            Partition part(blk, 0, 0, 0);
            FileSystemFAT fs(&part);
            fs.format("C64RE");
        }
        FileDevice *d = new FileDevice(blk, RAM_VOLUME, "C64RE");
        d->attach_disk(512);
        if (d->probe() < 0) {
            delete d;
            delete blk;
            return 0;
        }
        d->get_file_info()->attrib |= AM_HID;
        FileManager::getFileManager()->add_root_entry(d);
        s_ram = d;
    }
    return "/" RAM_VOLUME "/c64re";
}

uint32_t devboard_ram_free(void)
{
    if (!s_ram) {
        return 0;
    }
    FileManager *fm = FileManager::getFileManager();
    Path *p = fm->get_new_path("c64re");
    p->cd("/" RAM_VOLUME);
    uint32_t clusters = 0, bytes = 0;
    FRESULT r = fm->get_free(p, clusters, bytes);
    fm->release_path(p);
    return r == FR_OK ? clusters * bytes : 0;
}

static void say(char *msg, int msglen, const char *text)
{
    sbuf_t b;
    sb_init(&b, msg, msglen);
    sb_put(&b, text);
    sb_str(&b);
}

// ---- the cartridge and the disk ----------------------------------------------------------------------------------------------------------------
static_assert(LIBSLOT_c64cart_MAJOR == 1 && LIBSLOT_cbm1541_MAJOR == 1, "the majors read here");
#define TABLE(T, slot, member) ((const T *)table(slot, offsetof(T, member) + sizeof(((T *)0)->member)))
static const void *table(unsigned slot, uint32_t need)
{
    uint32_t size = 0;
    const void *t = lib_slot(slot, &size);
    return t && size >= need ? t : 0;
}

uint16_t devboard_cart_writes(void)
{
    if (!g_mon_api->io) {
        return 0;
    }
    uint16_t a = DRV_c64cart_wr_count_RD(), b;
    while ((b = DRV_c64cart_wr_count_RD()) != a) {          // the low byte's read latches the high one, for the base's reader too
        a = b;
    }
    return a;
}

int devboard_cart_crt(void)
{
    const C64CartApi *k = TABLE(C64CartApi, LIBSLOT_c64cart, crt_type);
    return k && k->active() ? k->crt_type() : -1;
}

uint8_t devboard_cart_hw(void) { return g_mon_api->io ? g_mon_api->io->cart_rd(DRV_cart_regs_type_ADDR - DRV_cart_regs_ADDR) : 0; }

int devboard_cart_save(const char *path, char *msg, int msglen)
{
    const C64CartApi *k = TABLE(C64CartApi, LIBSLOT_c64cart, save);
    if (!k) {
        say(msg, msglen, "no cartridge library");
        return 1;
    }
    if (k->save(path, msg, msglen)) {
        return 1;
    }
    if (k->crt_type() != 60) {
        return 0;
    }
    // GMod2: c64cart.save writes the flash; the saved game is in the EEPROM, a packet of 2 KB at $DE00 as the base's own write-back makes it
    static uint8_t chip[16 + 2048] = { 'C', 'H', 'I', 'P', 0, 0, 0x08, 0x10, 0, 2, 0, 0, 0xDE, 0x00, 0x08, 0x00 };
    k->eeprom_get(chip + 16);
    const SvcFs *fs = g_mon_api->fs;
    SvcFile *f = fs->open(path, true);
    bool ok = f && fs->write(f, fs->fsize(f), chip, sizeof(chip)) && fs->sync(f);
    if (f) {
        fs->close(f);
    }
    if (!ok) {
        say(msg, msglen, "the EEPROM could not be written");
    }
    return ok ? 0 : 1;
}

bool devboard_disk_pending(void)
{
    const Cbm1541Api *d = TABLE(Cbm1541Api, LIBSLOT_cbm1541, media_pending);
    return d && d->media_pending();
}

int devboard_disk_flush(char *msg, int msglen)
{
    const Cbm1541Api *d = TABLE(Cbm1541Api, LIBSLOT_cbm1541, media_flush);
    return d ? d->media_flush(msg, msglen) : 0;
}

uint32_t devboard_clock(void) { return get_fattime(); }

uint32_t devboard_file_time(const char *path)
{
    FileInfo info(128);
    return FileManager::getFileManager()->fstat(path, info) == FR_OK ? (uint32_t)info.date << 16 | info.time : 0;
}
