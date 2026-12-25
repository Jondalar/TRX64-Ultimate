# SPDX-License-Identifier: GPL-3.0-or-later
# The hardware description of the build's project:  vivado ... -source xsa.tcl -tclargs <project.xpr> <out.xsa>
# write_hw_platform ends with an error after it has written the file (see fix_xsa.py).
open_project [lindex $argv 0]
catch {write_hw_platform -fixed -force [lindex $argv 1]} e
puts $e
close_project
