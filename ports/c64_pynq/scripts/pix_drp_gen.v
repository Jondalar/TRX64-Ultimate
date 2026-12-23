// SPDX-License-Identifier: GPL-3.0-or-later
// Prints the MMCM DRP words of ports/c64_pynq/pynq_pix_drp.v from AMD's XAPP888
// functions, which are not ours and stay in the Vivado installation:
//   iverilog -g2012 -I <Vivado>/data/ip/xilinx/clk_wiz_v6_0 -o gen ports/c64_pynq/scripts/pix_drp_gen.v && vvp gen
// (or Vivado's own xvlog -sv -i <that folder>, xelab, xsim -R)
// One line per register: family, DRP address, mask of the bits kept (XAPP888's), value.
// Both settings are integer ones (D = 1): no fractional divider, so the registers
// the fractional outputs share with CLKOUT5 and CLKOUT6 stay as they are.
module pix_drp_gen;
`define FRAC_PRECISION 10
`define FIXED_WIDTH 32
`include "mmcm_pll_drp_func_7s_mmcm.vh"
    reg [37:0] fb, o0;
    reg [13:0] dv;
    reg [39:0] lk;
    reg [9:0]  fl;
    task w(input integer fam, input [6:0] a, input [15:0] keep, input [15:0] v);
        $display("%0d %02h %04h %04h", fam, a, keep, v & ~keep);
    endtask
    task one(input integer fam, input integer m, input integer o);
    begin
        fb = mmcm_pll_count_calc(m, 0, 50000);
        o0 = mmcm_pll_count_calc(o, 0, 50000);
        dv = mmcm_pll_divider(1, 50000);
        lk = mmcm_pll_lock_lookup(m);
        fl = mmcm_pll_filter_lookup(m, "OPTIMIZED");
        w(fam, 7'h28, 16'h0000, 16'hFFFF);
        w(fam, 7'h08, 16'h1000, o0[15:0]);
        w(fam, 7'h09, 16'h8000, o0[31:16]);
        w(fam, 7'h16, 16'hC000, {2'b00, dv[13:12], dv[11:0]});
        w(fam, 7'h14, 16'h1000, fb[15:0]);
        w(fam, 7'h15, 16'h8000, fb[31:16]);
        w(fam, 7'h18, 16'hFC00, {6'h00, lk[29:20]});
        w(fam, 7'h19, 16'h8000, {1'b0, lk[34:30], lk[9:0]});
        w(fam, 7'h1A, 16'h8000, {1'b0, lk[39:35], lk[19:10]});
        w(fam, 7'h4E, 16'h66FF, {fl[9], 2'b00, fl[8:7], 2'b00, fl[6], 8'h00});
        w(fam, 7'h4F, 16'h666F, {fl[5], 2'b00, fl[4:3], 2'b00, fl[2:1], 2'b00, fl[0], 4'h0});
    end
    endtask
    initial begin
        one(0, 25, 7);      // 50 Hz rows: 25/7 of the reference
        one(1, 16, 5);      // 60 Hz rows: 16/5 of the reference
    end
endmodule
