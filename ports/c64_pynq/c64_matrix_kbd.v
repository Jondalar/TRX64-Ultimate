// SPDX-License-Identifier: GPL-3.0-or-later
// An original C64 keyboard on the board's pins: the 8 x 8 switch matrix and
// the RESTORE key, scanned here.
//
// col[c] is the keyboard's line for CIA 1 port A bit c, row[r] the one for
// port B bit r. One column at a time is pulled low for SETTLE clocks, the
// others are released; the pins' pull-ups (pins.xdc) hold released lines
// high, so a row reads low where a key of the pulled column is down. The
// keyboard's 5 V pin stays open: nothing here is above 3.3 V.
//
// keys[c*8 + r] = 1 while that key is down, as c64_basic's keyboards give it.
// With no keyboard on the pins all rows read high: no key.
// restore_n is the RESTORE key's line, low while pressed (its other side is
// the keyboard's ground pin).
module c64_matrix_kbd #(
    parameter integer SETTLE = 5000         // clocks per column: 100 us at 50 MHz
) (
    input  wire        clk,
    input  wire        rst,
    inout  wire [7:0]  col,
    input  wire [7:0]  row,
    input  wire        restore_n,
    output reg  [63:0] keys = 64'd0,
    output reg         restore = 1'b0       // 1 = pressed
);
    reg [2:0]  c = 3'd0;
    reg [15:0] t = 16'd0;
    reg [7:0]  low = 8'h01;                 // the column pulled low

    genvar i;
    generate
        for (i = 0; i < 8; i = i + 1) begin : g_col
            assign col[i] = low[i] ? 1'b0 : 1'bz;
        end
    endgenerate

    (* ASYNC_REG = "TRUE" *) reg [7:0] row_s1 = 8'hFF, row_s2 = 8'hFF;
    (* ASYNC_REG = "TRUE" *) reg       res_s1 = 1'b1,  res_s2 = 1'b1;

    always @(posedge clk) begin
        row_s1 <= row;        row_s2 <= row_s1;
        res_s1 <= restore_n;  res_s2 <= res_s1;
        restore <= ~res_s2;
        if (rst) begin
            c <= 3'd0; t <= 16'd0; low <= 8'h01; keys <= 64'd0;
        end else if (t == SETTLE - 1) begin
            keys[c*8 +: 8] <= ~row_s2;
            t   <= 16'd0;
            c   <= c + 3'd1;
            low <= {low[6:0], low[7]};
        end else begin
            t <= t + 16'd1;
        end
    end
endmodule
