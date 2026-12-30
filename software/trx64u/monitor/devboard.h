// What devrpc.cc takes of the board beyond the base's tables (U52): the streams' packet headers, the RAM volume, the media libraries. Its own file, so
// tests/devrpc runs devrpc.cc on the host with fakes of these calls.
#ifndef TRX64U_DEVBOARD_H
#define TRX64U_DEVBOARD_H

#include <stdint.h>

#define DEVBOARD_RAM_VOLUME "C64RE-RAM"

// U52 D6: stream `id` (0 video, 1 audio) to ip:port, the computer of the open RPC connection (monsrv_peer_ip). The FPGA makes the packets; the MAC in their header is the
// one the board answers that connection with. Nothing is sent to find it. Null: it runs; else the reason. The base's stream.stop stops it.
const char *devboard_stream(int id, const char *ip, uint16_t port);

// U52 D1: the folder for uploads in RAM, "/C64RE-RAM/c64re". The volume (16 MB) is made at the first call and is in no listing of the root (the menu, FTP).
// Null: this board has none.
const char *devboard_ram_folder(void);
uint32_t devboard_ram_free(void);                       // bytes free on it

// U52 D2, D5: the cartridge in the port
uint16_t devboard_cart_writes(void);                    // the gateware's count of flash operations and EEPROM writes (it wraps)
int devboard_cart_crt(void);                            // the CRT type of its file; -1: no cartridge
uint8_t devboard_cart_hw(void);                         // the hardware type the gateware runs
// Its content as it is now into a new .crt at path, a GMod2's EEPROM included. 0, or the reason in msg.
int devboard_cart_save(const char *path, char *msg, int msglen);

// U52 D2: drive A's disk. pending: a change is on its way to the file; flush: 0 when every change is in it, else the reason in msg.
bool devboard_disk_pending(void);
int devboard_disk_flush(char *msg, int msglen);

uint32_t devboard_clock(void);                          // the date and time as FAT packs them, 0 without a clock
uint32_t devboard_file_time(const char *path);          // a file's last write, packed the same way; 0: no such file

#endif
