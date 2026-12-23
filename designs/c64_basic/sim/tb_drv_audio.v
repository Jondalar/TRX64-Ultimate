// SPDX-License-Identifier: GPL-3.0-or-later
// drv_audio (gap G12): drive A's sample as the app's mixer source "Drive 1". The sample changes in a clock
// of its own; some frames after a change the outputs must be the bit-exact
//   out_l = sat(((s[11:0] << 12) * GL) >> 7), out_r = sat(((s[11:0] << 12) * GR) >> 7)
// for gains off, -13 dB with the app's pan, unity, different left and right, and full (saturation), over
// positive and negative samples up to the 12 bit range's ends. Prints PASS when every check matched.
`timescale 1ns/1ps
module tb;
    reg mclk = 0;
    always #40.69 mclk = ~mclk;                         // 12.288 MHz
    reg cpu = 0;
    always #5.1 cpu = ~cpu;                             // the drive's clock, unrelated
    reg [7:0] cnt = 8'd0;
    always @(posedge mclk) cnt <= cnt + 8'd1;
    wire frame_en = cnt == 8'd127;

    reg  signed [12:0] sample = 13'sd0;
    reg         [15:0] gains = 16'd0;                   // {left, right}
    wire signed [23:0] ol, orr;
    drv_audio dut (.mclk(mclk), .frame_en(frame_en), .sample(sample), .gains(gains), .out_l(ol), .out_r(orr));

    function signed [23:0] mix(input signed [12:0] v, input [7:0] gn);
        reg signed [11:0] v12;
        reg signed [40:0] t;
        begin
            v12 = v[11:0];
            t = ($signed({v12, 12'd0}) * $signed({1'b0, gn})) >>> 7;
            mix = (t > 41'sd8388607) ? 24'sh7FFFFF : (t < -41'sd8388608) ? 24'sh800000 : t[23:0];
        end
    endfunction

    integer checked = 0, bad = 0, gi, si;
    reg [15:0] gset [0:4];
    reg signed [12:0] sset [0:7];
    task frames(input integer n);
        integer i;
        begin
            for (i = 0; i < n; i = i + 1) @(posedge frame_en);
            repeat (8) @(posedge mclk);
        end
    endtask
    initial begin
        gset[0] = 16'h0000; gset[1] = 16'h1D17; gset[2] = 16'h8080; gset[3] = 16'h40C0; gset[4] = 16'hFFFF;
        sset[0] = 13'sd0;     sset[1] = 13'sd1;    sset[2] = -13'sd1;   sset[3] = 13'sd777;
        sset[4] = -13'sd1500; sset[5] = 13'sd2047; sset[6] = -13'sd2048; sset[7] = 13'sd300;
        frames(3);
        for (gi = 0; gi < 5; gi = gi + 1) begin
            gains = gset[gi];
            for (si = 0; si < 8; si = si + 1) begin
                @(posedge cpu) sample <= sset[si];
                frames(3);
                checked = checked + 1;
                if (ol !== mix(sset[si], gset[gi][15:8]) || orr !== mix(sset[si], gset[gi][7:0])) begin
                    bad = bad + 1;
                    $display("MISMATCH gains %h sample %0d: %h %h, expected %h %h", gset[gi], sset[si], ol, orr,
                             mix(sset[si], gset[gi][15:8]), mix(sset[si], gset[gi][7:0]));
                end
            end
        end
        // the full gain must have saturated at the range's ends, or the check above proves little
        if (mix(13'sd2047, 8'hFF) !== 24'sh7FFFFF || mix(-13'sd2048, 8'hFF) !== 24'sh800000) begin
            bad = bad + 1; $display("the model does not saturate");
        end
        if (bad == 0 && checked == 40) $display("PASS (%0d checks)", checked);
        else $display("FAIL (%0d of %0d)", bad, checked);
        $finish;
    end
endmodule
