// SPDX-License-Identifier: GPL-3.0-or-later
// ui2axi: the user interface of the DDR2 controller as mig_arb drives it
// (designs/c64_basic/ddr2_port.v: 128-bit words, app_addr counts 16-bit words,
// a write offers command and data in the same clock) onto an AXI3 master for a
// Zynq S_AXI_HP port (64-bit data), so that the memory the C64U has in its DDR2
// lives in the PS DDR3 of the PYNQ-Z2.
//
// Byte address = base + 2 * app_addr; a 128-bit word is a burst of two 64-bit
// beats, the lower address first, bits 7:0 of a beat at its lowest address.
//
// mig_arb relies on the controller keeping the order of its commands. AXI
// orders only within one direction, so a read is sent only when every write
// has its response, and a write only when every read has its data. Reads go
// out back to back (the video client streams them), writes likewise.
//
// One clock for both sides. err is sticky: a response other than OKAY.
module ui2axi #(
    parameter [5:0] ID = 6'd0
) (
    input  wire         clk,
    input  wire         rst,                // synchronous

    input  wire [31:0]  base,               // 4 KB aligned
    output reg          err = 1'b0,

    input  wire [26:0]  app_addr,
    input  wire [2:0]   app_cmd,            // 0 = write, 1 = read
    input  wire         app_en,
    output wire         app_rdy,
    input  wire [127:0] app_wdf_data,
    input  wire [15:0]  app_wdf_mask,       // 1 = byte not written
    input  wire         app_wdf_wren,
    output wire         app_wdf_rdy,
    output reg  [127:0] app_rd_data,
    output reg          app_rd_data_valid = 1'b0,

    output wire [5:0]   axi_awid,
    output reg  [31:0]  axi_awaddr,
    output wire [3:0]   axi_awlen,
    output wire [2:0]   axi_awsize,
    output wire [1:0]   axi_awburst,
    output wire [1:0]   axi_awlock,
    output wire [3:0]   axi_awcache,
    output wire [2:0]   axi_awprot,
    output wire [3:0]   axi_awqos,
    output reg          axi_awvalid = 1'b0,
    input  wire         axi_awready,
    output wire [5:0]   axi_wid,
    output wire [63:0]  axi_wdata,
    output wire [7:0]   axi_wstrb,
    output wire         axi_wlast,
    output reg          axi_wvalid = 1'b0,
    input  wire         axi_wready,
    input  wire [5:0]   axi_bid,
    input  wire [1:0]   axi_bresp,
    input  wire         axi_bvalid,
    output wire         axi_bready,
    output wire [5:0]   axi_arid,
    output reg  [31:0]  axi_araddr,
    output wire [3:0]   axi_arlen,
    output wire [2:0]   axi_arsize,
    output wire [1:0]   axi_arburst,
    output wire [1:0]   axi_arlock,
    output wire [3:0]   axi_arcache,
    output wire [2:0]   axi_arprot,
    output wire [3:0]   axi_arqos,
    output reg          axi_arvalid = 1'b0,
    input  wire         axi_arready,
    input  wire [5:0]   axi_rid,
    input  wire [63:0]  axi_rdata,
    input  wire [1:0]   axi_rresp,
    input  wire         axi_rlast,
    input  wire         axi_rvalid,
    output wire         axi_rready
);
    assign axi_awid    = ID;
    assign axi_awlen   = 4'd1;          // two beats
    assign axi_awsize  = 3'd3;          // 8 bytes
    assign axi_awburst = 2'b01;         // INCR
    assign axi_awlock  = 2'b00;
    assign axi_awcache = 4'b0011;
    assign axi_awprot  = 3'b000;
    assign axi_awqos   = 4'd0;
    assign axi_wid     = ID;
    assign axi_bready  = 1'b1;
    assign axi_arid    = ID;
    assign axi_arlen   = 4'd1;
    assign axi_arsize  = 3'd3;
    assign axi_arburst = 2'b01;
    assign axi_arlock  = 2'b00;
    assign axi_arcache = 4'b0011;
    assign axi_arprot  = 3'b000;
    assign axi_arqos   = 4'd0;
    assign axi_rready  = 1'b1;

    reg [4:0]   wr_open = 5'd0;         // writes taken, response not yet seen
    reg [4:0]   rd_open = 5'd0;         // reads taken, last beat not yet seen
    reg         w_beat  = 1'b0;         // the beat on the write data channel
    reg [127:0] w_data;
    reg [15:0]  w_strb;
    reg         r_beat  = 1'b0;

    wire [31:0] byte_addr = base + {4'd0, app_addr, 1'b0};

    // A write needs both channels free: one write is on its way to the port at a time.
    wire can_wr = !axi_awvalid && !axi_wvalid && rd_open == 5'd0 && !wr_open[4];
    wire can_rd = !axi_arvalid && wr_open == 5'd0 && !rd_open[4];
    wire take_wr = !rst && app_en && app_cmd == 3'b000 && app_wdf_wren && can_wr;
    wire take_rd = !rst && app_en && app_cmd == 3'b001 && can_rd;
    assign app_rdy     = take_wr || take_rd;
    assign app_wdf_rdy = take_wr;

    assign axi_wdata = w_beat ? w_data[127:64] : w_data[63:0];
    assign axi_wstrb = w_beat ? w_strb[15:8]   : w_strb[7:0];
    assign axi_wlast = w_beat;

    wire b_done = axi_bvalid;
    wire r_done = axi_rvalid && axi_rlast;

    always @(posedge clk) begin
        app_rd_data_valid <= 1'b0;

        if (take_wr) begin
            axi_awaddr  <= byte_addr;
            axi_awvalid <= 1'b1;
            w_data      <= app_wdf_data;
            w_strb      <= ~app_wdf_mask;
            w_beat      <= 1'b0;
            axi_wvalid  <= 1'b1;
        end
        if (axi_awvalid && axi_awready) axi_awvalid <= 1'b0;
        if (axi_wvalid && axi_wready) begin
            if (w_beat) axi_wvalid <= 1'b0;
            w_beat <= ~w_beat;
        end

        if (take_rd) begin
            axi_araddr  <= byte_addr;
            axi_arvalid <= 1'b1;
        end
        if (axi_arvalid && axi_arready) axi_arvalid <= 1'b0;

        if (axi_rvalid) begin
            if (r_beat || axi_rlast) begin
                app_rd_data[127:64] <= axi_rdata;
                app_rd_data_valid   <= 1'b1;
                r_beat              <= 1'b0;
            end else begin
                app_rd_data[63:0]   <= axi_rdata;
                r_beat              <= 1'b1;
            end
            if (axi_rresp != 2'b00) err <= 1'b1;
        end
        if (b_done && axi_bresp != 2'b00) err <= 1'b1;

        wr_open <= wr_open + {4'd0, take_wr} - {4'd0, b_done};
        rd_open <= rd_open + {4'd0, take_rd} - {4'd0, r_done};

        if (rst) begin
            axi_awvalid <= 1'b0;
            axi_wvalid  <= 1'b0;
            axi_arvalid <= 1'b0;
            w_beat      <= 1'b0;
            r_beat      <= 1'b0;
            wr_open     <= 5'd0;
            rd_open     <= 5'd0;
            err         <= 1'b0;
        end
    end
endmodule
