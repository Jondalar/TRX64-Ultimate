# SPDX-License-Identifier: GPL-3.0-or-later
# Sources of the boot loader and of an empty application, each with its board
# support package:    xsdb gen.tcl <hardware.xsa> <out dir> <embeddedsw with cpu_cortexa9>
lassign $argv xsa out repo
hsi::set_repo_path $repo
hsi::open_hw_design $xsa
foreach {app dir} {zynq_fsbl fsbl empty_application empty} {
    if {[catch {hsi::generate_app -hw [hsi::current_hw_design] -os standalone -proc ps7_cortexa9_0 -app $app -sw $app -dir [file join $out $dir]} e]} {
        puts "GEN FAILED $app: $e"
    } else {
        puts "GEN OK $app"
    }
}
exit
