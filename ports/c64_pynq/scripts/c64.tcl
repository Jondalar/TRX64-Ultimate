# SPDX-License-Identifier: GPL-3.0-or-later
# Reaches into the running C64 on the PYNQ-Z2 over JTAG, through the ARM
# side's debug port (pynq_mgmt.v 0x40-0x58, pynq_dbg.v). The design must be
# running (scripts/start.tcl).
#
#   xsdb ports/c64_pynq/scripts/c64.tcl <command> [arguments]
#
#   roms <kernal> <basic> <chargen>   write the three ROM files into the C64's
#                                     ROM block and reset the C64
#   reset                             reset the C64
#   screen                            print the C64's text screen (RAM 0x0400)
#   peek <addr> [count]               bytes of the C64's RAM
#   reg <n>                           register n of c64_basic's debug map (0x100000 + n)
#   key <col> <row> [ms]              press a key of the matrix (default 100 ms)
#   load <file.prg>                   write a program into the C64 RAM at its load address
#   type <text>                       type up to ten characters (keyboard buffer; \r = RETURN)
#   leds                              mgmt status

set MGMT 0x43C00000
proc mg {off} { global MGMT; return [expr {$MGMT + $off}] }
proc dbg_wait {} {
    for {set i 0} {$i < 1000} {incr i} {
        if {!([mrd -force -value [mg 0x48]] & 1)} { return }
    }
    error "debug port stays busy"
}
proc dbg_rd {addr} {
    mwr -force [mg 0x40] $addr
    mwr -force [mg 0x48] 1
    dbg_wait
    return [mrd -force -value [mg 0x44]]
}
proc dbg_wr {addr val} {
    mwr -force [mg 0x40] $addr
    mwr -force [mg 0x44] $val
    dbg_wait
}
# a file into the ROM block at byte offset off
proc rom_load {file off size} {
    set fh [open $file rb]
    set data [read $fh]
    close $fh
    if {[string length $data] != $size} { error "$file: [string length $data] bytes, expected $size" }
    binary scan $data iu* words
    mwr -force [mg 0x40] [expr {0xC0000000 | $off}]
    foreach w $words { mwr -force [mg 0x4C] $w }
    dbg_wait
    # read back
    set bad 0
    for {set i 0} {$i < $size} {incr i 257} {
        binary scan [string index $data $i] cu want
        set got [expr {[dbg_rd [expr {0x80000000 | ($off + $i)}]] & 0xFF}]
        if {$got != $want} { incr bad }
    }
    puts "$file -> ROM block [format 0x%04X $off], $size bytes, [expr {$bad ? "$bad MISMATCHES in the samples" : "samples read back ok"}]"
}
proc c64_reset {} {
    set ctl [expr {[dbg_rd 0x100009] & 0x1F}]
    dbg_wr 0x100009 [expr {$ctl | 1}]
    after 100
    dbg_wr 0x100009 [expr {$ctl & ~1}]
}
proc sc2ascii {c} {
    set c [expr {$c & 0x7F}]
    if {$c == 0} { return "@" }
    if {$c < 27} { return [format %c [expr {$c + 64}]] }
    if {$c >= 32 && $c < 64} { return [format %c $c] }
    return "."
}

connect
targets -set -nocase -filter {name =~ "*Cortex-A9*#0"}
# a program on the ARM side (arm/) serves the application; it runs on when this script is done
set was_running [string match "Running*" [state]]
catch {stop}
set id [mrd -force -value $MGMT]
if {$id != 0x43363450} { error [format "the PL does not answer (ID 0x%08X)" $id] }

set cmd [lindex $argv 0]
switch -- $cmd {
    roms {
        lassign [lrange $argv 1 3] kernal basic chargen
        set ctl [expr {[dbg_rd 0x100009] & 0x1F}]
        dbg_wr 0x100009 [expr {$ctl | 1}]
        rom_load $chargen 0x0000 4096
        rom_load $kernal  0x2000 8192
        rom_load $basic   0x4000 8192
        after 100
        dbg_wr 0x100009 [expr {$ctl & ~1}]
        puts "C64 reset released"
    }
    reset  { c64_reset }
    screen {
        for {set y 0} {$y < 25} {incr y} {
            set line ""
            for {set x 0} {$x < 40} {incr x} {
                append line [sc2ascii [dbg_rd [expr {0x0400 + $y * 40 + $x}]]]
            }
            puts "|$line|"
        }
    }
    peek {
        set a [expr {[lindex $argv 1]}]
        set n [expr {[llength $argv] > 2 ? [lindex $argv 2] : 16}]
        set line ""
        for {set i 0} {$i < $n} {incr i} { append line [format " %02X" [expr {[dbg_rd [expr {$a + $i}]] & 0xFF}]] }
        puts [format "%04X:%s" $a $line]
    }
    reg    { puts [format "reg %s = 0x%08X" [lindex $argv 1] [dbg_rd [expr {0x100000 + [lindex $argv 1]}]]] }
    key {
        set bit [expr {[lindex $argv 1] * 8 + [lindex $argv 2]}]
        set ms  [expr {[llength $argv] > 3 ? [lindex $argv 3] : 100}]
        mwr -force [mg [expr {$bit < 32 ? 0x50 : 0x54}]] [expr {1 << ($bit & 31)}]
        after $ms
        mwr -force [mg 0x50] 0
        mwr -force [mg 0x54] 0
    }
    load {
        # a .prg into the C64s RAM at its load address, BASICs end pointers behind it
        set fh [open [lindex $argv 1] rb]; set data [read $fh]; close $fh
        binary scan $data su start
        set body [string range $data 2 end]
        set end [expr {$start + [string length $body]}]
        append body [binary format x3]
        binary scan $body iu* words
        mwr -force [mg 0x40] [expr {0x40000000 | $start}]
        foreach w $words { mwr -force [mg 0x4C] $w }
        dbg_wait
        foreach a {0x2D 0x2F 0x31} { dbg_wr $a [expr {$end & 0xFF}]; dbg_wr [expr {$a + 1}] [expr {$end >> 8}] }
        puts [format "%s -> %04X-%04X" [lindex $argv 1] $start [expr {$end - 1}]]
    }
    type {
        # up to ten characters into the keyboard buffer of the KERNAL ($0277, count in $C6); \r is RETURN
        set txt [string toupper [subst -nocommands -novariables [lindex $argv 1]]]
        if {[string length $txt] > 10} { error "at most ten characters" }
        set i 0
        foreach c [split $txt ""] { scan $c %c v; dbg_wr [expr {0x277 + $i}] $v; incr i }
        dbg_wr 0xC6 $i
    }
    leds {
        puts [format "status 0x%08X, PC 0x%08X" [mrd -force -value [mg 0x0C]] [mrd -force -value [mg 0x20]]]
    }
    default { error "unknown command '$cmd'" }
}
if {$was_running} {
    # xsdb must not leave before the core runs again: without the wait the program stays stopped now and then
    con
    for {set i 0} {$i < 50 && ![string match "Running*" [state]]} {incr i} { after 20 }
    if {![string match "Running*" [state]]} { error "the ARM program did not start again" }
}
