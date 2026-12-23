// SPDX-License-Identifier: GPL-3.0-or-later
// pynq_eth: Ethernet for the application through the ARM side. The board's
// PHY hangs on the PS, so this takes the place of c64_basic's RMII transceiver
// and of the PHY on the application's MDIO lines:
//
//   * a frame the application sends (the MAC's byte stream, without preamble
//     and FCS) is kept until the ARM program has read it;
//   * a frame the ARM program writes (with its FCS) is played to the MAC as
//     the transceiver does: a byte every four clk50 cycles, the first with
//     sof, then one more beat with eof and 0xFF (FCS good);
//   * the application's bit-banged MDIO meets a clause 22 PHY that answers at
//     every address: register 2 reads 0x0022 (the identifier Gideon's driver
//     looks for), register 1 bit 2 is the link bit the ARM program sets from
//     the real PHY. Writes are ignored.
//
// Registers, through pynq_mgmt.v (words from 0x80):
//   0x80  TX_STAT  r: bit 31 = a frame of the application waits, bits 10:0
//                  its length; w: the frame has been read, take the next
//   0x84  TX_DATA  r: the next four bytes of that frame, the first in bits 7:0
//   0x88  RX_CTRL  w: bits 10:0 = length; play the bytes written to RX_DATA
//                  to the application; r: bit 31 = still playing
//   0x8C  RX_DATA  w: the next four bytes of a frame for the application
//   0x90  PHY      rw: bit 0 = link
module pynq_eth (
    input  wire        clk,             // the registers' clock (pynq_mgmt)
    input  wire        rst_n,
    input  wire        x_wr,            // one clock: write x_wdata to word x_waddr
    input  wire [2:0]  x_waddr,
    input  wire [31:0] x_wdata,
    input  wire        x_rd,            // one clock: word x_raddr has been read
    input  wire [2:0]  x_raddr,
    output reg  [31:0] x_rdata,

    input  wire        clk50,           // the MAC's stream clock
    input  wire        eth_rst,
    input  wire [7:0]  tx_data,         // from the MAC
    input  wire        tx_eof,
    input  wire        tx_valid,
    output wire        tx_ready,
    output reg  [7:0]  rx_data = 8'd0,  // to the MAC
    output reg         rx_sof = 1'b0,
    output reg         rx_eof = 1'b0,
    output reg         rx_valid = 1'b0,

    input  wire        mdc,             // the application's MDIO lines (clk)
    input  wire        mdio_o,          // 0 = the application pulls the line low
    output wire        mdio_i
);
    // ---- the application's frame: written in clk50, read in clk ----------
    reg [7:0]  txm0 [0:511], txm1 [0:511], txm2 [0:511], txm3 [0:511];
    reg [10:0] tx_wp = 11'd0, tx_len = 11'd0;
    reg        tx_hold = 1'b0, tx_tgl = 1'b0;
    reg        tx_ack_tgl = 1'b0;
    (* ASYNC_REG = "TRUE" *) reg [2:0] tx_ack_s = 3'd0;
    assign tx_ready = ~tx_hold & ~eth_rst;
    always @(posedge clk50) begin
        tx_ack_s <= {tx_ack_s[1:0], tx_ack_tgl};
        if (tx_valid && tx_ready) begin
            case (tx_wp[1:0])
                2'd0: txm0[tx_wp[10:2]] <= tx_data;
                2'd1: txm1[tx_wp[10:2]] <= tx_data;
                2'd2: txm2[tx_wp[10:2]] <= tx_data;
                2'd3: txm3[tx_wp[10:2]] <= tx_data;
            endcase
            if (tx_wp != 11'd2047) tx_wp <= tx_wp + 1'b1;
            if (tx_eof) begin
                tx_len  <= tx_wp + 1'b1;
                tx_hold <= 1'b1;
                tx_tgl  <= ~tx_tgl;
            end
        end
        if (tx_hold && tx_ack_s[2] != tx_ack_s[1]) begin
            tx_hold <= 1'b0;
            tx_wp   <= 11'd0;
        end
        if (eth_rst) begin
            tx_hold <= 1'b0;
            tx_wp   <= 11'd0;
        end
    end

    (* ASYNC_REG = "TRUE" *) reg [2:0] tx_tgl_s = 3'd0;
    reg        tx_wait = 1'b0;
    reg [8:0]  tx_rp = 9'd0;
    reg [31:0] tx_q;
    always @(posedge clk) tx_q <= {txm3[tx_rp], txm2[tx_rp], txm1[tx_rp], txm0[tx_rp]};

    // ---- the frame for the application: written in clk, played in clk50 --
    reg [7:0]  rxm0 [0:511], rxm1 [0:511], rxm2 [0:511], rxm3 [0:511];
    reg [8:0]  rx_wp = 9'd0;
    reg [10:0] rx_len = 11'd0;
    reg        rx_busy = 1'b0, rx_go_tgl = 1'b0;
    (* ASYNC_REG = "TRUE" *) reg [2:0] rx_done_s = 3'd0;
    reg        rx_done_tgl = 1'b0;
    reg        link = 1'b0;

    always @(posedge clk) begin
        tx_tgl_s  <= {tx_tgl_s[1:0], tx_tgl};
        rx_done_s <= {rx_done_s[1:0], rx_done_tgl};
        if (tx_tgl_s[2] != tx_tgl_s[1]) tx_wait <= 1'b1;
        if (rx_done_s[2] != rx_done_s[1]) rx_busy <= 1'b0;
        if (x_rd && x_raddr == 3'd1) tx_rp <= tx_rp + 1'b1;
        if (x_wr) case (x_waddr)
            3'd0: if (tx_wait) begin tx_wait <= 1'b0; tx_rp <= 9'd0; tx_ack_tgl <= ~tx_ack_tgl; end
            3'd2: if (!rx_busy) begin rx_len <= x_wdata[10:0]; rx_busy <= 1'b1; rx_go_tgl <= ~rx_go_tgl; rx_wp <= 9'd0; end
            3'd3: begin
                rxm0[rx_wp] <= x_wdata[7:0];
                rxm1[rx_wp] <= x_wdata[15:8];
                rxm2[rx_wp] <= x_wdata[23:16];
                rxm3[rx_wp] <= x_wdata[31:24];
                rx_wp <= rx_wp + 1'b1;
            end
            3'd4: link <= x_wdata[0];
            default: ;
        endcase
        if (!rst_n) begin
            tx_wait <= 1'b0; tx_rp <= 9'd0; rx_busy <= 1'b0; rx_wp <= 9'd0; link <= 1'b0;
        end
    end
    always @(*) case (x_raddr)
        3'd0: x_rdata = {tx_wait, 20'd0, tx_len};
        3'd1: x_rdata = tx_q;
        3'd2: x_rdata = {rx_busy, 31'd0};
        3'd4: x_rdata = {31'd0, link};
        default: x_rdata = 32'd0;
    endcase

    (* ASYNC_REG = "TRUE" *) reg [2:0] rx_go_s = 3'd0;
    reg        playing = 1'b0, last = 1'b0;
    reg [10:0] rx_rp = 11'd0;
    reg [1:0]  ph = 2'd0;
    reg [31:0] rx_q;
    always @(posedge clk50) begin
        rx_go_s  <= {rx_go_s[1:0], rx_go_tgl};
        rx_q     <= {rxm3[rx_rp[10:2]], rxm2[rx_rp[10:2]], rxm1[rx_rp[10:2]], rxm0[rx_rp[10:2]]};
        rx_valid <= 1'b0;
        if (!playing) begin
            if (rx_go_s[2] != rx_go_s[1]) begin
                if (rx_len == 11'd0) rx_done_tgl <= ~rx_done_tgl;
                else begin playing <= 1'b1; last <= 1'b0; rx_rp <= 11'd0; ph <= 2'd0; end
            end
        end else begin
            ph <= ph + 1'b1;
            if (ph == 2'd3) begin
                rx_valid <= 1'b1;
                if (last) begin
                    rx_data <= 8'hFF; rx_sof <= 1'b0; rx_eof <= 1'b1;
                    playing <= 1'b0;
                    rx_done_tgl <= ~rx_done_tgl;
                end else begin
                    rx_data <= rx_q[8 * rx_rp[1:0] +: 8];
                    rx_sof  <= (rx_rp == 11'd0);
                    rx_eof  <= 1'b0;
                    rx_rp   <= rx_rp + 1'b1;
                    if (rx_rp + 1'b1 == rx_len) last <= 1'b1;
                end
            end
        end
        if (eth_rst) begin
            if (playing) rx_done_tgl <= ~rx_done_tgl;
            playing <= 1'b0; rx_valid <= 1'b0; rx_sof <= 1'b0; rx_eof <= 1'b0;
        end
    end

    // ---- the PHY on the application's MDIO lines -------------------------
    // Bit n of a frame is the one the application's MDC rise n clocks in, from
    // the first start bit (0). A PHY changes its output after a rise to the
    // value of the next bit time; the application samples after the fall.
    reg        mdc_d = 1'b0, in_frame = 1'b0, rd = 1'b0, drive = 1'b0, dout = 1'b1;
    reg [4:0]  n = 5'd0, regad = 5'd0;
    reg [15:0] sh = 16'd0;
    wire [4:0]  regad_n = {regad[3:0], mdio_o};
    wire [15:0] regval = regad_n == 5'd1 ? {10'b0111_1000_01, link, 2'b01, link, 2'b01} :   // 0x7849 + link, autoneg done
                         regad_n == 5'd2 ? 16'h0022 :
                         regad_n == 5'd3 ? 16'h1560 : 16'h0000;
    assign mdio_i = drive ? dout : mdio_o;
    always @(posedge clk) begin
        mdc_d <= mdc;
        if (mdc && !mdc_d) begin
            if (!in_frame) begin
                if (!mdio_o) begin in_frame <= 1'b1; n <= 5'd1; rd <= 1'b0; end
            end else begin
                n <= n + 1'b1;
                if (n == 5'd2) rd <= mdio_o;                    // OP: 10 read, 01 write
                if (n >= 5'd9 && n <= 5'd13) regad <= regad_n;
                if (n == 5'd13) sh <= regval;
                if (rd && n == 5'd14) begin drive <= 1'b1; dout <= 1'b0; end
                if (rd && n >= 5'd15 && n != 5'd31) begin dout <= sh[15]; sh <= {sh[14:0], 1'b1}; end
                if (n == 5'd31) begin in_frame <= 1'b0; drive <= 1'b0; end
            end
        end
        if (!rst_n) begin in_frame <= 1'b0; drive <= 1'b0; end
    end
endmodule
