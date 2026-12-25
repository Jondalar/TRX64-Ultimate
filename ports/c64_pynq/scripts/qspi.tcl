# SPDX-License-Identifier: GPL-3.0-or-later
# The board's QSPI flash over JTAG, with the ARM program arm/qspi (built by arm/build.sh):
#   xsdb ports/c64_pynq/scripts/qspi.tcl id
#   xsdb ports/c64_pynq/scripts/qspi.tcl read  <file> [offset] [length]     default: all 16 MB
#   xsdb ports/c64_pynq/scripts/qspi.tcl write <file> [offset]              erases 64 KB sectors, writes, compares
# The boot image (build/BOOT.BIN) goes to offset 0; the board starts from the
# flash with the boot jumper on QSPI.
set here  [file dirname [file normalize [info script]]]
set build [file join $here .. build]
set JOB 0x07F00000
set DATA 0x08000000
lassign $argv cmd file off len
if {$off eq ""} { set off 0 }
switch -- $cmd {
    id    { set code 1; set len 0 }
    read  { set code 2; if {$len eq ""} { set len [expr {0x1000000 - $off}] } }
    write { set code 3; set len [file size $file] }
    default { error "usage: qspi.tcl id | read <file> \[offset\] \[length\] | write <file> \[offset\]" }
}
connect
targets -set -nocase -filter {name =~ "APU*"}
rst -system
# With the boot jumper on QSPI the board starts from its flash at once: stop that before anything else.
targets -set -nocase -filter {name =~ "*Cortex-A9*#0"}
catch {stop}
targets -set -nocase -filter {name =~ "APU*"}
after 1500
source [file join $build ps7_init.tcl]
ps7_init
targets -set -nocase -filter {name =~ "*Cortex-A9*#0"}
catch {stop}
after 200
if {$code == 3} { dow -data $file $DATA }
mwr -force $JOB $code
mwr -force [expr {$JOB + 4}] $off
mwr -force [expr {$JOB + 8}] $len
mwr -force [expr {$JOB + 0xC}] 0
dow [file join $build sw qspi.elf]
con
set t0 [clock seconds]
while 1 {
    after 2000
    catch {stop}
    set r [mrd -force -value [expr {$JOB + 0xC}]]
    if {$r != 0} break
    if {[clock seconds] - $t0 > 900} { error "no result after 15 minutes" }
    con
}
puts [format "JEDEC ID 0x%06X, result 0x%08X" [mrd -force -value [expr {$JOB + 0x10}]] $r]
if {$r != 0x600D0000} { error "failed" }
if {$code == 2} {
    mrd -force -bin -file $file $DATA [expr {($len + 3) / 4}]
    puts "read $len bytes into $file"
}
