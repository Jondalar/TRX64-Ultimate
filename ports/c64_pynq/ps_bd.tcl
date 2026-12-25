# SPDX-License-Identifier: GPL-3.0-or-later
# Block design "ps" for the PYNQ-Z2: the Zynq PS with the board preset,
# both AXI ports clocked by the PL (port aclk, 100 MHz: the RISC-V's clock), M_AXI_GP0 through
# a SmartConnect to the external AXI4-Lite port M_AXIL (1 MB at
# 0x43C0_0000, for pynq_mgmt), and S_AXI_HP0 (64-bit AXI3) as the external
# port S_HP0 (for ui2axi). Sourced by build.tcl with an in-memory project
# open and $out set; the block design goes to $out/bd and is synthesized with
# the rest of the design (no checkpoint of its own).

create_bd_design -dir [file join $out bd] ps

create_bd_cell -type ip -vlnv xilinx.com:ip:processing_system7:5.5 ps7
apply_bd_automation -rule xilinx.com:bd_rule:processing_system7 \
    -config {make_external "FIXED_IO, DDR" apply_board_preset "1" Master "Disable" Slave "Disable"} [get_bd_cells ps7]
set_property -dict [list \
    CONFIG.PCW_USE_M_AXI_GP0 1 \
    CONFIG.PCW_USE_S_AXI_HP0 1 \
    CONFIG.PCW_S_AXI_HP0_DATA_WIDTH 64 \
    CONFIG.PCW_EN_CLK0_PORT 1 \
    CONFIG.PCW_EN_RST0_PORT 1 \
] [get_bd_cells ps7]

create_bd_cell -type ip -vlnv xilinx.com:ip:proc_sys_reset:5.0 rst
create_bd_cell -type ip -vlnv xilinx.com:ip:smartconnect:1.0 sc
set_property -dict [list CONFIG.NUM_SI 1 CONFIG.NUM_MI 1] [get_bd_cells sc]

create_bd_port -dir I -type clk -freq_hz 100000000 aclk
set clk [get_bd_ports aclk]
connect_bd_net $clk [get_bd_pins ps7/M_AXI_GP0_ACLK] [get_bd_pins ps7/S_AXI_HP0_ACLK] \
    [get_bd_pins sc/aclk] [get_bd_pins rst/slowest_sync_clk]
connect_bd_net [get_bd_pins ps7/FCLK_RESET0_N] [get_bd_pins rst/ext_reset_in]
connect_bd_net [get_bd_pins rst/peripheral_aresetn] [get_bd_pins sc/aresetn]

connect_bd_intf_net [get_bd_intf_pins ps7/M_AXI_GP0] [get_bd_intf_pins sc/S00_AXI]

create_bd_intf_port -mode Master -vlnv xilinx.com:interface:aximm_rtl:1.0 M_AXIL
set_property -dict [list CONFIG.PROTOCOL AXI4LITE CONFIG.ADDR_WIDTH 32 CONFIG.DATA_WIDTH 32] [get_bd_intf_ports M_AXIL]
connect_bd_intf_net [get_bd_intf_pins sc/M00_AXI] [get_bd_intf_ports M_AXIL]

create_bd_intf_port -mode Slave -vlnv xilinx.com:interface:aximm_rtl:1.0 S_HP0
set_property -dict [list CONFIG.PROTOCOL AXI3 CONFIG.ADDR_WIDTH 32 CONFIG.DATA_WIDTH 64 \
    CONFIG.ID_WIDTH 6 CONFIG.HAS_REGION 0 CONFIG.HAS_QOS 1 CONFIG.HAS_LOCK 1 \
    CONFIG.HAS_CACHE 1 CONFIG.HAS_PROT 1 CONFIG.HAS_BURST 1 \
    CONFIG.MAX_BURST_LENGTH 16 CONFIG.NUM_READ_OUTSTANDING 8 CONFIG.NUM_WRITE_OUTSTANDING 8] [get_bd_intf_ports S_HP0]
connect_bd_intf_net [get_bd_intf_ports S_HP0] [get_bd_intf_pins ps7/S_AXI_HP0]

set_property CONFIG.ASSOCIATED_BUSIF {M_AXIL:S_HP0} [get_bd_ports aclk]
create_bd_port -dir O -type rst rst_n
connect_bd_net [get_bd_pins rst/peripheral_aresetn] [get_bd_ports rst_n]

assign_bd_address -target_address_space /ps7/Data [get_bd_addr_segs M_AXIL/Reg] -offset 0x43C00000 -range 1M
assign_bd_address -target_address_space /S_HP0 [get_bd_addr_segs ps7/S_AXI_HP0/HP0_DDR_LOWOCM]

validate_bd_design
save_bd_design
set bd_file [get_files ps.bd]
set_property synth_checkpoint_mode None $bd_file
generate_target all $bd_file
read_verilog [make_wrapper -files $bd_file -top]
