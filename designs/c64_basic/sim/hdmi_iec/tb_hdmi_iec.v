// SPDX-License-Identifier: GPL-3.0-or-later
// hdmi_enc/packet_picker.sv: the IEC 60958 channel-status block in the audio sample packets (MultiCore T275, their #189). A strict sink
// (Sony KDL-22S5700) mutes when a block is not 192 frames. The bench feeds samples and packet slots as hdmi.v does (packet_enable at a
// slot's last pixel, packet_pixel_counter 0..31) and reads every audio sample packet (HB0 = 0x02) at its last pixel: four frames, the
// B flag of frame i in HB1 bit 4+i (header[20+i]). Checks:
//   - the first B flag is frame 0 (the counter starts at 0 after reset);
//   - every next B flag is exactly 192 frames after the one before, and at least five blocks are seen;
//   - no packet carries two B flags.
// Prints PASS or FAIL n.
`timescale 1ns/1ps
module tb_hdmi_iec;
  reg clk = 1'b0;
  always #5 clk = ~clk;
  reg        rst = 1'b1;
  reg        sample_en = 1'b0;
  reg  [4:0] ppc = 5'd0;
  reg [23:0] s0 = 24'd0, s1 = 24'd0;
  wire       packet_enable = ppc == 5'd31;
  wire [23:0] header;
  wire [55:0] sub0, sub1, sub2, sub3;

  packet_picker #(.VIDEO_ID_CODE(16), .IT_CONTENT(1'b1), .AUDIO_RATE(48000), .AUDIO_BIT_WIDTH(24),
                  .VENDOR_NAME(64'h0), .PRODUCT_DESCRIPTION(128'h0), .SOURCE_DEVICE_INFORMATION(8'h0)) dut (
    .clk_pixel(clk), .ce(1'b1), .reset(rst), .vic(7'd16), .aspect(2'b10),
    .video_field_end(1'b0), .packet_enable(packet_enable), .packet_pixel_counter(ppc),
    .audio_sample_word_0(s0), .audio_sample_word_1(s1), .audio_sample_en(sample_en),
    .header(header), .sub_0(sub0), .sub_1(sub1), .sub_2(sub2), .sub_3(sub3));

  // packet slots back to back; a sample every 11 clocks (more than four per 32, so most slots carry a sample packet)
  integer t = 0;
  always @(posedge clk) begin
    t <= t + 1;
    if (!rst) ppc <= ppc + 5'd1;
    sample_en <= !rst && (t % 11 == 0);
    if (t % 11 == 0) begin s0 <= s0 + 24'd1; s1 <= s1 - 24'd1; end
  end

  integer fails = 0, frame = 0, last_b = -1, blocks = 0, packets = 0, i, nb;
  always @(negedge clk) if (!rst && ppc == 5'd31 && header[7:0] == 8'h02) begin
    packets = packets + 1;
    nb = 0;
    for (i = 0; i < 4; i = i + 1)
      if (header[20 + i]) begin
        nb = nb + 1;
        if (last_b < 0) begin
          if (frame + i != 0) begin fails = fails + 1; $display("FAIL first B flag at frame %0d, want 0", frame + i); end
        end else if (frame + i - last_b != 192) begin
          fails = fails + 1;
          $display("FAIL B flag at frame %0d, %0d after the one before, want 192", frame + i, frame + i - last_b);
        end
        last_b = frame + i;
        blocks = blocks + 1;
      end
    if (nb > 1) begin fails = fails + 1; $display("FAIL packet at frame %0d carries %0d B flags", frame, nb); end
    frame = frame + 4;
  end

  initial begin
    repeat (4) @(posedge clk);
    rst = 1'b0;
    wait (blocks >= 6 || fails > 20);
    repeat (40) @(posedge clk);
    $display("%0d sample packets, %0d frames, %0d B flags", packets, frame, blocks);
    if (blocks < 6) begin fails = fails + 1; $display("FAIL only %0d B flags", blocks); end
    if (fails == 0) $display("PASS");
    else $display("FAIL %0d", fails);
    $finish;
  end
endmodule
