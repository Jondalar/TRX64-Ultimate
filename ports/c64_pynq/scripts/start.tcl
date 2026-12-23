# SPDX-License-Identifier: GPL-3.0-or-later
# Starts TRX64 Ultimate on the PYNQ-Z2 over JTAG, without Linux on the board:
# resets the PS, loads the bitstream, initialises the PS (clocks, DDR, the
# level shifters to the PL), puts the Ultimate application into the DDR where
# the RISC-V expects it, releases the RISC-V and prints its console.
#
#   xsdb ports/c64_pynq/scripts/start.tcl <ultimate.bin> [seconds] [build dir]
#
# ultimate.bin: the application as a flat binary for address 0x30000
# (1541ultimate target/u64ii/riscv/ultimate/result/ultimate.bin).
# seconds: how long to print the console (default 20; 0 = start only).
# With "-" in place of ultimate.bin nothing is loaded: the console only.

set here  [file dirname [file normalize [info script]]]
set app   [lindex $argv 0]
set secs  [expr {[llength $argv] > 1 ? [lindex $argv 1] : 20}]
set build [expr {[llength $argv] > 2 ? [lindex $argv 2] : [file join $here .. build]}]
set MGMT  0x43C00000
set RAM   0x10000000

proc console {secs} {
    global MGMT
    set end [expr {[clock milliseconds] + int($secs * 1000)}]
    while {[clock milliseconds] < $end} {
        set w [mrd -force -value [expr {$MGMT + 0x10}]]
        if {$w & 0x80000000} {
            puts -nonewline [format %c [expr {$w & 0xFF}]]
        } else {
            flush stdout
            after 20
        }
    }
    flush stdout
    puts ""
}

connect
if {$app ne "-"} {
    targets -set -nocase -filter {name =~ "APU*"}
    rst -system
    after 1500
    targets -set -nocase -filter {name =~ "xc7z020*"}
    fpga -file [file join $build c64_pynq.bit]
    targets -set -nocase -filter {name =~ "APU*"}
    source [file join $build ps7_init.tcl]
    ps7_init
    ps7_post_config
}
targets -set -nocase -filter {name =~ "*Cortex-A9*#0"}
catch {stop}
after 200

set id [mrd -force -value $MGMT]
puts [format "mgmt ID 0x%08X (expected 0x43363450)" $id]
if {$id != 0x43363450} { error "the PL does not answer" }

if {$app ne "-"} {
    mwr -force [expr {$MGMT + 0x04}] 1
    mwr -force [expr {$MGMT + 0x08}] $RAM
    puts "loading $app to [format 0x%08X [expr {$RAM + 0x30000}]]"
    dow -data $app [expr {$RAM + 0x30000}]
    mwr -force [expr {$RAM + 0xFFF8}] 0x00030000
    mwr -force [expr {$RAM + 0xFFFC}] 0x1571BABE
    mwr -force [expr {$MGMT + 0x04}] 0
}
if {$secs > 0} { console $secs }
puts [format "status 0x%08X, console bytes %d, PC 0x%08X, memory reads %d writes %d" \
    [mrd -force -value [expr {$MGMT + 0x0C}]] [mrd -force -value [expr {$MGMT + 0x14}]] \
    [mrd -force -value [expr {$MGMT + 0x20}]] [mrd -force -value [expr {$MGMT + 0x30}]] \
    [mrd -force -value [expr {$MGMT + 0x34}]]]
