# SPDX-License-Identifier: GPL-3.0-or-later
# Starts the board over JTAG the way the boot loader does from the flash:
# bitstream, PS initialisation, the Ultimate application into the RISC-V's
# memory, then the ARM program (arm/), which starts the RISC-V. The program's
# output and the application's console are on the PS UART (the board's USB
# serial port, 115200 baud).
#   xsdb ports/c64_pynq/scripts/arm.tcl <ultimate.bin> [build dir]
set here  [file dirname [file normalize [info script]]]
set app   [lindex $argv 0]
set build [expr {[llength $argv] > 1 ? [lindex $argv 1] : [file join $here .. build]}]
if {$app eq ""} { error "usage: arm.tcl <ultimate.bin> \[build dir\]" }

connect
targets -set -nocase -filter {name =~ "APU*"}
rst -system
# With the boot jumper on QSPI the board starts from its flash at once: stop that before anything else.
targets -set -nocase -filter {name =~ "*Cortex-A9*#0"}
catch {stop}
targets -set -nocase -filter {name =~ "APU*"}
after 1500
targets -set -nocase -filter {name =~ "xc7z020*"}
fpga -file [file join $build c64_pynq.bit]
targets -set -nocase -filter {name =~ "APU*"}
source [file join $build ps7_init.tcl]
ps7_init
ps7_post_config
targets -set -nocase -filter {name =~ "*Cortex-A9*#0"}
catch {stop}
after 200
dow -data $app 0x10030000
dow [file join $build sw c64_pynq.elf]
con
puts "started"
