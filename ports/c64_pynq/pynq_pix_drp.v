// SPDX-License-Identifier: GPL-3.0-or-later
// pynq_pix_drp: sets the pixel clock's MMCM (mmcm_pix of the PYNQ-Z2 top level)
// for the family of the HDMI row, in the place c64_basic's cdce_mode.v has for
// the C64 Ultimate's clock synthesizer.
//
// mmcm_pix multiplies the reference (125/104 of the C64's clock) so that an
// HDMI frame is exactly a VIC frame (hdmi_modes.vh, hm_cdce_lock):
//   50 Hz rows (576p50):   25/7   M 25, O 7   2,700,000 clocks a frame
//   60 Hz rows (640x480):  16/5   M 16, O 5   2,104,000 clocks a frame
// rst starts the sequence, as it does for cdce_mode: power-up, a lock loss of
// the C64's clocks (a System Mode switch, mode_ctl.v step 5) and every mode
// request (mode_req.v vm_rst). v60 has to be steady from rst on. The MMCM is
// held in reset while its registers are written (read, keep the bits XAPP888
// reserves, write); done goes high after the last write, the MMCM locks on its
// own then.
//
// DRP words: AMD's XAPP888 functions evaluated by pix_drp_gen.v. Both settings
// are integer ones, so no register of another output is touched.
module pynq_pix_drp (
    input  wire        clk,             // 50 MHz
    input  wire        rst,
    input  wire        v60,             // the row's family: 1 = 60 Hz
    output reg         mmcm_rst = 1'b1,
    output reg   [6:0] daddr = 7'd0,
    output reg  [15:0] di = 16'd0,
    input  wire [15:0] dout,
    output reg         den = 1'b0,
    output reg         dwe = 1'b0,
    input  wire        drdy,
    output reg         done = 1'b0
);
    localparam NREG = 11;
    function [38:0] drp(input f, input [3:0] k);    // {address, bits kept, value}
        case ({f, k})
            {1'b0, 4'd0}:  drp = {7'h28, 16'h0000, 16'hFFFF};
            {1'b0, 4'd1}:  drp = {7'h08, 16'h1000, 16'h00C4};
            {1'b0, 4'd2}:  drp = {7'h09, 16'h8000, 16'h0080};
            {1'b0, 4'd3}:  drp = {7'h16, 16'hC000, 16'h1041};
            {1'b0, 4'd4}:  drp = {7'h14, 16'h1000, 16'h030D};
            {1'b0, 4'd5}:  drp = {7'h15, 16'h8000, 16'h0080};
            {1'b0, 4'd6}:  drp = {7'h18, 16'hFC00, 16'h0190};
            {1'b0, 4'd7}:  drp = {7'h19, 16'h8000, 16'h7C01};
            {1'b0, 4'd8}:  drp = {7'h1A, 16'h8000, 16'h7FE9};
            {1'b0, 4'd9}:  drp = {7'h4E, 16'h66FF, 16'h1100};
            {1'b0, 4'd10}: drp = {7'h4F, 16'h666F, 16'h9000};
            {1'b1, 4'd0}:  drp = {7'h28, 16'h0000, 16'hFFFF};
            {1'b1, 4'd1}:  drp = {7'h08, 16'h1000, 16'h0083};
            {1'b1, 4'd2}:  drp = {7'h09, 16'h8000, 16'h0080};
            {1'b1, 4'd3}:  drp = {7'h16, 16'hC000, 16'h1041};
            {1'b1, 4'd4}:  drp = {7'h14, 16'h1000, 16'h0208};
            {1'b1, 4'd5}:  drp = {7'h15, 16'h8000, 16'h0000};
            {1'b1, 4'd6}:  drp = {7'h18, 16'hFC00, 16'h0271};
            {1'b1, 4'd7}:  drp = {7'h19, 16'h8000, 16'h7C01};
            {1'b1, 4'd8}:  drp = {7'h1A, 16'h8000, 16'h7FE9};
            {1'b1, 4'd9}:  drp = {7'h4E, 16'h66FF, 16'h9900};
            {1'b1, 4'd10}: drp = {7'h4F, 16'h666F, 16'h8100};
            default:       drp = {7'h28, 16'h0000, 16'hFFFF};
        endcase
    endfunction

    localparam S_WAIT = 3'd0, S_RD = 3'd1, S_RDW = 3'd2, S_WR = 3'd3, S_WRW = 3'd4, S_DONE = 3'd5;
    reg  [2:0]  st = S_WAIT;
    reg  [3:0]  k = 4'd0;
    reg  [5:0]  t = 6'd0;
    reg         fam = 1'b0;
    reg  [15:0] rd = 16'd0;
    wire [38:0] w = drp(fam, k);
    always @(posedge clk) begin
        den <= 1'b0;
        dwe <= 1'b0;
        case (st)
            S_WAIT: begin                       // the MMCM's reset has to be seen before its registers are touched
                t <= t + 6'd1;
                fam <= v60;
                if (&t) begin k <= 4'd0; st <= S_RD; end
            end
            S_RD: begin
                daddr <= w[38:32]; den <= 1'b1; st <= S_RDW;
            end
            S_RDW: if (drdy) begin
                rd <= dout; st <= S_WR;
            end
            S_WR: begin
                di <= (rd & w[31:16]) | w[15:0]; den <= 1'b1; dwe <= 1'b1; st <= S_WRW;
            end
            S_WRW: if (drdy) begin
                if (k == NREG - 1) begin mmcm_rst <= 1'b0; done <= 1'b1; st <= S_DONE; end
                else begin k <= k + 4'd1; st <= S_RD; end
            end
            default: ;                          // S_DONE
        endcase
        if (rst) begin
            st <= S_WAIT; t <= 6'd0; mmcm_rst <= 1'b1; done <= 1'b0;
        end
    end
endmodule
