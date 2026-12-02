// SPDX-License-Identifier: GPL-3.0-or-later
// U29 bench only: trx_sid's engine port list (cores/trx_sid/rtl/trx_sid_engine.v) with every output 0. The POT path of
// trx_sid.v does not touch the engine, and trx_sid_engine.v does not compile under iverilog (it uses names before their
// declaration). A change of the engine's ports needs this file changed too: the bench then fails to compile.
`timescale 1 ns / 1 ps
module trx_sid_engine #(
    parameter MEMDIR = ""
) (
    input  wire        clk,
    input  wire        rst,
    input  wire        start,
    input  wire        op_valid_i,
    input  wire        op_we_i,
    input  wire  [2:0] op_sid_i,
    input  wire  [4:0] op_reg_i,
    input  wire  [7:0] op_wdata_i,
    input  wire  [7:0] op_rdata_i,
    input  wire  [1:0] cfg_8580,
    input  wire  [1:0] cfg_res_high,
    input  wire  [3:0] cfg_digi,
    input  wire        cv_clk,
    input  wire        cv_we,
    input  wire [11:0] cv_addr,
    input  wire  [7:0] cv_wdata,
    input  wire  [2:0] rb_sid,
    output wire  [7:0] rb_osc3,
    output wire  [7:0] rb_env3,
    output wire  [7:0] rb_bus,
    output wire [191:0] rb_all,
    input  wire  [4:0] lv_addr,
    output wire  [7:0] lv_data,
    output reg         smp_valid = 1'b0,
    output reg   [2:0] smp_sid = 3'd0,
    output reg  signed [19:0] smp_data = 20'sd0,
    output reg         sum_valid = 1'b0,
    output reg  signed [19:0] sum_u0 = 20'sd0,
    output reg  signed [19:0] sum_u1 = 20'sd0,
    output wire        busy,
    input  wire  [8:0] st_addr,
    input  wire        st_we,
    input  wire [31:0] st_wdata,
    output reg  [31:0] st_rdata = 32'd0
);
    assign rb_osc3 = 8'd0;
    assign rb_env3 = 8'd0;
    assign rb_bus  = 8'd0;
    assign rb_all  = 192'd0;
    assign lv_data = 8'd0;
    assign busy    = 1'b0;
endmodule
