// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FLASH_H
#define FLASH_H
#include <stdint.h>

#define MGMT            0x43C00000u     // pynq_mgmt.v on M_AXI_GP0
#define FLASH_SIZE      0x01000000u     // the W25Q128 the application expects
#define FLASH_BLOCK     0x1000u         // what is written back to the card in one piece

extern uint8_t *const flash_image;      // FLASH_SIZE bytes in the DDR
extern uint8_t flash_dirty[FLASH_SIZE / FLASH_BLOCK];
extern uint32_t flash_writes;           // counts every change of the image

void flash_init(void);                  // after the image is in place
int  flash_poll(void);                  // serves one access of the application; 0 if none was waiting

// card.c: the SD card that keeps the image
int  card_init(void);                   // 1: a card of ours is there and its image is in flash_image
void card_poll(void);                   // writes changed blocks back, a little at a time

// eth.c: frames between the application's MAC and the board's Ethernet
void eth_init(void);
void eth_poll(void);
#endif
