// SPDX-License-Identifier: GPL-3.0-or-later
// U26 (docs/specs/U26-protopad.md): one control port's USB pad as a Protovision Protopad (Protopad Developer Guide 2.2, §3), or as a
// joystick. The app writes the pad's 12 buttons (the base's pad service, [pad] output "registers") and the mode into trx_io page 0
// 0x054-0x058; c64_top.v ORs what this module pulls into the port's lines (joy_a / joy_b) and its POT pulls into c64_keyboard.v.
//
// Joystick (proto 0): up, down, left, right and fire = B on the five lines, no POT.
// Protopad, compatibility mode: the same lines; A charges POTX and Y POTY (D1), unless the port's POT lines are the mouse's (pot_off, D3).
// Protopad, native mode: the CIA driving bits 0-4 all low starts it (the buttons are latched). Bits 0-2 are then held low as the handshake;
// each change of bit 3 (Clock) puts the next three buttons on bits 2, 1, 0 (0 = pressed: a pressed button is pulled low, as Steel Ranger 2
// reads it, spec §2.1); bit 4 (Keep) high ends it. After the fourth group further clocks keep the fourth (the guide defines no fifth).
//
// `drive` is the CIA's own drive of the port (~DDR | PORT): the start is seen on it, never on the merged line, so the pad's own pulls in
// compatibility mode cannot start native mode.
module c64_protopad (
  input  wire        clk,
  input  wire        rst,
  input  wire [11:0] word,      // bit n = button n: A B X Y L R Select Start Up Down Left Right, 1 = pressed (the app's clock)
  input  wire        proto,     // 1 = Protopad, 0 = joystick (the app's clock)
  input  wire        pot_off,   // the port's POT lines belong to the mouse (the app's clock)
  input  wire  [4:0] drive,     // the CIA's drive of bits 0-4: 1 = driven high or an input
  output wire  [4:0] lines,     // pulls: up, down, left, right, fire (1 = held low)
  output wire  [1:0] pots       // POTX, POTY charged (1 = a pressed button)
);
  // The app writes a byte at a time and the bits change at most every few ms: two flip-flops, as app_input.v does.
  (* ASYNC_REG = "TRUE" *) reg [13:0] s1 = 14'd0, s2 = 14'd0;
  always @(posedge clk) begin
    s1 <= {pot_off, proto, word};
    s2 <= s1;
  end
  wire [11:0] w     = s2[11:0];
  wire        pr    = s2[12];
  wire        pof   = s2[13];

  reg         native = 1'b0;
  reg   [2:0] grp_n  = 3'd0;    // clock changes since the start, 0..4
  reg         clk_q  = 1'b0;    // bit 3 as last seen
  reg  [11:0] lat    = 12'd0;   // the buttons latched at the start
  always @(posedge clk) begin
    if (rst || !pr) begin
      native <= 1'b0;
      grp_n  <= 3'd0;
    end else if (!native) begin
      if (drive == 5'b00000) begin
        native <= 1'b1;
        grp_n  <= 3'd0;
        clk_q  <= 1'b0;
        lat    <= w;
      end
    end else if (drive[4]) begin
      native <= 1'b0;
      grp_n  <= 3'd0;
    end else if (drive[3] != clk_q) begin
      clk_q <= drive[3];
      if (grp_n != 3'd4)
        grp_n <= grp_n + 3'd1;
    end
  end

  // Data 2, 1, 0 per group (guide 3.2.1.2); group 0 is the handshake
  reg [2:0] data;
  always @(*) begin
    case (grp_n)
    3'd0:    data = 3'b111;
    3'd1:    data = {lat[1],  lat[0], lat[11]};    // B, A, Right
    3'd2:    data = {lat[10], lat[9], lat[8]};     // Left, Down, Up
    3'd3:    data = {lat[7],  lat[6], lat[5]};     // Start, Select, R
    default: data = {lat[4],  lat[3], lat[2]};     // L, Y, X
    endcase
  end

  wire [4:0] stick = {w[1], w[11], w[10], w[9], w[8]};    // fire = B, right, left, down, up
  assign lines = native ? {2'b00, data} : stick;
  assign pots  = (pr && !native && !pof) ? {w[3], w[0]} : 2'b00;   // POTY = Y, POTX = A
endmodule
