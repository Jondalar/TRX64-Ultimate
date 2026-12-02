// SPDX-License-Identifier: GPL-3.0-or-later
// U29 (docs/specs/U29-pot-lines-1351.md): the joystick ports' POT path of c64_basic under iverilog (run.sh), joined as the board
// joins it:
//   - the app writes POT_PINS, POT_MODE, POT_X1, POT_Y1 through trx_io.v (100 MHz, one byte access at a time, as ultimate_sys does);
//   - top.v's pot_pins (cores/trx_sid/rtl/pot_port.v) drives PADDLE_DIS / PADDLE_ADJ in that clock from the SID's discharge phase;
//   - a modelled 1351 (or paddle pair) per port holds its two lines low while PADDLE_DIS is driven low and raises each line
//     N + 1/2 C64 cycles after DIS stops pulling, N its position; the comparators go through top.v's two flip-flops into the C64 clock;
//   - c64_top's glue (pot_sel1/2 from CIA 1 PA6/PA7 and their DDR bits, cyc = the SID's phi2_n, btn = the USB pad's POT lines) feeds
//     pot_port, whose charged lines are trx_sid.v's pot_x / pot_y; $D419 / $D41A are read on trx_sid's bus port.
// Checks:
//   - the registers read back, reset values 0, 0, 0xFF, 0xFF;
//   - PADDLE_DIS / PADDLE_ADJ per phase as POT_PINS says (0x31: DIS low in the discharge, high in the count, ADJ released; 0x0D: DIS
//     low and ADJ high in the discharge, both released in the count; 0: released throughout); DIS follows the phase within 4 app clocks;
//   - a 1351 in each port: $D419 / $D41A = the positions of the port PA6 / PA7 selects; neither selected 0xFF; both (the two lines
//     inputs) the earlier line of the two ports; an empty port 0xFF; the USB pad's button 0;
//   - the generator (POT_MODE b0): POT_X1 / POT_Y1 exactly, port 1 only; port 2 keeps its comparators; POT_MODE 0 gives port 1's
//     comparators back.
// The glue lines of c64_top.v and top.v are copied here, not instantiated (c64_top needs the whole C64): a change there is not covered.
// trx_sid's engine is engine_stub.v (the POT path does not touch it).
`timescale 1 ns / 1 ps
module tb_pot;
    reg cpu_clk = 0, sys_clk = 0, clk2x = 0;
    always #5 cpu_clk = ~cpu_clk;               // 100 MHz, the app's clock
    always #15.859 sys_clk = ~sys_clk;          // 31.5 MHz, the C64's dot4x
    always #7.9295 clk2x = ~clk2x;

    // phi2_n: one clock in 32, the end of a C64 cycle
    reg  [4:0] ph = 5'd0;
    reg        phi2_n = 1'b0;
    always @(posedge sys_clk) begin
        ph     <= ph + 5'd1;
        phi2_n <= ph == 5'd31;
    end

    // ---- the app's side: trx_io
    reg         we = 0, re = 0;
    reg  [16:0] addr = 0;
    reg   [7:0] wdata = 0;
    wire  [7:0] rdata;
    wire        ack;
    wire  [7:0] pot_pins_r, pot_x1, pot_y1;
    wire        pot_mode;
    trx_io tio (
        .clk(cpu_clk), .we(we), .re(re), .addr(addr), .wdata(wdata), .rdata(rdata), .ack(ack), .irq(),
        .rq_tgl(), .rq_addr(), .rq_we(), .rq_wdata(), .rs_tgl(1'b0), .rs_rdata(8'd0),
        .stop_tgl(1'b0), .cap_tgl(1'b0), .eng_tgl(1'b0), .gap_tgl(1'b0),
        .sm_tgl(), .sm_addr(), .sm_we(), .sm_wdata(), .sm_rs_tgl(1'b0), .sm_rdata(8'd0),
        .p6_we(), .p6_re(), .p6_rdata(8'd0), .ev_vsync(1'b0), .ev_flip(1'b0),
        .fl_enable(), .fl_magic1(), .fl_magic2(), .fl_mask(), .fl_id(), .cart_desc(),
        .evt_tgl(1'b0), .evt_word(34'd0), .fl_ack_tgl(), .inval_tgl(), .rom_sel(), .ee_tgl(1'b0),
        .ee_addr(), .ee_we(), .ee_wdata(), .ee_rdata(8'd0), .build(32'd0), .ddr_cal(64'd0),
        .caps3(8'd0), .rs8_cfg(),
        .pot_pins(pot_pins_r), .pot_mode(pot_mode), .pot_x1(pot_x1), .pot_y1(pot_y1)
    );

    // ---- top.v: pot_pins and the two pins (OBUFT: released unless enabled)
    wire pot_dis;
    wire pdis_o, pdis_en, padj_o, padj_en;
    pot_pins potpins (.clk(cpu_clk), .dis(pot_dis), .pins(pot_pins_r),
                      .dis_o(pdis_o), .dis_en(pdis_en), .adj_o(padj_o), .adj_en(padj_en));
    wire PADDLE_DIS = pdis_en ? pdis_o : 1'bz;
    wire PADDLE_ADJ = padj_en ? padj_o : 1'bz;

    // ---- the ports: a 1351 or paddles per port. pos[i] for the axes X1 Y1 X2 Y2 (the board crosses port 1, below): 0-255; 9'h1FF nothing in the port (never rises).
    reg  [8:0] pos [0:3];
    reg [15:0] t = 16'hFFFF;                    // C64 clocks since PADDLE_DIS stopped pulling the lines low
    wire       dis_low = PADDLE_DIS === 1'b0;
    always @(posedge sys_clk) t <= dis_low ? 16'd0 : (t == 16'hFFFF ? t : t + 16'd1);
    wire [3:0] line;
    genvar gi;
    generate for (gi = 0; gi < 4; gi = gi + 1) begin : ln
        assign line[gi] = !dis_low && pos[gi] != 9'h1FF && t >= {3'd0, pos[gi][7:0], 5'd0} + 16'd16;
    end endgenerate
    // top.v: PADDLE_CMP into the C64 clock
    reg  [3:0] pcmp_s1 = 4'd0, pcmp_s2 = 4'd0;
    always @(posedge sys_clk) begin
        pcmp_s1 <= {line[3], line[2], line[0], line[1]};   // the board: PADDLE_CMP = Y1 X1 X2 Y2 (pot_port.v)
        pcmp_s2 <= pcmp_s1;
    end

    // ---- c64_top.v: CIA 1 port A selects the port; the USB pad's POT lines; pot_port; trx_sid
    reg  [7:0] pa = 8'hFF, ddra = 8'hFF;
    reg  [1:0] btn = 2'b00;                     // {joy_pot_y, joy_pot_x}
    wire pot_sel1 = pa[6] || !ddra[6];
    wire pot_sel2 = pa[7] || !ddra[7];
    wire sid_pot_x, sid_pot_y, sid_pot_dis;
    pot_port #(.VC20(0)) pp (
        .clk(sys_clk), .cyc(phi2_n), .dis_i(sid_pot_dis),
        .sel1(pot_sel1), .sel2(pot_sel2), .cmp(pcmp_s2), .btn(btn),
        .mode(pot_mode), .x1(pot_x1), .y1(pot_y1),
        .charged({sid_pot_y, sid_pot_x}), .dis(pot_dis), .potx(), .poty()
    );
    reg  [9:0] sa = 10'h019;
    wire [7:0] sdout;
    wire       shit;
    trx_sid sid (
        .clk(sys_clk), .rst(1'b0), .clk2x(clk2x), .phi2_n(phi2_n),
        .cen(1'b0), .we(1'b0), .addr(sa), .din(8'd0), .dout(sdout), .hit(shit),
        .ps_v(1'b0), .ps_a(10'd0), .ps_d(8'd0), .ra(10'd0), .fhit(), .frd(),
        .la(10'd0), .lhit(), .lrd(), .f_full(), .f_empty(), .f_quiet(),
        .pot_x(sid_pot_x), .pot_y(sid_pot_y), .pot_dis(sid_pot_dis),
        .cfg_base(16'h0040), .cfg_mask(16'hFFFE), .cfg_split(3'd0),      // UltiSID 1 at $D400-$D41F, UltiSID 2 nowhere
        .cfg_8580(2'd0), .cfg_res_high(2'd0), .cfg_digi(4'd0), .cfg_rs8(50'd0),
        .cv_clk(cpu_clk), .cv_we(1'b0), .cv_addr(12'd0), .cv_wdata(8'd0),
        .lv_addr(5'd0), .lv_data(),
        .smp_valid(), .smp_sid(), .smp_data(), .sum_valid(), .sum_u0(), .sum_u1()
    );

    // ---- helpers
    integer fails = 0, checks = 0;
    task check(input ok, input [8*72-1:0] what);
        begin
            checks = checks + 1;
            if (!ok) begin fails = fails + 1; $display("FAIL: %0s", what); end
        end
    endtask
    reg [7:0] q;
    task access(input w, input [16:0] a, input [7:0] d);
        begin
            @(posedge cpu_clk) #1;
            addr = a; wdata = d; we = w; re = !w;
            @(posedge cpu_clk) #1;
            we = 0; re = 0;
            while (!ack) begin @(posedge cpu_clk) #1; end
            q = rdata;
        end
    endtask
    task wr(input [11:0] off, input [7:0] d); access(1, {5'd0, off}, d); endtask
    task rd(input [11:0] off); access(0, {5'd0, off}, 8'd0); endtask
    // two whole POT periods (512 C64 cycles each): one with the new settings from its start, latched at its end
    task periods; repeat (2 * 512 * 32 + 64) @(posedge sys_clk); endtask
    reg [7:0] px, py;
    task read_pots;
        begin
            @(negedge sys_clk) sa = 10'h019;
            @(negedge sys_clk) begin px = sdout; check(shit, "$D419 is the SID's"); end
            sa = 10'h01A;
            @(negedge sys_clk) begin py = sdout; check(shit, "$D41A is the SID's"); end
        end
    endtask
    task expect_pots(input [7:0] ex, input [7:0] ey, input [8*48-1:0] what);
        begin
            periods;
            read_pots;
            if (px !== ex || py !== ey)
                $display("  %0s: $D419 %02X $D41A %02X, want %02X %02X", what, px, py, ex, ey);
            check(px === ex && py === ey, what);
        end
    endtask
    // the two pins in the middle of the discharge and of the count, and how many app clocks DIS takes to follow each phase change
    integer lat_d, lat_c;
    reg dis_d, adj_d, dis_c, adj_c;
    task pins_phases(input exp_dis_d, input exp_dis_c);
        begin
            @(posedge sid_pot_dis);
            lat_d = 0;
            while (PADDLE_DIS !== exp_dis_d && lat_d < 64) begin @(posedge cpu_clk); lat_d = lat_d + 1; end
            repeat (128 * 32) @(posedge sys_clk);
            dis_d = PADDLE_DIS; adj_d = PADDLE_ADJ;
            @(negedge sid_pot_dis);
            lat_c = 0;
            while (PADDLE_DIS !== exp_dis_c && lat_c < 64) begin @(posedge cpu_clk); lat_c = lat_c + 1; end
            repeat (128 * 32) @(posedge sys_clk);
            dis_c = PADDLE_DIS; adj_c = PADDLE_ADJ;
        end
    endtask

    initial begin
        pos[0] = 9'd40; pos[1] = 9'd200; pos[2] = 9'd123; pos[3] = 9'd7;
        #300;
        // ---- the registers
        rd(12'h050); check(q === 8'h00 && pot_pins_r === 8'h00, "POT_PINS reset 0");
        rd(12'h051); check(q === 8'h00 && pot_mode === 1'b0, "POT_MODE reset 0");
        rd(12'h052); check(q === 8'hFF && pot_x1 === 8'hFF, "POT_X1 reset 0xFF");
        rd(12'h053); check(q === 8'hFF && pot_y1 === 8'hFF, "POT_Y1 reset 0xFF");
        wr(12'h050, 8'h31); rd(12'h050); check(q === 8'h31 && pot_pins_r === 8'h31, "POT_PINS reads back");
        wr(12'h051, 8'hFE); rd(12'h051); check(q === 8'h00 && pot_mode === 1'b0, "POT_MODE: b0 only");
        wr(12'h052, 8'h5A); rd(12'h052); check(q === 8'h5A && pot_x1 === 8'h5A, "POT_X1 reads back");
        wr(12'h053, 8'hA5); rd(12'h053); check(q === 8'hA5 && pot_y1 === 8'hA5, "POT_Y1 reads back");

        // ---- the pins per phase
        wr(12'h050, 8'h31);
        pins_phases(1'b0, 1'b1);
        $display("POT_PINS 0x31: discharge DIS %b ADJ %b (DIS after %0d app clocks), count DIS %b ADJ %b (after %0d)",
                 dis_d, adj_d, lat_d, dis_c, adj_c, lat_c);
        check(dis_d === 1'b0 && adj_d === 1'bz, "0x31: DIS low, ADJ released in the discharge");
        check(dis_c === 1'b1 && adj_c === 1'bz, "0x31: DIS high, ADJ released in the count");
        check(lat_d <= 4 && lat_c <= 4, "0x31: DIS follows the phase within 4 app clocks");
        wr(12'h050, 8'h0D);
        pins_phases(1'b0, 1'bz);
        $display("POT_PINS 0x0D: discharge DIS %b ADJ %b, count DIS %b ADJ %b", dis_d, adj_d, dis_c, adj_c);
        check(dis_d === 1'b0 && adj_d === 1'b1, "0x0D: DIS low, ADJ high in the discharge");
        check(dis_c === 1'bz && adj_c === 1'bz, "0x0D: both released in the count");
        wr(12'h050, 8'h00);
        pins_phases(1'bz, 1'bz);
        check(dis_d === 1'bz && adj_d === 1'bz && dis_c === 1'bz && adj_c === 1'bz, "0x00: both released throughout");

        // ---- a 1351 in each port (POT_PINS 0x31, the measured setting)
        wr(12'h050, 8'h31);
        pa = 8'h40;  expect_pots(8'd40, 8'd200, "PA6: port 1 (40, 200)");
        pa = 8'h80;  expect_pots(8'd123, 8'd7, "PA7: port 2 (123, 7)");
        pa = 8'h00;  expect_pots(8'hFF, 8'hFF, "neither port selected");
        pa = 8'h00; ddra = 8'h3F;
        expect_pots(8'd40, 8'd7, "PA6/PA7 inputs: both ports, the earlier line");
        ddra = 8'hFF; pa = 8'h40;
        pos[0] = 9'd0; pos[1] = 9'd254;
        expect_pots(8'd0, 8'd254, "port 1 (0, 254)");
        pos[0] = 9'd255; pos[1] = 9'd1;
        expect_pots(8'hFF, 8'd1, "port 1 (255, 1)");
        pos[0] = 9'h1FF; pos[1] = 9'h1FF;
        expect_pots(8'hFF, 8'hFF, "port 1 empty");
        btn = 2'b01;
        expect_pots(8'd0, 8'hFF, "the USB pad's POT X button");
        btn = 2'b00;
        pos[0] = 9'd99; pos[1] = 9'd150;

        // ---- the generator (the USB mouse as a 1351 on port 1)
        wr(12'h052, 8'h00); wr(12'h053, 8'h01); wr(12'h051, 8'h01);
        expect_pots(8'h00, 8'h01, "generator 0x00, 0x01");
        wr(12'h052, 8'h80); wr(12'h053, 8'hFE);
        expect_pots(8'h80, 8'hFE, "generator 0x80, 0xFE");
        wr(12'h052, 8'hFF); wr(12'h053, 8'h7F);
        expect_pots(8'hFF, 8'h7F, "generator 0xFF, 0x7F");
        wr(12'h052, 8'h37); wr(12'h053, 8'hC8);
        expect_pots(8'h37, 8'hC8, "generator 0x37, 0xC8");
        pa = 8'h80;
        expect_pots(8'd123, 8'd7, "generator on: port 2 keeps its comparators");
        pa = 8'h40; wr(12'h051, 8'h00);
        expect_pots(8'd99, 8'd150, "POT_MODE 0: port 1's comparators again");

        $display("%0d checks", checks);
        if (fails == 0) $display("PASS"); else $display("FAIL %0d of %0d checks", fails, checks);
        $finish;
    end
endmodule
