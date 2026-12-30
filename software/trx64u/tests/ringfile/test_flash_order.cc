// U51: the bank order of a .c64rering's "cartFlash" (ring/flashorder.h) against TRX64's own rule (c64re_cart.rs writable_from_flat), written
// out here a second time: the image is 16 KB a bank, ROML then ROMH; an EasyFlash node is all ROML then all ROMH, a GMod2's and a MegaByter's ROML only.
#include "../../ring/flashorder.h"

#include <stdio.h>
#include <vector>

static int bad;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad++; } } while (0)

int main()
{
    struct { uint8_t type; int banks; bool hi, plain; int tail; } c[] = {
        { 0x11, 64, true, false, 0 }, { 0x31, 256, true, false, 0 }, { 0x48, 64, false, false, 2048 }, { 0x0F, 128, false, false, 0 }, { 0x2F, 128, true, true, 0 },
    };
    for (auto &k : c) {
        uint32_t flat = uint32_t(k.banks) * 0x4000;
        std::vector<uint32_t> want;                                         // the image offset of every 8 KB of the node
        if (k.plain) {
            for (int h = 0; h < 2 * k.banks; h++) want.push_back(uint32_t(h) * 0x2000);
        } else {
            for (int b = 0; b < k.banks; b++) want.push_back(uint32_t(b) * 0x4000);
            for (int b = 0; k.hi && b < k.banks; b++) want.push_back(uint32_t(b) * 0x4000 + 0x2000);
        }
        CHECK(trx_c64re_flash_file_len(k.type, flat) == want.size() * 0x2000 + uint32_t(k.tail));
        for (size_t i = 0; i < want.size(); i++) {
            CHECK(trx_c64re_flash_flat_at(k.type, flat, uint32_t(i) * 0x2000) == want[i]);
            CHECK(trx_c64re_flash_flat_at(k.type, flat, uint32_t(i) * 0x2000 + 0x1FFF) == want[i] + 0x1FFF);
        }
    }
    CHECK(trx_c64re_flash_file_len(0x01, 0x4000) == 0 && trx_c64re_flash_file_len(0x11, 0) == 0 && trx_c64re_flash_file_len(0x11, 0x2000) == 0);
    CHECK(trx_c64re_cart_one_reg(0x48) && trx_c64re_cart_one_reg(0x28) && trx_c64re_cart_one_reg(0x69) && !trx_c64re_cart_one_reg(0x11) && !trx_c64re_cart_one_reg(0x0F));
    printf(bad ? "ringfile: %d failed\n" : "ringfile: the cartridge flash order is TRX64's\n", bad);
    return bad != 0;
}
