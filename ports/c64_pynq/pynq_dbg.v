// SPDX-License-Identifier: GPL-3.0-or-later
// pynq_dbg: c64_basic's debug port (the 24-bit address space of jtag_dbg.v:
// C64 RAM, the registers at 0x100000, our IO block's pages, the memory
// windows) driven from the ARM side through pynq_mgmt.v instead of a BSCAN
// chain. Same port and timing as jtag_dbg: addr and wdata are held, re and we
// are one clk wide, read data is taken when rvalid.
//
// A command comes from the other clock with a toggle and is answered with a
// toggle: op 1 read, 2 write, 3 write four bytes (wdata[7:0] at addr, the
// next at addr + 1, ...). rom is a level held with the address: the access
// goes to the C64's ROM block (c64_mem.v: char 0x0000, KERNAL 0x2000, BASIC
// 0x4000) instead of its RAM.
module pynq_dbg (
    input  wire        clk,             // the C64's clock (sys_clk)
    input  wire        cmd_tgl,         // other clock; op, a, d, r are stable from it on
    input  wire [1:0]  cmd_op,
    input  wire [23:0] cmd_addr,
    input  wire [31:0] cmd_wdata,
    input  wire        cmd_rom,
    output reg         done_tgl = 1'b0,
    output reg  [31:0] result = 32'd0,  // stable when done_tgl toggles

    output reg  [23:0] addr = 24'd0,
    output reg  [31:0] wdata = 32'd0,
    output reg         rom = 1'b0,
    output reg         re = 1'b0,
    output reg         we = 1'b0,
    input  wire [31:0] rdata,
    input  wire        rvalid
);
    (* ASYNC_REG = "TRUE" *) reg [2:0] tgl_s = 3'b000;
    reg       rd_pending = 1'b0, wr_last = 1'b0;
    reg [1:0] burst = 2'd0;
    always @(posedge clk) begin
        tgl_s   <= {tgl_s[1:0], cmd_tgl};
        re      <= 1'b0;
        we      <= 1'b0;
        wr_last <= 1'b0;
        if (burst != 2'd0) begin
            burst   <= burst - 2'd1;
            addr    <= addr + 24'd1;
            wdata   <= {8'd0, wdata[31:8]};
            we      <= 1'b1;
            wr_last <= (burst == 2'd1);
        end else if (tgl_s[2] != tgl_s[1]) begin
            addr       <= cmd_addr;
            wdata      <= cmd_wdata;
            rom        <= cmd_rom;
            re         <= (cmd_op == 2'd1);
            rd_pending <= (cmd_op == 2'd1);
            we         <= cmd_op[1];
            burst      <= (cmd_op == 2'd3) ? 2'd3 : 2'd0;
            wr_last    <= (cmd_op == 2'd2);
            if (cmd_op == 2'd0) done_tgl <= ~done_tgl;
        end
        // a write is done the clock after its last we
        if (wr_last) done_tgl <= ~done_tgl;
        if (rd_pending && rvalid) begin
            result     <= rdata;
            rd_pending <= 1'b0;
            done_tgl   <= ~done_tgl;
        end
    end
endmodule
