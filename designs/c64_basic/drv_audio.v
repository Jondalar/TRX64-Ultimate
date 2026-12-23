// SPDX-License-Identifier: GPL-3.0-or-later
// Drive A's sound (gap G12): the motor and stepper samples Gideon's drive plays (drive_unit's audio_sample,
// c1541_drive's sound block) as the app's mixer source "Drive 1": bytes 0x0C (right) and 0x0D (left) of
// U64_AUDIO_MIXER, 0x80 = 0 dB, 0xFF = about +6 dB, saturated, as sock_audio.v takes the sockets' bytes.
// The app's default for the source is -13 dB, a little to the left.
//
// The sample has 12 bits of range: Gideon's mixer takes audio_sample(11 downto 0) at its inputs' full scale
// (ultimate_logic_32.vhd, aud_drive1), and so does this block: sample[11:0] is the top of the 24 bits.
// It comes from cpu_clk and changes a few thousand times a second: a value is taken when two samples of it
// in mclk agree. One multiplier does the two products in the clocks after frame_en; the result is stable
// from the fourth clock after one frame_en to the next.
module drv_audio (
    input  wire               mclk,
    input  wire               frame_en,     // once per audio frame (48 kHz)
    input  wire        [12:0] sample,       // drive_unit's audio_sample (another clock)
    input  wire        [15:0] gains,        // {left, right} (another clock, static)
    output reg  signed [23:0] out_l = 24'sd0,
    output reg  signed [23:0] out_r = 24'sd0
);
    (* ASYNC_REG = "TRUE" *) reg [12:0] s_1 = 13'd0, s_2 = 13'd0;
    (* ASYNC_REG = "TRUE" *) reg [15:0] g_1 = 16'd0, g_2 = 16'd0;
    reg  [11:0] s = 12'd0;
    always @(posedge mclk) begin
        s_1 <= sample; s_2 <= s_1;
        g_1 <= gains;  g_2 <= g_1;
        if (s_1 == s_2) s <= s_2[11:0];
    end

    reg  signed [11:0] a = 12'sd0;
    reg         [7:0]  g = 8'd0;
    reg  signed [20:0] prod = 21'sd0;       // 12 bit x 9 bit signed
    // (sample << 12) * gain >> 7 = product << 5: 26 bits, saturated to 24
    wire signed [25:0] full = {prod, 5'd0};
    wire               fits = full[25:23] == 3'b000 || full[25:23] == 3'b111;
    wire signed [23:0] sat  = fits ? full[23:0] : full[25] ? 24'sh800000 : 24'sh7FFFFF;
    reg  [1:0]  ph = 2'd0;
    always @(posedge mclk) begin
        prod <= a * $signed({1'b0, g});
        case (ph)
            2'd0: if (frame_en) begin a <= $signed(s); g <= g_2[15:8]; ph <= 2'd1; end
            2'd1: begin g <= g_2[7:0]; ph <= 2'd2; end      // prod takes a * left at this edge
            2'd2: begin out_l <= sat; ph <= 2'd3; end        // prod holds a * left, takes a * right
            2'd3: begin out_r <= sat; ph <= 2'd0; end
        endcase
    end
endmodule
