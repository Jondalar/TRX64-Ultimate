// SPDX-License-Identifier: GPL-3.0-or-later
// pynq_cart_desc: the cartridge's mapping descriptor for an application that
// writes none. cart_slot.v switches a cartridge on only with a descriptor
// (trx_io page 4, cores/icepi/c64_cartridge.v), which TRX64's own application
// writes per cartridge type. Gideon's application writes CART_TYPE alone; for
// it the descriptor is the one tools/gen_cart_descriptors.py holds for that
// type (cart_desc_app.vh, made by the build), so its boot cartridge (Run PRG,
// DMA load: type 0x41, a plain 8K cartridge) and its CRT files work.
// A descriptor the application did write (its VALID bit, byte 36) goes first.
module pynq_cart_desc (
    input  wire   [7:0] cart_type,      // static around the reset and the force that take it
    input  wire [343:0] app_desc,
    output wire [343:0] desc
);
`include "cart_desc_app.vh"
    assign desc = app_desc[8*36] ? app_desc : cart_desc(cart_type);
endmodule
