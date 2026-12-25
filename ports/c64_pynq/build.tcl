# SPDX-License-Identifier: GPL-3.0-or-later
# Builds TRX64 Ultimate for the PYNQ-Z2 (top pynq_top).
#
#   vivado -mode batch -nojournal -nolog -source ports/c64_pynq/build.tcl
#
# Result in ports/c64_pynq/build/: c64_pynq.bit, ps7_init.tcl (for a start
# over JTAG without Linux) and the reports.
#
# The sources and the way they are read are c64_basic's: this script takes the
# two parts of designs/c64_basic/build.tcl that read them (the C64 core, out
# of context and cached; the board glue and Gideon's blocks) from that file, so
# both designs build the same thing. The top level is made from c64_basic's
# top.v by make_top.py.

set here [file dirname [file normalize [info script]]]
set cb   [file normalize [file join $here .. .. designs c64_basic]]
set out  [file join $here build]
set part xc7z020clg400-1
set bdir $out
file mkdir $out
file delete -force [file join $out bd]
if {![info exists ::env(TRX_VIVADO_THREADS)]} { set ::env(TRX_VIVADO_THREADS) 8 }

exec python3 [file join $here make_top.py] [file join $cb top.v] [file join $out pynq_top.v]
exec python3 [file join $here make_sys.py] [file join $cb ultimate_sys.vhd] [file join $out ultimate_sys.vhd]
exec [file join $here .. .. tools gideon_sources.sh]
# the cartridge descriptors per CART_TYPE, for an application that writes none (pynq_cart_desc.v)
exec python3 [file join $here .. .. tools gen_cart_descriptors.py] --verilog [file join $out cart_desc_app.vh]

# text of c64_basic/build.tcl from the one line starting with $from up to the end of the one line containing $to
proc cb_block {txt from to} {
    set a [string first $from $txt]
    set b [string first $to $txt]
    if {$a < 0 || $b < 0} { error "c64_basic/build.tcl: '$from' ... '$to' not found" }
    set e [string first "\n" $txt $b]
    return [string range $txt $a $e]
}
set fh [open [file join $cb build.tcl]]
set cbtxt [read $fh]
close $fh

# c64_basic's sources name their memory files relative to its directory
cd $cb

# --- the C64 core, out of context and cached ---
eval [cb_block $cbtxt "set core ../../cores/icepi" "lassign \[trx_ooc c64_core"]

create_project -in_memory -part $part
set_property board_part tul.com.tw:pynq-z2:part0:1.0 [current_project]
set_property target_language Verilog [current_project]

source [file join $here ps_bd.tcl]

# --- board glue and Gideon's blocks, with our top level in place of top.v ---
set glue [cb_block $cbtxt "read_verilog -sv hdmi_gtp.v" "flash_gate.vhd ultimate_sys.vhd \]"]
if {[regsub { top\.v } $glue " [file join $out pynq_top.v] " glue] != 1} { error "top.v not found in c64_basic's file list" }
if {[regsub { ultimate_sys\.vhd \]} $glue " [file join $out ultimate_sys.vhd] \]" glue] != 1} { error "ultimate_sys.vhd not found in c64_basic's file list" }
eval $glue
read_verilog [list [file join $here ui2axi.v] [file join $here pynq_mgmt.v] [file join $here pynq_dbg.v] \
    [file join $here tmds_ddr.v] [file join $here c64_matrix_kbd.v] [file join $here pynq_eth.v] \
    [file join $here pynq_cart_desc.v] [file join $here pynq_pix_drp.v] [file join $here pynq_drive_audio.v]]
read_xdc [file join $here pins.xdc]

synth_design -top pynq_top -part $part -include_dirs [list $out]
read_checkpoint -cell c64 $core_dcp
report_utilization -file $out/utilization_synth.rpt
opt_design
# T29 (c64_basic/build.tcl): the paths through cpu_rdy to clk2x registers have two clk2x periods
set rdy_nets [get_nets -quiet -hier -filter {NAME =~ c64/c64/cpu_rdy}]
if {[llength $rdy_nets] == 1} {
  set sid2x_c [get_clocks -of_objects [get_pins mmcm_sys/CLKOUT1]]
  set_multicycle_path 2 -setup -end -through $rdy_nets -to $sid2x_c
  set_multicycle_path 1 -hold  -end -through $rdy_nets -to $sid2x_c
} else {
  puts "=== WARNING cpu_rdy net not found ([llength $rdy_nets]), no multicycle path"
}
place_design
phys_opt_design
route_design
phys_opt_design
write_checkpoint -force $out/routed.dcp
write_bitstream -force $out/c64_pynq.bit
report_utilization -file $out/utilization.rpt
report_utilization -hierarchical -hierarchical_depth 3 -file $out/utilization_hier.rpt
report_timing_summary -max_paths 10 -file $out/timing.rpt
report_clocks -file $out/clocks.rpt

set init [split [string trim [exec find [file join $out bd] -name ps7_init.tcl]] \n]
if {[llength $init]} { file copy -force [lindex $init 0] [file join $out ps7_init.tcl] } \
else { puts "WARNING: ps7_init.tcl not found" }
set p [get_timing_paths -setup -max_paths 1]
puts "=== WNS [get_property SLACK $p] ns"
puts "=== DONE [file join $out c64_pynq.bit]"
