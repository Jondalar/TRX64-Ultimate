// The cartridge flash of a .c64rering (U51): the machine's image is 16 KB a bank, ROML then ROMH; the "cartFlash" node is in TRX64's order
// (c64re_cart.rs writable_from_flat): EasyFlash all ROML halves, then all ROMH halves; GMod2 and MegaByter the ROML halves only, GMod2's 93C86 behind
// them; TwoMegabyter as the image. Pure functions: tests/ringfile checks them on the host.
#ifndef TRX_FLASHORDER_H
#define TRX_FLASHORDER_H

#include <stdint.h>

#define TRX_FLASH_HALF   0x2000u
#define TRX_EEPROM_BYTES 2048       // the 93C86 of a GMod2

// The cartridge banks on one register at $DE00 (Ocean, Magic Desk, GMod2): TRX64 keeps the byte written as "controlRegister", its bank bits as
// "currentBank". type: C64_CARTRIDGE_TYPE.
static inline bool trx_c64re_cart_one_reg(uint8_t type) { return (type & 0x1F) == 0x08 || (type & 0x1F) == 0x09; }

#define FLASH_NONE   0
#define FLASH_LO_HI  1      // every ROML half, then every ROMH half
#define FLASH_LO     2      // the ROML halves
#define FLASH_PLAIN  3
static inline int flash_order(uint8_t type)
{
    return (type & 0x1F) == 0x11 ? FLASH_LO_HI : type == 0x0F || type == 0x48 ? FLASH_LO : type == 0x2F ? FLASH_PLAIN : FLASH_NONE;
}

// The node's bytes for an image of `flat` bytes, 0 for a type without such a node
static inline uint32_t trx_c64re_flash_file_len(uint8_t type, uint32_t flat)
{
    if (flat % (2 * TRX_FLASH_HALF)) {
        return 0;
    }
    switch (flash_order(type)) {
    case FLASH_LO_HI:
    case FLASH_PLAIN: return flat;
    case FLASH_LO:    return flat / 2 + (type == 0x48 ? TRX_EEPROM_BYTES : 0);
    default:          return 0;
    }
}

// The image offset of the node's byte `off`, below the EEPROM; it runs on to the next multiple of 8 KB
static inline uint32_t trx_c64re_flash_flat_at(uint8_t type, uint32_t flat, uint32_t off)
{
    int order = flash_order(type);
    if (order == FLASH_PLAIN || order == FLASH_NONE) {
        return off;
    }
    uint32_t hi = order == FLASH_LO_HI && off >= flat / 2 ? TRX_FLASH_HALF : 0;
    uint32_t in = hi ? off - flat / 2 : off;
    return in / TRX_FLASH_HALF * (2 * TRX_FLASH_HALF) + hi + in % TRX_FLASH_HALF;
}

#endif
