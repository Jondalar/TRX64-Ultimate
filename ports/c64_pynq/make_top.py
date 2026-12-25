#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the PYNQ-Z2 top level from designs/c64_basic/top.v.

    make_top.py <c64_basic/top.v> <out/pynq_top.v>

The C64, the Ultimate application's system and everything between them stay as
c64_basic has them; only what touches the board is exchanged. Each change below
names the text of top.v it replaces and must find it exactly once, so a change
of top.v that this script does not know stops the build instead of going
unnoticed.

What changes:
  - ports: the PS's pins, the 125 MHz oscillator, HDMI OUT, buttons, LEDs, a UART
  - every pin the PYNQ-Z2 does not have becomes a wire at its idle level
  - clocks: one MMCM makes 50 MHz, 100 MHz and the audio clock from 125 MHz; the
    C64's MMCM (with its System Mode reprogramming) is fed from that 50 MHz
  - memory: the PS DDR through ui2axi in place of the DDR2 controller
  - HDMI: the two rows with five TMDS clocks a pixel (576p50, 640x480 at 60 Hz),
    pixel clock from two MMCMs in a row (125/104, then 25/7 or 16/5 of the C64's
    clock: exactly the VIC's frame; pynq_pix_drp sets the second for the System
    Mode's family), tmds_ddr for the GTPs
  - cartridges: the descriptor of the application's CART_TYPE where the
    application writes none (pynq_cart_desc: Gideon's application)
  - sound: drive A's samples as the mixer source Drive 1 (pynq_drive_audio) in
    place of the SID sockets' audio, which this board does not have
  - the debug port: pynq_dbg (from the ARM side) in place of jtag_dbg, which can
    also reach the C64's ROM block
  - gone: clock synthesizers, flash clock pin, ICAP, USB PHY, both keyboards
"""
import sys

src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()


def cut(start, end, new, incl_end=True):
    """Replace from the one occurrence of start up to (and with) the next end."""
    global s
    assert s.count(start) == 1, (s.count(start), start)
    a = s.index(start)
    b = s.index(end, a)
    if incl_end:
        b += len(end)
    s = s[:a] + new + s[b:]


def sub(old, new):
    global s
    assert s.count(old) == 1, (s.count(old), old)
    s = s.replace(old, new)


# ---- ports, and the pins this board does not have ---------------------------------
cut("module top #(", '`include "hdmi_modes.vh"', '''module pynq_top (
    inout  wire [14:0] DDR_addr,
    inout  wire [2:0]  DDR_ba,
    inout  wire        DDR_cas_n,
    inout  wire        DDR_ck_n,
    inout  wire        DDR_ck_p,
    inout  wire        DDR_cke,
    inout  wire        DDR_cs_n,
    inout  wire [3:0]  DDR_dm,
    inout  wire [31:0] DDR_dq,
    inout  wire [3:0]  DDR_dqs_n,
    inout  wire [3:0]  DDR_dqs_p,
    inout  wire        DDR_odt,
    inout  wire        DDR_ras_n,
    inout  wire        DDR_reset_n,
    inout  wire        DDR_we_n,
    inout  wire        FIXED_IO_ddr_vrn,
    inout  wire        FIXED_IO_ddr_vrp,
    inout  wire [53:0] FIXED_IO_mio,
    inout  wire        FIXED_IO_ps_clk,
    inout  wire        FIXED_IO_ps_porb,
    inout  wire        FIXED_IO_ps_srstb,

    input  wire        clk125,
    output wire [2:0]  hdmi_d_p, hdmi_d_n,
    output wire        hdmi_clk_p, hdmi_clk_n,
    input  wire        hdmi_hpd,
    input  wire [3:0]  btn,                 // BTN0 = C64 reset, BTN1 and BTN2 = menu
    output wire [3:0]  led,
    output wire        uart_txd,            // the application's console, 115200 8N1
    input  wire        uart_rxd,
    output wire        WIFI_TXD, WIFI_RTS,  // the ESP32 WiFi module's UART (PMODB)
    input  wire        WIFI_RXD, WIFI_CTS,
    inout  wire        WIFI_EN, WIFI_IO0,   // the module's reset and boot pins, pulled low or released
    inout  wire [7:0]  kb_col,              // an original C64 keyboard on the Arduino header (c64_matrix_kbd.v, pins.xdc)
    input  wire [7:0]  kb_row,
    input  wire        kb_restore_n
);
    localparam [1:0] FPGA_TYPE = 2'd2;      // the application takes the C64 Ultimate's flash layout from it
`include "hdmi_modes.vh"
    // ---- pins of the C64 Ultimate that this board does not have --------------------
    // inputs at their idle level, outputs left open
    wire        HDMI_HPD = hdmi_hpd;
    wire signed [12:0] drive_audio;        // drive A's sound (ultimate_sys, cpu_clk)
    wire [15:0] drv_gains;                  // U64_AUDIO_MIXER bytes 0x0C, 0x0D: Drive 1 right, left
    wire        UART_RXD = uart_rxd;
    wire        UART_TXD;
    assign      uart_txd = UART_TXD;
    wire [2:0]  UI_BUTTON = ~{btn[0], btn[1], btn[2]};
    wire [7:0]  SLOT_DATA = 8'hFF;
    wire        SLOT_GAMEn = 1'b1, SLOT_EXROMn = 1'b1, SLOT_DMAn = 1'b1, SLOT_IRQn = 1'b1, SLOT_NMIn = 1'b1;
    wire        SLOT_RST_I = 1'b0;
    wire        SLOT_ADDRDIR, SLOT_ADDROEn, SLOT_DATADIR, SLOT_DATAOEn, SLOT_ROMLn, SLOT_ROMHn, SLOT_IO1n, SLOT_IO2n;
    wire        SLOT_PHI2, SLOT_DOTCLK, SLOT_BA, SLOT_RST_O, SLOT_SID1n, SLOT_SID2n, SLOT_SID_ADDR;
    wire [4:0]  KBJOY_1_JOY, KBJOY_2_JOY;   // from the ARM side (pynq_mgmt, below)
    wire        KBJOY_RESTORE;
    wire        KBJOY_INT = 1'b1;
    wire [3:0]  PADDLE_CMP = 4'd0;
    wire        BLING_KEYB = 1'b1;
    wire        BLING_LED;
    wire        AUDIO_SDO = 1'b0;
    wire        AUDIO_BCLK, AUDIO_LRCLK, AUDIO_SDI, SPEAKER_DATA;
    wire        RMII_CRS_DV = 1'b0;
    wire        RMII_TX_EN, MDIO_CLK, ETH_LED_YELn;
    wire [1:0]  RMII_RX_DATA = 2'b00;
    wire [1:0]  RMII_TX_DATA;
    wire        SD_SSn, SD_CLK, SD_MOSI;
    wire        SD_MISO = 1'b1, SD_CARDDETn = 1'b1;
    wire        FLASH_CSn, FLASH_MOSI;
    wire        FLASH_MISO = 1'b1;
    wire        ULPI_RESET = 1'b0, HUB_RESETn = 1'b0;
    wire        IEC_ATN_I = 1'b0, IEC_CLOCK_I = 1'b0, IEC_DATA_I = 1'b0, IEC_RESET_I = 1'b0;
    wire        IEC_ATN_O, IEC_CLOCK_O, IEC_DATA_O, IEC_RESET_O, IEC_SRQ_O;
    wire        HDMI_DDC_EN, LED_BOARDn, LED_CASE1n, LED_CASE2n, LED_CASE3n, LED_DATA, LED_CLOCK;
    wire [9:2]  AVID_R, AVID_G, AVID_B;
    wire        AVID_SYNCn, AVID_FB;
    // the ARM side (pynq_mgmt at the end of this file)
    wire        ps_rst_n, cpu_hold, dbg_rom_sel;
    wire [63:0] mgmt_keys;
    wire [10:0] mgmt_joy;
    assign KBJOY_1_JOY   = ~mgmt_joy[4:0];
    assign KBJOY_2_JOY   = ~mgmt_joy[9:5];
    wire [63:0] mx_keys;
    wire        mx_restore;
    assign KBJOY_RESTORE = ~(mgmt_joy[10] | mx_restore);
''')

# the expansion port's pads
cut("    assign SLOT_ADDR[11:0]  = slot_a[11:0];", "    assign SLOT_DATA        = slot_d_t ? 8'bzzzzzzzz : slot_d_o;\n", "")
sub("    assign SLOT_PWR      = 1'b1;\n", "")
cut("    // Gideon's design holds both high (JTAG SAMPLE, 2026-09-30); without them",
    "    assign SDRAM_A13    = 1'b0;             // 1 Gbit part: A13 unused\n", "")

# ---- clocks -----------------------------------------------------------------------
cut("    // ---- 50 MHz and power-on reset", "    always @(posedge clk50) if (!por[15]) por <= por + 1;\n",
    '''    // ---- 125 MHz -> 50 MHz, 100 MHz (the RISC-V and the AXI ports), audio MCLK ----
    wire clk125_ibuf, clk50, clk50_mmcm, fb0, main_locked;
    wire mclk_mmcm, mclk, cpu_mmcm, cpu_clk;
    IBUF  ib125 (.I(clk125), .O(clk125_ibuf));
    MMCME2_BASE #(
        .CLKIN1_PERIOD(8.0), .DIVCLK_DIVIDE(1), .CLKFBOUT_MULT_F(8.0),      // VCO 1000 MHz
        .CLKOUT0_DIVIDE_F(81.375),                                        // 12.2887 MHz
        .CLKOUT1_DIVIDE(20),                                              // 50 MHz
        .CLKOUT2_DIVIDE(10)                                               // 100 MHz
    ) mmcm_main (
        .CLKIN1(clk125_ibuf), .CLKFBIN(fb0), .CLKFBOUT(fb0), .CLKOUT0(mclk_mmcm),
        .LOCKED(main_locked), .RST(1'b0), .PWRDWN(1'b0),
        .CLKOUT0B(), .CLKOUT1(clk50_mmcm), .CLKOUT1B(), .CLKOUT2(cpu_mmcm), .CLKOUT2B(), .CLKOUT3(),
        .CLKOUT3B(), .CLKOUT4(), .CLKOUT5(), .CLKOUT6(), .CLKFBOUTB()
    );
    BUFG  bg50 (.I(clk50_mmcm), .O(clk50));
    BUFG  bgmclk (.I(mclk_mmcm), .O(mclk));
    BUFG  bgcpu (.I(cpu_mmcm), .O(cpu_clk));
    wire  clk50_ibuf = clk50;
    wire  clk200_locked = main_locked;
    reg [15:0] por = 0;
    wire por_rst = ~por[15];
    always @(posedge clk50 or negedge main_locked)
        if (!main_locked) por <= 0;
        else if (!por[15]) por <= por + 1;
''')
# the two clock forwards to the synthesizers
cut("    ODDR #(.DDR_CLK_EDGE(\"SAME_EDGE\")) fwd_hdmi (.Q(HDMI_CLK_SYNTH)",
    "        .D1(1'b1), .D2(1'b0), .R(1'b0), .S(1'b0));\n", "")
cut("    ODDR #(.DDR_CLK_EDGE(\"SAME_EDGE\")) fwd_c64 (.Q(CLOCK_C64_SYNTH)",
    "        .D1(1'b1), .D2(1'b0), .R(1'b0), .S(1'b0));\n", "")
# the DDR2 controller's MMCM
cut("    // ---- DDR2 ------------------------------------------------------------------\n",
    "    rst_sync rs_mclk (.clk(mclk), .arst(~clk200_locked), .rst(mclk_rst));\n",
    '''    // ---- memory -----------------------------------------------------------------
    rst_sync rs_mclk (.clk(mclk), .arst(~clk200_locked), .rst(mclk_rst));
''')

# ---- memory: the PS DDR in place of the DDR2 controller ----------------------------
cut("    ddr2_ctrl ddr (", "        .cal_done(), .cal_ok(), .cal_res(ddr_cal)\n    );\n",
    '''    assign ui_clk  = cpu_clk;
    assign ddr_cal = 64'd0;
    (* ASYNC_REG = "TRUE" *) reg [2:0] ui_rst_s = 3'b111;
    always @(posedge cpu_clk) ui_rst_s <= {ui_rst_s[1:0], ~ps_rst_n};
    assign ui_rst    = ui_rst_s[2];
    assign ddr_calib = ~ui_rst_s[2];
    wire [31:0] ram_base;
    wire        mem_err;
    wire [31:0] axil_awaddr, axil_wdata, axil_araddr, axil_rdata;
    wire [2:0]  axil_awprot, axil_arprot;
    wire [3:0]  axil_wstrb;
    wire [1:0]  axil_bresp, axil_rresp;
    wire        axil_awvalid, axil_awready, axil_wvalid, axil_wready, axil_bvalid, axil_bready;
    wire        axil_arvalid, axil_arready, axil_rvalid, axil_rready;
    wire [5:0]  hp_awid, hp_wid, hp_bid, hp_arid, hp_rid;
    wire [31:0] hp_awaddr, hp_araddr;
    wire [3:0]  hp_awlen, hp_arlen, hp_awcache, hp_arcache, hp_awqos, hp_arqos;
    wire [2:0]  hp_awsize, hp_arsize, hp_awprot, hp_arprot;
    wire [1:0]  hp_awburst, hp_arburst, hp_awlock, hp_arlock, hp_bresp, hp_rresp;
    wire        hp_awvalid, hp_awready, hp_wlast, hp_wvalid, hp_wready, hp_bvalid, hp_bready;
    wire        hp_arvalid, hp_arready, hp_rlast, hp_rvalid, hp_rready;
    wire [63:0] hp_wdata, hp_rdata;
    wire [7:0]  hp_wstrb;
    ps_wrapper ps (
        .DDR_addr(DDR_addr), .DDR_ba(DDR_ba), .DDR_cas_n(DDR_cas_n), .DDR_ck_n(DDR_ck_n),
        .DDR_ck_p(DDR_ck_p), .DDR_cke(DDR_cke), .DDR_cs_n(DDR_cs_n), .DDR_dm(DDR_dm),
        .DDR_dq(DDR_dq), .DDR_dqs_n(DDR_dqs_n), .DDR_dqs_p(DDR_dqs_p), .DDR_odt(DDR_odt),
        .DDR_ras_n(DDR_ras_n), .DDR_reset_n(DDR_reset_n), .DDR_we_n(DDR_we_n),
        .FIXED_IO_ddr_vrn(FIXED_IO_ddr_vrn), .FIXED_IO_ddr_vrp(FIXED_IO_ddr_vrp),
        .FIXED_IO_mio(FIXED_IO_mio), .FIXED_IO_ps_clk(FIXED_IO_ps_clk),
        .FIXED_IO_ps_porb(FIXED_IO_ps_porb), .FIXED_IO_ps_srstb(FIXED_IO_ps_srstb),
        .M_AXIL_awaddr(axil_awaddr), .M_AXIL_awprot(axil_awprot),
        .M_AXIL_awvalid(axil_awvalid), .M_AXIL_awready(axil_awready),
        .M_AXIL_wdata(axil_wdata), .M_AXIL_wstrb(axil_wstrb),
        .M_AXIL_wvalid(axil_wvalid), .M_AXIL_wready(axil_wready),
        .M_AXIL_bresp(axil_bresp), .M_AXIL_bvalid(axil_bvalid), .M_AXIL_bready(axil_bready),
        .M_AXIL_araddr(axil_araddr), .M_AXIL_arprot(axil_arprot),
        .M_AXIL_arvalid(axil_arvalid), .M_AXIL_arready(axil_arready),
        .M_AXIL_rdata(axil_rdata), .M_AXIL_rresp(axil_rresp),
        .M_AXIL_rvalid(axil_rvalid), .M_AXIL_rready(axil_rready),
        .S_HP0_awid(hp_awid), .S_HP0_awaddr(hp_awaddr), .S_HP0_awlen(hp_awlen),
        .S_HP0_awsize(hp_awsize), .S_HP0_awburst(hp_awburst), .S_HP0_awlock(hp_awlock),
        .S_HP0_awcache(hp_awcache), .S_HP0_awprot(hp_awprot), .S_HP0_awqos(hp_awqos),
        .S_HP0_awvalid(hp_awvalid), .S_HP0_awready(hp_awready),
        .S_HP0_wid(hp_wid), .S_HP0_wdata(hp_wdata), .S_HP0_wstrb(hp_wstrb),
        .S_HP0_wlast(hp_wlast), .S_HP0_wvalid(hp_wvalid), .S_HP0_wready(hp_wready),
        .S_HP0_bid(hp_bid), .S_HP0_bresp(hp_bresp), .S_HP0_bvalid(hp_bvalid), .S_HP0_bready(hp_bready),
        .S_HP0_arid(hp_arid), .S_HP0_araddr(hp_araddr), .S_HP0_arlen(hp_arlen),
        .S_HP0_arsize(hp_arsize), .S_HP0_arburst(hp_arburst), .S_HP0_arlock(hp_arlock),
        .S_HP0_arcache(hp_arcache), .S_HP0_arprot(hp_arprot), .S_HP0_arqos(hp_arqos),
        .S_HP0_arvalid(hp_arvalid), .S_HP0_arready(hp_arready),
        .S_HP0_rid(hp_rid), .S_HP0_rdata(hp_rdata), .S_HP0_rresp(hp_rresp),
        .S_HP0_rlast(hp_rlast), .S_HP0_rvalid(hp_rvalid), .S_HP0_rready(hp_rready),
        .aclk(cpu_clk), .rst_n(ps_rst_n)
    );
    ui2axi mem (
        .clk(cpu_clk), .rst(ui_rst), .base(ram_base), .err(mem_err),
        .app_addr(app_addr), .app_cmd(app_cmd), .app_en(app_en), .app_rdy(app_rdy),
        .app_wdf_data(app_wdf_data), .app_wdf_mask(app_wdf_mask), .app_wdf_wren(app_wdf_wren),
        .app_wdf_rdy(app_wdf_rdy), .app_rd_data(app_rd_data), .app_rd_data_valid(app_rd_data_valid),
        .axi_awid(hp_awid), .axi_awaddr(hp_awaddr), .axi_awlen(hp_awlen), .axi_awsize(hp_awsize),
        .axi_awburst(hp_awburst), .axi_awlock(hp_awlock), .axi_awcache(hp_awcache),
        .axi_awprot(hp_awprot), .axi_awqos(hp_awqos), .axi_awvalid(hp_awvalid), .axi_awready(hp_awready),
        .axi_wid(hp_wid), .axi_wdata(hp_wdata), .axi_wstrb(hp_wstrb), .axi_wlast(hp_wlast),
        .axi_wvalid(hp_wvalid), .axi_wready(hp_wready),
        .axi_bid(hp_bid), .axi_bresp(hp_bresp), .axi_bvalid(hp_bvalid), .axi_bready(hp_bready),
        .axi_arid(hp_arid), .axi_araddr(hp_araddr), .axi_arlen(hp_arlen), .axi_arsize(hp_arsize),
        .axi_arburst(hp_arburst), .axi_arlock(hp_arlock), .axi_arcache(hp_arcache),
        .axi_arprot(hp_arprot), .axi_arqos(hp_arqos), .axi_arvalid(hp_arvalid), .axi_arready(hp_arready),
        .axi_rid(hp_rid), .axi_rdata(hp_rdata), .axi_rresp(hp_rresp), .axi_rlast(hp_rlast),
        .axi_rvalid(hp_rvalid), .axi_rready(hp_rready)
    );
''')

# the RISC-V also waits for the PS and for the ARM side's release
sub("rst_sync rs_cpu (.clk(cpu_clk), .arst(~clk200_locked | machine_ctl[2]), .rst(cpu_rst));",
    "rst_sync rs_cpu (.clk(cpu_clk), .arst(~clk200_locked | machine_ctl[2] | cpu_hold | ~ps_rst_n), .rst(cpu_rst));")

# ---- flash clock pin, USB PHY, ICAP ---------------------------------------------------
cut("    STARTUPE2 #(.PROG_USR(\"FALSE\")) startup (",
    "        .USRCCLKO(flash_sck), .USRCCLKTS(1'b0), .USRDONEO(1'b1), .USRDONETS(1'b1));\n", "")
cut("    usb_phy usb (", "        .ctl(usb_ctl), .khz(usb_khz), .dir_edges(usb_dir_edges)\n    );\n",
    '''    // no USB PHY: the host's PHY side idles in the 50 MHz clock
    assign ulpi_clk = clk50;
    assign ulpi_nxt = 1'b0;
    assign ulpi_dir = 1'b0;
    assign ulpi_data_i = 8'd0;
    assign usb_khz = 32'd0;
    assign usb_dir_edges = 16'd0;
''')
sub("    ICAPE2 #(.ICAP_WIDTH(\"X32\")) icap_i0 (.CLK(cpu_clk), .CSIB(~icap_we), .RDWRB(1'b0), .I(icap_i), .O());\n", "")
# capability word: no USB (bit 23)
sub("28'h5E40202", "28'h5640202")

# ---- Ethernet: frames and the PHY's link bit through the ARM side (pynq_eth.v) ------------
sub("    IOBUF b_mdio (.IO(MDIO_DATA), .I(1'b0), .T(mdio_ovr[31] ? mdio_ovr[1] : mdio_out), .O(mdio_in));\n", "")
cut("    rmii_transceiver rmii (", "        .ten_meg_mode(1'b0)\n    );\n",
    '''    wire        ex_wr, ex_rd;
    wire [2:0]  ex_waddr, ex_raddr;
    wire [31:0] ex_wdata, ex_rdata;
    pynq_eth eth (
        .clk(cpu_clk), .rst_n(ps_rst_n),
        .x_wr(ex_wr), .x_waddr(ex_waddr), .x_wdata(ex_wdata), .x_rd(ex_rd), .x_raddr(ex_raddr), .x_rdata(ex_rdata),
        .clk50(clk50), .eth_rst(eth_rst),
        .tx_data(x_data), .tx_eof(x_eof), .tx_valid(x_valid), .tx_ready(x_ready),
        .rx_data(erx_data), .rx_sof(erx_sof), .rx_eof(erx_eof), .rx_valid(erx_valid),
        .mdc(app_mdc), .mdio_o(mdio_out), .mdio_i(mdio_in)
    );
''')
cut("    cdce_mode i2c (.clk(clk50)", ".sda_low(sda_low), .done(i2c_done), .mode(vm_mode));\n",
    '''    assign scl_low  = 1'b0;
    assign sda_low  = 1'b0;
    // no synthesizer: the pixel clock's MMCM (mmcm_pix, HDMI section) is set for the row's family in its place
    wire        pix_drst, pix_den, pix_dwe, pix_drdy;
    wire  [6:0] pix_daddr;
    wire [15:0] pix_di, pix_do;
    pynq_pix_drp pdrp (
        .clk(clk50), .rst(por_rst | ~clocks_ok | vm_rst), .v60(vm_mode >= 4'd6),
        .mmcm_rst(pix_drst), .daddr(pix_daddr), .di(pix_di), .dout(pix_do), .den(pix_den), .dwe(pix_dwe),
        .drdy(pix_drdy), .done(i2c_done)
    );
''')
cut("    IOBUF b_scl18 (", "    IOBUF b_sda33 (.IO(I2C33_SDA), .I(1'b0), .T(~sda_lo[2]), .O(sda33_in));\n",
    '''    // open-drain lines with pull-ups and no other device: low only while we pull
    assign {scl33_in, sclhd_in, scl18_in} = ~scl_lo;
    assign {sda33_in, sdahd_in, sda18_in} = ~sda_lo;
''')
# the keyboard on the I2C expander: the matrix comes from the ARM side and from an original keyboard on the pins
cut("    c64u_keyboard kb (.clk(clk50)", ".pause(kb_pause | mc_kb_pause), .parked(kb_parked));\n",
    '''    c64_matrix_kbd mx (.clk(clk50), .rst(1'b0), .col(kb_col), .row(kb_row), .restore_n(kb_restore_n),
                       .keys(mx_keys), .restore(mx_restore));
    assign kb_keys    = mgmt_keys | mx_keys;
    assign kb_status  = 16'd0;
    assign kb_scl_low = 1'b0;
    assign kb_sda_low = 1'b0;
    assign kb_parked  = 1'b1;
''')
# the WiFi module's control lines (make_sys.py brings them out of ultimate_sys). The U64-II application's modes
# (software/io/wifi/esp32.h, U64 == 2): bit 4 asks for the download mode, bit 5 holds the module off.
sub("        .wifi_txd(WIFI_TXD), .wifi_rxd(WIFI_RXD), .wifi_rts(WIFI_RTS), .wifi_cts(WIFI_CTS),\n",
    "        .wifi_txd(WIFI_TXD), .wifi_rxd(WIFI_RXD), .wifi_rts(WIFI_RTS), .wifi_cts(WIFI_CTS),\n"
    "        .wifi_boot(wifi_boot), .wifi_enable(wifi_off),\n"
    "        .xflash_read(fl_read), .xflash_write(fl_write), .xflash_addr(fl_addr), .xflash_wdata(fl_wdata),\n"
    "        .xflash_rdata(fl_rdata), .xflash_ack(fl_ack),\n")
sub("    wire [63:0] mx_keys;\n",
    "    wire        wifi_boot, wifi_off;\n"
    "    wire        fl_read, fl_write, fl_ack;   // the application's flash window, answered by the ARM side\n"
    "    wire [3:0]  fl_addr;\n"
    "    wire [7:0]  fl_wdata, fl_rdata;\n"
    "    assign WIFI_EN  = wifi_off  ? 1'b0 : 1'bz;\n"
    "    assign WIFI_IO0 = wifi_boot ? 1'b0 : 1'bz;\n"
    "    wire [63:0] mx_keys;\n")
sub("    OBUFT b_pdis (.O(PADDLE_DIS), .I(pdis_o), .T(~pdis_en));\n", "")
sub("    OBUFT b_padj (.O(PADDLE_ADJ), .I(padj_o), .T(~padj_en));\n", "")

# ---- the debug port ---------------------------------------------------------------------
cut("`ifdef NO_JTAG_DBG", "`endif\n",
    '''    wire        dbg_cmd_tgl, dbg_done_tgl;
    wire [1:0]  dbg_cmd_op;
    wire [23:0] dbg_cmd_addr;
    wire [31:0] dbg_cmd_wdata, dbg_result;
    wire        dbg_cmd_rom;
    pynq_dbg dbg (
        .clk(sys_clk), .cmd_tgl(dbg_cmd_tgl), .cmd_op(dbg_cmd_op), .cmd_addr(dbg_cmd_addr),
        .cmd_wdata(dbg_cmd_wdata), .cmd_rom(dbg_cmd_rom), .done_tgl(dbg_done_tgl), .result(dbg_result),
        .addr(dbg_addr), .wdata(dbg_wdata), .rom(dbg_rom_sel), .re(dbg_re), .we(dbg_we),
        .rdata(dbg_is_ddr ? jtag_ddr_rdata : dbg_is_reg ? dbg_reg :
               dbg_is_con ? con_rdata : dbg_is_edge ? bk_rdata : dbg_is_trx ? trx_j_rdata :
               dbg_is_ram ? {24'd0, ram_rdata} : 32'd0),
        .rvalid(dbg_rvalid_fast || (dbg_is_ddr && jtag_ddr_done) || (dbg_is_trx && trx_j_rvalid))
    );
''')
sub("    wire        port_rom   = win_port_use ? win_port_rom : tx_go && tx_rom;",
    "    wire        port_rom   = win_port_use ? win_port_rom : tx_go ? tx_rom : (!ap_gnt && (dbg_re || dbg_we) && dbg_rom_sel);")

# ---- the A/V port's and the codec's clock forwards --------------------------------------
cut("    // the DAC's clock: the inverted sys_clk", "        .D1(1'b0), .D2(1'b1), .R(1'b0), .S(1'b0));\n", "")
cut("    ODDR #(.DDR_CLK_EDGE(\"SAME_EDGE\")) fwd_mclk (.Q(AUDIO_MCLK)",
    "        .D1(1'b1), .D2(1'b0), .R(1'b0), .S(1'b0));\n", "")

# ---- HDMI ---------------------------------------------------------------------------------
cut("    wire        usrclk, gt_ready;\n", "    BUFG bg_pfb (.I(pfb), .O(pfb_bufg));            // feedback through a BUFG: in phase with usrclk\n",
    '''    // PYNQ-Z2: the rows with five TMDS clocks a pixel (gear 5), one per family: 576p50 and 640x480 at 60 Hz. The TMDS
    // clock x 5 is 125/104 (mmcm_ref) times 25/7 or 16/5 (here) of the C64's clock, so the HDMI frame is exactly the
    // VIC's frame, as the C64 Ultimate's synthesizer makes it. The values below are the 50 Hz ones (the faster
    // clock, which the timing is checked for); pynq_pix_drp writes the family's before the MMCM leaves its reset.
    wire        gt_ready = ref_locked & i2c_done;
    wire        pfb, pix_mmcm, pix_locked;
    MMCME2_ADV #(
        .CLKIN1_PERIOD(26.390), .DIVCLK_DIVIDE(1), .CLKFBOUT_MULT_F(25.0),  // VCO 947.3 MHz (60 Hz: x 16, 630 MHz)
        .CLKOUT0_DIVIDE_F(7.0)                                             // 135.337 MHz (60 Hz: / 5, 125.9 MHz)
    ) mmcm_pix (
        .CLKIN1(ref_clk), .CLKIN2(1'b0), .CLKINSEL(1'b1), .CLKFBIN(pfb), .CLKFBOUT(pfb), .CLKOUT0(pix_mmcm),
        .LOCKED(pix_locked), .RST(~ref_locked | pix_drst), .PWRDWN(1'b0),
        .CLKOUT0B(), .CLKOUT1(), .CLKOUT1B(), .CLKOUT2(), .CLKOUT2B(), .CLKOUT3(),
        .CLKOUT3B(), .CLKOUT4(), .CLKOUT5(), .CLKOUT6(), .CLKFBOUTB(),
        .DCLK(clk50), .DADDR(pix_daddr), .DI(pix_di), .DO(pix_do), .DEN(pix_den), .DWE(pix_dwe), .DRDY(pix_drdy),
        .PSCLK(1'b0), .PSEN(1'b0), .PSINCDEC(1'b0), .PSDONE(),
        .CLKINSTOPPED(), .CLKFBSTOPPED()
    );
''')
sub("        .clk(pix_clk), .rst(pix_rst), .mode(mode_pix), .align(align), .valid(), .aligned(),",
    "        .clk(pix_clk), .rst(pix_rst), .mode(mode_pix >= 4'd6 ? 4'd6 : 4'd0), .align(align), .valid(), .aligned(),")

# ---- cartridges: a descriptor for an application that writes none -------------------------
sub("    (* ASYNC_REG = \"TRUE\" *) reg [7:0] cart_type_s1 = 8'h00, cart_type_s2 = 8'h00;\n",
    '''    (* ASYNC_REG = "TRUE" *) reg [7:0] cart_type_s1 = 8'h00, cart_type_s2 = 8'h00;
    wire [343:0] cart_desc_eff;
    pynq_cart_desc cdesc (.cart_type(cart_type_s2), .app_desc(cart_desc), .desc(cart_desc_eff));
''')
sub(".cart_fl_mask(cart_fl_mask), .cart_fl_id(cart_fl_id), .cart_desc(cart_desc), .cart_evt_tgl(cart_evt_tgl),",
    ".cart_fl_mask(cart_fl_mask), .cart_fl_id(cart_fl_id), .cart_desc(cart_desc_eff), .cart_evt_tgl(cart_evt_tgl),")

# ---- sound: drive A as the mixer source Drive 1, where the sockets' audio was ---------------
sub(".drive_leds_n(drive_leds_n), .drive_audio(),", ".drive_leds_n(drive_leds_n), .drive_audio(drive_audio),")
sub("        .sid_gains(sid_gains), .sid_gains2(sid_gains2), .smp_en(smp_en),",
    "        .sid_gains(sid_gains), .sid_gains2(sid_gains2), .smp_en(smp_en), .drv_gains(drv_gains),")
cut("    sock_audio sockaud (", "        .out_l(sk_l), .out_r(sk_r)\n    );\n",
    '''    pynq_drive_audio drvaud (
        .mclk(mclk), .frame_en(audio_sample_en), .sample(drive_audio), .gains(drv_gains),
        .out_l(sk_l), .out_r(sk_r)
    );
''')
cut("    // the TMDS bit repeater (gear) and the GTPs", "        .txn({HDMI_CLK_N, HDMI_DATA_N[0], HDMI_DATA_N[1], HDMI_DATA_N[2]})\n    );\n",
    '''    tmds_ddr tmds (
        .clk(pix_clk), .rst(pix_rst), .ce(pce), .sym0(tmds_0), .sym1(tmds_1), .sym2(tmds_2),
        .d_p(hdmi_d_p), .d_n(hdmi_d_n), .clk_p(hdmi_clk_p), .clk_n(hdmi_clk_n)
    );
''')

# ---- the ARM side, LEDs ------------------------------------------------------------------
sub("    ui_buttons ubtn (.clk(cpu_clk), .tick_1ms(ult_t1k), .pin_n(UI_BUTTON), .btn(ui_btn));\nendmodule\n",
    '''    ui_buttons ubtn (.clk(cpu_clk), .tick_1ms(ult_t1k), .pin_n(UI_BUTTON), .btn(ui_btn));

    // ---- the ARM side (M_AXI_GP0) ---------------------------------------------------------
    pynq_mgmt mgmt (
        .clk(cpu_clk), .rst_n(ps_rst_n),
        .s_awaddr(axil_awaddr[11:0]), .s_awvalid(axil_awvalid), .s_awready(axil_awready),
        .s_wdata(axil_wdata), .s_wvalid(axil_wvalid), .s_wready(axil_wready),
        .s_bresp(axil_bresp), .s_bvalid(axil_bvalid), .s_bready(axil_bready),
        .s_araddr(axil_araddr[11:0]), .s_arvalid(axil_arvalid), .s_arready(axil_arready),
        .s_rdata(axil_rdata), .s_rresp(axil_rresp), .s_rvalid(axil_rvalid), .s_rready(axil_rready),
        .cpu_hold(cpu_hold), .ram_base(ram_base), .mem_err(mem_err), .cpu_in_reset(cpu_rst),
        .con_valid(con_valid), .con_data(con_data), .rv_tap(rv_tap),
        .mem_rd_ev(app_en & app_rdy & (app_cmd == 3'b001)),
        .mem_wr_ev(app_en & app_rdy & (app_cmd == 3'b000)),
        .dbg_tgl(dbg_cmd_tgl), .dbg_op(dbg_cmd_op), .dbg_addr(dbg_cmd_addr), .dbg_wdata(dbg_cmd_wdata),
        .dbg_rom(dbg_cmd_rom), .dbg_done_tgl(dbg_done_tgl), .dbg_result(dbg_result),
        .fl_read(fl_read), .fl_write(fl_write), .fl_addr(fl_addr), .fl_wdata(fl_wdata),
        .fl_rdata(fl_rdata), .fl_ack(fl_ack),
        .x_wr(ex_wr), .x_waddr(ex_waddr), .x_wdata(ex_wdata), .x_rd(ex_rd), .x_raddr(ex_raddr), .x_rdata(ex_rdata),
        .keys(mgmt_keys), .joy(mgmt_joy)
    );
    // LD0 the HDMI picture is locked to the VIC, LD1 the RISC-V runs, LD2 drive A's LED, LD3 memory port error
    assign led = {mem_err, cled_s2[2], ~cpu_rst, video_locked_s & pix_locked};
endmodule
''')

open(dst, "w").write(s)
print(f"{dst}: {len(s.splitlines())} lines")
