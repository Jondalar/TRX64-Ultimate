// SPDX-License-Identifier: GPL-3.0-or-later
// tmds_ddr: the HDMI output of the PYNQ-Z2 in place of c64_basic's tmds_rep.v
// and GTP transmitters, for the rows of hdmi_modes.vh with gear 5 (576p50,
// 480p60). There a pixel lasts five pix_clk, so its ten TMDS bits leave two per
// pix_clk through an ODDR, bit 0 first: no faster clock and no serializer.
//
// Contract with the pixel chain as tmds_rep: ce is high in the last pix_clk of
// a pixel; the symbols change on the edge ending that clock.
module tmds_ddr (
    input  wire       clk,              // pix_clk = 5 x the pixel rate
    input  wire       rst,
    input  wire       ce,
    input  wire [9:0] sym0, sym1, sym2, // TMDS channels 0 (blue), 1 (green), 2 (red)
    output wire [2:0] d_p, d_n,
    output wire       clk_p, clk_n
);
    localparam [9:0] CLK_SYM = 10'b00000_11111;     // bits 4:0 are sent first

    reg [2:0] ph = 3'd0;
    always @(posedge clk)
        if (rst || ce) ph <= 3'd0;
        else if (ph != 3'd4) ph <= ph + 3'd1;

    reg [1:0] o0 = 2'b00, o1 = 2'b00, o2 = 2'b00, oc = 2'b00;
    always @(posedge clk) begin
        o0 <= sym0[2 * ph +: 2];
        o1 <= sym1[2 * ph +: 2];
        o2 <= sym2[2 * ph +: 2];
        oc <= CLK_SYM[2 * ph +: 2];
    end

    wire [3:0] q;
    wire [7:0] o = {oc, o2, o1, o0};
    genvar i;
    generate for (i = 0; i < 4; i = i + 1) begin : lane
        ODDR #(.DDR_CLK_EDGE("SAME_EDGE")) ddr (.Q(q[i]), .C(clk), .CE(1'b1),
            .D1(o[2 * i]), .D2(o[2 * i + 1]), .R(1'b0), .S(1'b0));
    end endgenerate
    OBUFDS b0 (.I(q[0]), .O(d_p[0]), .OB(d_n[0]));
    OBUFDS b1 (.I(q[1]), .O(d_p[1]), .OB(d_n[1]));
    OBUFDS b2 (.I(q[2]), .O(d_p[2]), .OB(d_n[2]));
    OBUFDS bc (.I(q[3]), .O(clk_p), .OB(clk_n));
endmodule
