// SPDX-License-Identifier: GPL-3.0-or-later
// U23: av_out.v against a VIC-like raster (one dot per 4 clocks). Per System Mode (+vm=0..3): one frame in RGB, one in Y/C, then a halt
// of three lines. Checked: the line period and the hsync width on picture lines, the equalising and broad pulse widths on the vertical
// sync lines, RGB white 175 and black 0 with FB high, Y/C luma white / blank / sync tip (250 or 88+162 / 75 / 0) with FB low, the burst
// (chroma swing about +-37, PAL, or +-36, NTSC, around 128) and none on white, red's chroma swing, composite = luma + chroma - 128,
// and the sync running on through the halt. The pixel layer (as pix_layer.v gives it, four clocks after hc): white over dots 440-460
// of every line, shown white in RGB and Y/C, and during the halt on the black picture (the VIC's white area black).
`timescale 1ns / 1ps
module tb_av_out;
    reg clk = 1'b0;
    always #16 clk = ~clk;
    integer vm;
    reg  [3:0] pix = 4'd0;
    reg  [9:0] px = 10'd0;
    reg  [8:0] py = 9'd0;
    reg  [7:0] fmt = 8'd0;
    reg        halt = 1'b0;
    wire [7:0] r, g, b;
    wire       syn_n, fb;
    wire [11:0] hc;
    reg  [3:0] lay_d = 4'd0;            // the layer: on over dots 440-460, four clocks after hc
    av_out dut (.clk(clk), .pix(pix), .px(px), .py(py), .vmode(vm[1:0]), .fmt(fmt), .blank(halt),
                .pal_clk(clk), .pal_we(1'b0), .pal_addr(6'd0), .pal_wdata(8'd0),
                .hc(hc), .tl(), .v60_o(), .ly_fg(16'hFFFF), .ly_on(lay_d[3]), .ly_ga(9'd256),
                .r_o(r), .g_o(g), .b_o(b), .syn_n(syn_n), .fb(fb));
    always @(posedge clk) lay_d <= {lay_d[2:0], hc >= 12'd1760 && hc < 12'd1840};

    integer W, L, HSW, EQW, SEW, fails = 0;
    integer dcnt = 0;
    // the VIC: a dot every 4 clocks; white from x 120 to 300, red from 300 to 420, black elsewhere, on lines 60 to 250
    always @(posedge clk) if (!halt) begin
        dcnt <= dcnt + 1;
        if (dcnt % 4 == 3) begin
            if (px == W - 1) begin px <= 10'd0; py <= (py == L - 1) ? 9'd0 : py + 9'd1; end
            else px <= px + 10'd1;
        end
        pix <= (py >= 60 && py < 250) ? ((px >= 120 && px < 300) ? 4'd1 : (px >= 300 && px < 420) ? 4'd2 : 4'd0) : 4'd0;
    end

    // sync run lengths and the line period
    integer lo = 0, last_fall = 0, t = 0, n_hs = 0, n_eq = 0, n_se = 0, n_bad = 0, n_per = 0, bad_per = 0, falls = 0;
    reg syn_d = 1'b1;
    always @(posedge clk) begin
        t <= t + 1;
        syn_d <= syn_n;
        if (!syn_n) lo <= lo + 1;
        if (syn_d && !syn_n) begin
            falls <= falls + 1;
            if (lo == 0 && last_fall != 0 && py > 30 && py < 280 && t - last_fall != W * 4) bad_per <= bad_per + 1;
            if (py > 30 && py < 280) n_per <= n_per + 1;
            last_fall <= t;
        end
        if (!syn_d && syn_n) begin
            if (lo == HSW) n_hs <= n_hs + 1;
            else if (lo == EQW || lo == EQW + 4) n_eq <= n_eq + 1;   // 6567R8's second pulse is 21 dots
            else if (lo == SEW) n_se <= n_se + 1;
            else n_bad <= n_bad + 1;
            lo <= 0;
        end
    end

    // samples in the middle of an area, on line 150 (the outputs lag the raster by a few clocks only)
    integer cmin, cmax, rmin, rmax, bmin, bmax;
    reg [7:0] y_w, y_b, y_s, rgb_w, rgb_k, c_w, lay_v, h_lay, h_pic;
    reg       comp_ok;
    task frame(input integer rgb);
        begin
            fmt = rgb ? 8'h04 : 8'h00;
            wait (py == 0 && px == 0); @(posedge clk);
            n_hs = 0; n_eq = 0; n_se = 0; n_bad = 0; bad_per = 0;
            cmin = 255; cmax = 0; rmin = 255; rmax = 0; bmin = 255; bmax = 0; comp_ok = 1;
            while (!(py == L - 1 && px == W - 1)) begin
                @(posedge clk);
                if (py == 150 && px == 200) begin y_w = g; rgb_w = r; c_w = b; end
                if (py == 150 && px == 100) begin y_b = g; rgb_k = r; end
                if (py == 150 && px == 20) y_s = g;
                if (py == 150 && px == 450) lay_v = rgb ? r : g;
                if (py == 150 && px >= 330 && px < 410) begin if (b < rmin) rmin = b; if (b > rmax) rmax = b; end
                if (py == 150 && px >= 56 && px < 68) begin if (b < bmin) bmin = b; if (b > bmax) bmax = b; end
                if (!rgb && py == 150 && px >= 100 && px < 420 && r != ((g + b > 128) ? ((g + b - 128 > 255) ? 255 : g + b - 128) : 0)) comp_ok = 0;
            end
        end
    endtask

    initial begin
        if (!$value$plusargs("vm=%d", vm)) vm = 0;
        W   = (vm == 1 || vm == 2) ? 520 : 504;
        L   = (vm == 1 || vm == 2) ? 263 : 312;
        HSW = ((vm == 1 || vm == 2) ? 39 : 38) * 4;
        EQW = (20 * 4);
        SEW = ((vm == 1 || vm == 2) ? 224 : 217) * 4;
        repeat (3) begin wait (py == 0 && px == 1); wait (py == 1); end
        // RGB
        frame(1);
        $display("vm %0d RGB: white %0d black %0d fb %0d; hsync %0d, equalising %0d, broad %0d, other %0d, period errors %0d",
                 vm, rgb_w, rgb_k, fb, n_hs, n_eq, n_se, n_bad, bad_per);
        if (rgb_w != 175 || rgb_k != 0 || fb !== 1'b1) begin $display("FAIL vm %0d RGB levels", vm); fails = fails + 1; end
        if (lay_v != 175) begin $display("FAIL vm %0d RGB layer %0d", vm, lay_v); fails = fails + 1; end
        if (n_eq != 12 || n_se != 6 || n_bad != 0 || bad_per != 0 || n_hs < L - 10) begin $display("FAIL vm %0d sync", vm); fails = fails + 1; end
        // Y/C
        frame(0);
        $display("vm %0d Y/C: luma white %0d blank %0d sync %0d; chroma white %0d, red %0d..%0d, burst %0d..%0d; composite %0s; fb %0d",
                 vm, y_w, y_b, y_s, c_w, rmin, rmax, bmin, bmax, comp_ok ? "ok" : "wrong", fb);
        if (y_w != 250 || y_b != ((vm == 1 || vm == 3) ? 88 : 75) || y_s != 0 || fb !== 1'b0) begin $display("FAIL vm %0d luma", vm); fails = fails + 1; end
        if (lay_v != 250) begin $display("FAIL vm %0d Y/C layer %0d", vm, lay_v); fails = fails + 1; end
        if (c_w < 126 || c_w > 130 || rmax - rmin < 50 || bmax - bmin < 64 || bmax - bmin > 76 || !comp_ok) begin
            $display("FAIL vm %0d chroma", vm); fails = fails + 1;
        end
        // halt: the VIC stands for three lines; the sync goes on
        wait (py == 100 && px == 10);
        falls = 0; halt = 1;
        h_lay = 0; h_pic = 255;
        repeat (3 * W * 4) begin
            @(posedge clk);
            if (hc == 12'd1816) h_lay = g;          // dot 454: the layer (outputs 13 clocks behind hc)
            if (hc == 12'd816) h_pic = g;           // dot 204: the VIC's white area, black while halted
        end
        halt = 0;
        $display("vm %0d halt: %0d hsync edges in three lines; luma layer %0d, picture %0d", vm, falls, h_lay, h_pic);
        if (falls < 3 || falls > 4) begin $display("FAIL vm %0d halt", vm); fails = fails + 1; end
        if (h_lay != 250 || h_pic != ((vm == 1 || vm == 3) ? 88 : 75)) begin $display("FAIL vm %0d halt picture", vm); fails = fails + 1; end
        if (fails == 0) $display("PASS av_out vm %0d", vm); else $display("FAIL av_out vm %0d", vm);
        $finish;
    end
endmodule
