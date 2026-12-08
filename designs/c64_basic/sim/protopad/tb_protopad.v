// SPDX-License-Identifier: GPL-3.0-or-later
// U26: c64_protopad.v (cores/icepi) against the Protopad Developer Guide 2.2. A CIA port model (DDR, PORT; a read gives the CIA's drive
// ANDed with the pad's pulls on bits 0-4) runs the guide's two routines (3.2.2.1 naive, 3.2.2.2 fast) as 6502 cycles of 32 clocks:
//   - every button alone, none, all and a mixed set, in both routines: the 12 bits as the guide's buttons1/buttons2 (0 = pressed);
//   - the buttons are latched at the start: a change during the transaction does not show;
//   - KERNAL's keyboard scan ($DC00 = $00, then $FE ...): the pad starts and ends, the joystick lines are back after it;
//   - compatibility mode: Up Down Left Right and B on the lines, A on POTX, Y on POTY; none with pot_off; none in joystick mode;
//   - joystick mode never starts native mode.
// Prints PASS or FAIL n.
`timescale 1ns/1ps
module tb_protopad;
  reg clk = 1'b0;
  always #15.86 clk = ~clk;                 // 31.53 MHz, the PAL dot4x
  reg        rst = 1'b0;
  reg [11:0] word = 12'd0;
  reg        proto = 1'b1, pot_off = 1'b0;
  reg  [7:0] ddr = 8'h00, port = 8'h00;
  wire [7:0] drive = ~ddr | port;
  wire [4:0] lines;
  wire [1:0] pots;
  c64_protopad dut (.clk(clk), .rst(rst), .word(word), .proto(proto), .pot_off(pot_off), .drive(drive[4:0]),
                    .lines(lines), .pots(pots));

  integer fails = 0;
  task cyc(input integer n); repeat (32 * n) @(posedge clk); endtask
  // a 6502 store: the write lands in the instruction's last cycle
  task st_ddr(input [7:0] v); begin cyc(3); ddr = v; cyc(1); end endtask
  task st_port(input [7:0] v); begin cyc(3); port = v; cyc(1); end endtask
  task ld(output [7:0] v); begin cyc(3); v = {drive[7:5], drive[4:0] & ~lines}; cyc(1); end endtask
  task check(input [255:0] what, input [7:0] got, input [7:0] want);
    if (got !== want) begin
      fails = fails + 1;
      $display("FAIL %0s: got %02x want %02x (word %03x)", what, got, want, word);
    end
  endtask

  // the guide's bits: buttons1 00BA>< v^, buttons2 00TERLYX, 0 = pressed
  function [5:0] exp1(input [11:0] w); exp1 = ~{w[1], w[0], w[11], w[10], w[9], w[8]}; endfunction
  function [5:0] exp2(input [11:0] w); exp2 = ~{w[7], w[6], w[5], w[4], w[3], w[2]}; endfunction

  reg [7:0] a, b1, b2;
  reg       found;
  // 3.2.2.1, port 2 (CIA port A), pre-condition: bits 4-0 input
  task naive;
    begin
      st_port(8'h00); st_ddr(8'h1F); cyc(6);
      st_ddr(8'h18); cyc(6);
      ld(a); found = (a & 8'h07) == 0;
      if (found) begin
        st_port(8'h08); cyc(6); ld(a); b1 = (a & 8'h07) << 3;
        st_port(8'h00); cyc(6); ld(a); b1 = b1 | (a & 8'h07);
        st_port(8'h08); cyc(6); ld(a); b2 = (a & 8'h07) << 3;
        st_port(8'h00); cyc(6); ld(a); b2 = b2 | (a & 8'h07);
      end
      st_ddr(8'h00);
    end
  endtask
  // 3.2.2.2, port 2: X = 0, Y = 8, pre-condition: bits 7-0 input
  task fast(input integer change_at);    // change_at 1..3: the word changes after that read (latching)
    reg [7:0] r;
    begin
      st_port(8'h00); st_ddr(8'hFF); cyc(4);
      st_ddr(8'hF8); cyc(6);
      ld(a); st_port(8'h08);             // lda $dc00 / sty $dc00 (clock 1)
      found = (a & 8'h07) == 0;
      if (found) begin
        cyc(2); ld(a); st_port(8'h00);   // nop / lda / stx (clock 2)
        if (change_at == 1) word = ~word;
        cyc(6); ld(r); a = (a << 3) ^ r; st_port(8'h08); b1 = a;
        if (change_at == 2) word = ~word;
        cyc(2); ld(a); st_port(8'h00);
        if (change_at == 3) word = ~word;
        cyc(6); ld(r); a = (a << 3) ^ r; b2 = a;
      end
      st_ddr(8'h00);
    end
  endtask

  integer i, k;
  reg [11:0] w0;
  reg [7:0] pa;
  initial begin
    rst = 1'b1; cyc(2); rst = 1'b0; cyc(2);
    // ---- native mode, both routines, every button alone, none, all, a mixed set
    for (k = 0; k < 15; k = k + 1) begin
      word = k < 12 ? (12'd1 << k) : (k == 12 ? 12'h000 : (k == 13 ? 12'hFFF : 12'hA5C));
      cyc(4);
      naive;
      check("naive found", {7'd0, found}, 8'd1);
      check("naive buttons1", b1, {2'b00, exp1(word)});
      check("naive buttons2", b2, {2'b00, exp2(word)});
      cyc(10);
      fast(0);
      check("fast found", {7'd0, found}, 8'd1);
      check("fast buttons1", b1, {2'b01, exp1(word)});
      check("fast buttons2", b2, {2'b01, exp2(word)});
      cyc(10);
    end
    // ---- latching: the word changes during the transaction, the bits are those of the start
    for (k = 1; k <= 3; k = k + 1) begin
      word = 12'h3C9; w0 = word; cyc(4);
      fast(k);
      check("latched buttons1", b1, {2'b01, exp1(w0)});
      check("latched buttons2", b2, {2'b01, exp2(w0)});
      word = w0; cyc(10);
    end
    // ---- KERNAL's scan with B and Up held: the pad starts at $00 and ends at $FE; the stick is back after it
    word = 12'h102;                     // B (fire), Up
    cyc(4);
    st_ddr(8'hFF); st_port(8'h00); cyc(4);
    for (i = 0; i < 8; i = i + 1) begin st_port(~(8'd1 << i)); cyc(4); end
    st_port(8'h7F); st_ddr(8'h00); cyc(4);
    ld(pa);
    check("after the scan: stick", pa & 8'h1F, 8'h1F & ~8'h11);
    // ---- compatibility mode: the lines and the POT lines
    word = 12'h000; cyc(4);
    ld(pa); check("idle lines", pa & 8'h1F, 8'h1F);
    check("idle pots", {6'd0, pots}, 8'h00);
    word = 12'h001; cyc(4); check("A on POTX", {6'd0, pots}, 8'h01);
    word = 12'h008; cyc(4); check("Y on POTY", {6'd0, pots}, 8'h02);
    word = 12'h009; pot_off = 1'b1; cyc(4); check("pot_off", {6'd0, pots}, 8'h00);
    pot_off = 1'b0;
    word = 12'hF02; cyc(4); ld(pa);                   // B and all four directions
    check("compat lines", pa & 8'h1F, 8'h00);
    // ---- joystick mode: the same lines, no POT, never native
    proto = 1'b0; word = 12'h109; cyc(4);              // A, Y, Up: only Up shows
    ld(pa); check("joy lines", pa & 8'h1F, 8'h1E);
    check("joy pots", {6'd0, pots}, 8'h00);
    word = 12'h000; cyc(4);
    naive;
    check("joy: no native", {7'd0, found}, 8'd0);
    // ---- back to the Protopad: it answers again
    proto = 1'b1; word = 12'h800; cyc(4);
    fast(0);
    check("again found", {7'd0, found}, 8'd1);
    check("again buttons1", b1, {2'b01, exp1(word)});
    if (fails == 0) $display("PASS");
    else $display("FAIL %0d", fails);
    $finish;
  end
endmodule
