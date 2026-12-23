// SPDX-License-Identifier: GPL-3.0-or-later
// pynq_mgmt: AXI4-Lite slave for the ARM side of the PYNQ-Z2 (M_AXI_GP0,
// 0x43C0_0000): what a debugger (xsdb) or a program on the PS needs to start
// the Ultimate application on the RISC-V in the PL and to read its console.
// 32-bit accesses only; byte offsets:
//
//   0x00  ID        'C64P' (0x43363450)                                  ro
//   0x04  CTRL      bit 0 = hold the RISC-V in reset (1 after power-up)  rw
//                   bit 1 = a program serves the flash window (FLASH_REQ);
//                   0: every access is answered at once and reads 0xFF,
//                   an empty flash
//   0x08  RAM_BASE  physical address of the 128 MB the PL uses in the    rw
//                   PS DDR (reset 0x1000_0000)
//   0x0C  STATUS    bit 0 = AXI error on the memory port (sticky),       ro
//                   bit 1 = console FIFO overflowed (sticky),
//                   bit 2 = the RISC-V is in reset
//   0x10  CONSOLE   bit 31 = a byte is there, bits 7:0 the byte; a read  ro
//                   with bit 31 set takes it out of the FIFO
//   0x14  CON_COUNT bytes the application has written to its console     ro
//   0x18  CON_FILL  bytes waiting in the FIFO                            ro
//   0x20..0x2C  RV_TAP  the RISC-V's state (ultimate_sys rv_tap), words  ro
//   0x30  MEM_RD    read commands taken by the memory port               ro
//   0x34  MEM_WR    write commands taken by the memory port              ro
//   0x40  DBG_ADDR  bits 23:0 address in c64_basic's debug map           rw
//                   (jtag_dbg.v / top.v: C64 RAM from 0, registers from
//                   0x100000, ...), bit 31 = the C64's ROM block in place
//                   of its RAM (char 0x0000, KERNAL 0x2000, BASIC 0x4000),
//                   bit 30 = add 4 after every DBG_DATA4 write
//   0x44  DBG_DATA  write: write the word at DBG_ADDR; read: the result  rw
//                   of the last read
//   0x48  DBG_CMD   write 1: read at DBG_ADDR; read: bit 0 = busy        rw
//   0x4C  DBG_DATA4 write: four bytes from DBG_ADDR on, bits 7:0 first   wo
//   0x50  KEYS_LO   the C64 keyboard matrix, bit col * 8 + row, 1 = key  rw
//   0x54  KEYS_HI   down
//   0x58  JOY       bits 4:0 joystick 1, 9:5 joystick 2 (up, down, left, rw
//                   right, fire; 1 = pressed), bit 10 RESTORE
//   0x60  FLASH_REQ bit 31 = the application waits in an access of its   ro
//                   flash window, bit 30 = it is a write, bits 11:8 the
//                   address (Gideon's spi_peripheral_io: 0-3 data, 8 CS
//                   control), bits 7:0 the byte written
//   0x64  FLASH_ACK write: ends the access, bits 7:0 = the byte read     wo
//   0x80..0x9C  Ethernet, see pynq_eth.v
module pynq_mgmt (
    input  wire        clk,
    input  wire        rst_n,

    input  wire [11:0] s_awaddr,
    input  wire        s_awvalid,
    output reg         s_awready = 1'b0,
    input  wire [31:0] s_wdata,
    input  wire        s_wvalid,
    output reg         s_wready = 1'b0,
    output wire [1:0]  s_bresp,
    output reg         s_bvalid = 1'b0,
    input  wire        s_bready,
    input  wire [11:0] s_araddr,
    input  wire        s_arvalid,
    output reg         s_arready = 1'b0,
    output reg  [31:0] s_rdata,
    output wire [1:0]  s_rresp,
    output reg         s_rvalid = 1'b0,
    input  wire        s_rready,

    output reg         cpu_hold = 1'b1,
    output reg  [31:0] ram_base = 32'h1000_0000,
    input  wire        mem_err,
    input  wire        cpu_in_reset,
    input  wire        con_valid,
    input  wire [7:0]  con_data,
    input  wire [127:0] rv_tap,
    input  wire        mem_rd_ev,
    input  wire        mem_wr_ev,

    // to pynq_dbg.v (the C64's clock)
    output reg         dbg_tgl = 1'b0,
    output reg  [1:0]  dbg_op = 2'd0,
    output reg  [23:0] dbg_addr = 24'd0,
    output reg  [31:0] dbg_wdata = 32'd0,
    output reg         dbg_rom = 1'b0,
    input  wire        dbg_done_tgl,
    input  wire [31:0] dbg_result,

    // the application's flash window (ultimate_sys xflash_*, same clock)
    input  wire        fl_read,
    input  wire        fl_write,
    input  wire [3:0]  fl_addr,
    input  wire [7:0]  fl_wdata,
    output reg  [7:0]  fl_rdata = 8'hFF,
    output reg         fl_ack = 1'b0,

    // pynq_eth.v's registers
    output reg         x_wr = 1'b0,
    output reg  [2:0]  x_waddr = 3'd0,
    output reg  [31:0] x_wdata = 32'd0,
    output reg         x_rd = 1'b0,
    output wire [2:0]  x_raddr,
    input  wire [31:0] x_rdata,

    output reg  [63:0] keys = 64'd0,
    output reg  [10:0] joy = 11'd0
);
    // the debug port: one command at a time, busy until pynq_dbg answers
    (* ASYNC_REG = "TRUE" *) reg [2:0] dbg_done_s = 3'b000;
    reg         dbg_busy = 1'b0, dbg_inc = 1'b0, dbg_was4 = 1'b0, dbg_start = 1'b0;
    reg  [31:0] dbg_rdata = 32'd0;
    wire        dbg_done = dbg_done_s[2] != dbg_done_s[1];
    always @(posedge clk) dbg_done_s <= {dbg_done_s[1:0], dbg_done_tgl};

    reg        fl_pend = 1'b0, fl_wr = 1'b0, fl_serve = 1'b0;
    reg [3:0]  fl_a = 4'd0;
    reg [7:0]  fl_d = 8'd0;

    assign s_bresp = 2'b00;
    assign s_rresp = 2'b00;

    // console FIFO, 4096 bytes; a byte that finds it full is dropped
    reg  [7:0]  fifo [0:4095];
    reg  [12:0] wp = 13'd0, rp = 13'd0;
    wire [12:0] fill  = wp - rp;
    wire        empty = (wp == rp);
    wire        full  = fill[12];
    reg  [7:0]  head;
    reg         head_valid = 1'b0;      // head is the byte at rp (both one clock behind the pointers)
    reg         ovf = 1'b0;
    reg  [31:0] con_count = 32'd0, mem_rd = 32'd0, mem_wr = 32'd0;
    reg         pop = 1'b0;

    always @(posedge clk) begin
        if (con_valid) begin
            con_count <= con_count + 1'b1;
            if (!full) begin
                fifo[wp[11:0]] <= con_data;
                wp <= wp + 1'b1;
            end else
                ovf <= 1'b1;
        end
        head <= fifo[rp[11:0]];
        head_valid <= !empty;
        if (pop) rp <= rp + 1'b1;
        if (mem_rd_ev) mem_rd <= mem_rd + 1'b1;
        if (mem_wr_ev) mem_wr <= mem_wr + 1'b1;
        if (!rst_n) begin
            wp <= 13'd0; rp <= 13'd0; ovf <= 1'b0;
            con_count <= 32'd0; mem_rd <= 32'd0; mem_wr <= 32'd0;
        end
    end

    // The head register follows rp one clock later: a read is answered two
    // clocks after its address was taken, and a pop is over before the next.
    reg [1:0]  rd_wait = 2'b00;
    reg [11:0] raddr;
    assign x_raddr = raddr[4:2];

    always @(posedge clk) begin
        s_awready <= 1'b0;
        s_wready  <= 1'b0;
        s_arready <= 1'b0;
        pop       <= 1'b0;
        dbg_start <= 1'b0;
        fl_ack    <= 1'b0;
        x_wr      <= 1'b0;
        x_rd      <= 1'b0;
        if ((fl_read | fl_write) && !fl_serve) begin
            fl_rdata <= 8'hFF;
            fl_ack   <= 1'b1;
        end else if (fl_read | fl_write) begin
            fl_pend <= 1'b1;
            fl_wr   <= fl_write;
            fl_a    <= fl_addr;
            fl_d    <= fl_wdata;
        end
        if (dbg_start) begin
            dbg_busy <= 1'b1;
            dbg_tgl  <= ~dbg_tgl;
        end
        if (dbg_done) begin
            dbg_busy <= 1'b0;
            if (dbg_op == 2'd1) dbg_rdata <= dbg_result;
            if (dbg_was4 && dbg_inc) dbg_addr <= dbg_addr + 24'd4;
        end

        // a write while the debug port is busy waits for it
        if (s_awvalid && s_wvalid && !s_bvalid && !s_awready &&
            !((dbg_busy || dbg_start) && s_awaddr[7:4] == 4'h4)) begin
            s_awready <= 1'b1;
            s_wready  <= 1'b1;
            s_bvalid  <= 1'b1;
            if (s_awaddr[7:5] == 3'b100) begin
                x_wr <= 1'b1; x_waddr <= s_awaddr[4:2]; x_wdata <= s_wdata;
            end
            case (s_awaddr[7:2])
                6'h01: begin cpu_hold <= s_wdata[0]; fl_serve <= s_wdata[1]; end
                6'h02: ram_base <= {s_wdata[31:12], 12'd0};
                6'h10: begin dbg_addr <= s_wdata[23:0]; dbg_rom <= s_wdata[31]; dbg_inc <= s_wdata[30]; end
                6'h11: begin dbg_wdata <= s_wdata; dbg_op <= 2'd2; dbg_was4 <= 1'b0; dbg_start <= 1'b1; end
                6'h12: if (s_wdata[0]) begin dbg_op <= 2'd1; dbg_was4 <= 1'b0; dbg_start <= 1'b1; end
                6'h13: begin dbg_wdata <= s_wdata; dbg_op <= 2'd3; dbg_was4 <= 1'b1; dbg_start <= 1'b1; end
                6'h14: keys[31:0]  <= s_wdata;
                6'h15: keys[63:32] <= s_wdata;
                6'h16: joy <= s_wdata[10:0];
                6'h19: if (fl_pend) begin fl_rdata <= s_wdata[7:0]; fl_ack <= 1'b1; fl_pend <= 1'b0; end
                default: ;
            endcase
        end
        if (s_bvalid && s_bready) s_bvalid <= 1'b0;

        if (s_arvalid && !s_rvalid && rd_wait == 2'b00 && !s_arready) begin
            s_arready <= 1'b1;
            raddr     <= s_araddr;
            rd_wait   <= 2'b01;
        end
        if (rd_wait == 2'b01) rd_wait <= 2'b10;
        if (rd_wait == 2'b10) begin
            rd_wait  <= 2'b00;
            s_rvalid <= 1'b1;
            case (raddr[7:2])
                6'h00: s_rdata <= 32'h43363450;
                6'h01: s_rdata <= {30'd0, fl_serve, cpu_hold};
                6'h02: s_rdata <= ram_base;
                6'h03: s_rdata <= {29'd0, cpu_in_reset, ovf, mem_err};
                6'h04: begin
                    s_rdata <= {head_valid, 23'd0, head};
                    pop     <= head_valid;
                end
                6'h05: s_rdata <= con_count;
                6'h06: s_rdata <= {19'd0, fill};
                6'h08: s_rdata <= rv_tap[31:0];
                6'h09: s_rdata <= rv_tap[63:32];
                6'h0A: s_rdata <= rv_tap[95:64];
                6'h0B: s_rdata <= rv_tap[127:96];
                6'h0C: s_rdata <= mem_rd;
                6'h0D: s_rdata <= mem_wr;
                6'h10: s_rdata <= {dbg_rom, dbg_inc, 6'd0, dbg_addr};
                6'h11: s_rdata <= dbg_rdata;
                6'h12: s_rdata <= {31'd0, dbg_busy | dbg_start};
                6'h14: s_rdata <= keys[31:0];
                6'h15: s_rdata <= keys[63:32];
                6'h16: s_rdata <= {21'd0, joy};
                6'h18: s_rdata <= {fl_pend, fl_wr, 18'd0, fl_a, fl_d};
                6'h20, 6'h21, 6'h22, 6'h23, 6'h24, 6'h25, 6'h26, 6'h27: begin s_rdata <= x_rdata; x_rd <= 1'b1; end
                default: s_rdata <= 32'd0;
            endcase
        end
        if (s_rvalid && s_rready) s_rvalid <= 1'b0;

        if (!rst_n) begin
            s_bvalid <= 1'b0;
            s_rvalid <= 1'b0;
            rd_wait  <= 2'b00;
            cpu_hold <= 1'b1;
            fl_serve <= 1'b0;
            fl_pend  <= 1'b0;
            ram_base <= 32'h1000_0000;
            dbg_busy <= 1'b0;
            keys     <= 64'd0;
            joy      <= 11'd0;
        end
    end
endmodule
