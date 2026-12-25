# SPDX-License-Identifier: GPL-3.0-or-later
# TRX64 Ultimate on the PYNQ-Z2. DDR and MIO belong to the PS.
set_property -dict {PACKAGE_PIN H16 IOSTANDARD LVCMOS33} [get_ports clk125]
create_clock -name clk125 -period 8.000 [get_ports clk125]

# HDMI OUT (J11): TMDS pairs straight to the PL
set_property PACKAGE_PIN L16 [get_ports hdmi_clk_p]
set_property PACKAGE_PIN L17 [get_ports hdmi_clk_n]
set_property PACKAGE_PIN K17 [get_ports {hdmi_d_p[0]}]
set_property PACKAGE_PIN K18 [get_ports {hdmi_d_n[0]}]
set_property PACKAGE_PIN K19 [get_ports {hdmi_d_p[1]}]
set_property PACKAGE_PIN J19 [get_ports {hdmi_d_n[1]}]
set_property PACKAGE_PIN J18 [get_ports {hdmi_d_p[2]}]
set_property PACKAGE_PIN H18 [get_ports {hdmi_d_n[2]}]
set_property IOSTANDARD TMDS_33 [get_ports {hdmi_clk_p hdmi_clk_n hdmi_d_p[*] hdmi_d_n[*]}]
set_property -dict {PACKAGE_PIN R19 IOSTANDARD LVCMOS33} [get_ports hdmi_hpd]

set_property -dict {PACKAGE_PIN R14 IOSTANDARD LVCMOS33} [get_ports {led[0]}]
set_property -dict {PACKAGE_PIN P14 IOSTANDARD LVCMOS33} [get_ports {led[1]}]
set_property -dict {PACKAGE_PIN N16 IOSTANDARD LVCMOS33} [get_ports {led[2]}]
set_property -dict {PACKAGE_PIN M14 IOSTANDARD LVCMOS33} [get_ports {led[3]}]
set_property -dict {PACKAGE_PIN D19 IOSTANDARD LVCMOS33} [get_ports {btn[0]}]
set_property -dict {PACKAGE_PIN D20 IOSTANDARD LVCMOS33} [get_ports {btn[1]}]
set_property -dict {PACKAGE_PIN L20 IOSTANDARD LVCMOS33} [get_ports {btn[2]}]
set_property -dict {PACKAGE_PIN L19 IOSTANDARD LVCMOS33} [get_ports {btn[3]}]

# the application's console UART on PMODA: pin 1 (JA1_P) out, pin 2 (JA1_N) in
set_property -dict {PACKAGE_PIN Y18 IOSTANDARD LVCMOS33} [get_ports uart_txd]
set_property -dict {PACKAGE_PIN Y19 IOSTANDARD LVCMOS33 PULLUP true} [get_ports uart_rxd]

# the ESP32 WiFi module's UART on PMODB (3.3 V), pull-ups as on the C64 Ultimate:
# pin 1 (JB1_P) WIFI_TXD out, pin 2 (JB1_N) WIFI_RXD in, pin 3 (JB2_P) WIFI_RTS out, pin 4 (JB2_N) WIFI_CTS in
set_property -dict {PACKAGE_PIN W14 IOSTANDARD LVCMOS33} [get_ports WIFI_TXD]
set_property -dict {PACKAGE_PIN Y14 IOSTANDARD LVCMOS33 PULLUP true} [get_ports WIFI_RXD]
set_property -dict {PACKAGE_PIN T11 IOSTANDARD LVCMOS33} [get_ports WIFI_RTS]
set_property -dict {PACKAGE_PIN T10 IOSTANDARD LVCMOS33 PULLUP true} [get_ports WIFI_CTS]
# pin 7 (JB3_P) the module's EN, pin 8 (JB3_N) its GPIO0: pulled low or released (the module has the pull-ups)
set_property -dict {PACKAGE_PIN V16 IOSTANDARD LVCMOS33} [get_ports WIFI_EN]
set_property -dict {PACKAGE_PIN W16 IOSTANDARD LVCMOS33} [get_ports WIFI_IO0]

# an original C64 keyboard on the Arduino header (c64_matrix_kbd.v), 3.3 V, all lines pulled up.
# kb_row[r] = port B bit r on D0-D7, kb_col[c] = port A bit c on D8, D9, D11, D12, D13, D10, SCL, SDA
# (SCL and SDA have 2.2 k pull-ups on the board), RESTORE on pin 8 of the Raspberry Pi header (GPIO14);
# the keyboard's ground on a GND pin, its 5 V pin open. Not on A0-A5: the board's dividers for the
# analog inputs load those header pins to ground (TUL schematic, sheet 4).
set_property PACKAGE_PIN T14 [get_ports {kb_row[0]}]
set_property PACKAGE_PIN U12 [get_ports {kb_row[1]}]
set_property PACKAGE_PIN U13 [get_ports {kb_row[2]}]
set_property PACKAGE_PIN V13 [get_ports {kb_row[3]}]
set_property PACKAGE_PIN V15 [get_ports {kb_row[4]}]
set_property PACKAGE_PIN T15 [get_ports {kb_row[5]}]
set_property PACKAGE_PIN R16 [get_ports {kb_row[6]}]
set_property PACKAGE_PIN U17 [get_ports {kb_row[7]}]
set_property PACKAGE_PIN V17 [get_ports {kb_col[0]}]
set_property PACKAGE_PIN V18 [get_ports {kb_col[1]}]
set_property PACKAGE_PIN R17 [get_ports {kb_col[2]}]
set_property PACKAGE_PIN P18 [get_ports {kb_col[3]}]
set_property PACKAGE_PIN N17 [get_ports {kb_col[4]}]
set_property PACKAGE_PIN T16 [get_ports {kb_col[5]}]
set_property PACKAGE_PIN P16 [get_ports {kb_col[6]}]
set_property PACKAGE_PIN P15 [get_ports {kb_col[7]}]
set_property PACKAGE_PIN V6  [get_ports kb_restore_n]
set_property IOSTANDARD LVCMOS33 [get_ports {kb_row[*] kb_col[*] kb_restore_n}]
set_property PULLUP true [get_ports {kb_row[*] kb_col[*] kb_restore_n}]

set_false_path -to [get_ports {led[*] uart_txd WIFI_TXD WIFI_RTS WIFI_EN WIFI_IO0 kb_col[*]}]
set_false_path -from [get_ports {uart_rxd hdmi_hpd btn[*] WIFI_RXD WIFI_CTS kb_row[*] kb_col[*] kb_restore_n}]

set_property BITSTREAM.GENERAL.COMPRESS TRUE [current_design]
set_property BITSTREAM.CONFIG.USR_ACCESS TIMESTAMP [current_design]

# Clock domains as in c64_basic's pins.xdc: 50 MHz, the C64's clocks, the
# synthesizer reference, the audio clock, the RISC-V's 100 MHz and the HDMI
# clock are crossed only through synchronizers, toggles and dual-clock memories.
set_clock_groups -asynchronous \
  -group [get_clocks -of_objects [get_pins mmcm_main/CLKOUT1]] \
  -group [get_clocks -of_objects [get_pins {mmcm_sys/CLKOUT0 mmcm_sys/CLKOUT1}]] \
  -group [get_clocks -of_objects [get_pins mmcm_ref/CLKOUT0]] \
  -group [get_clocks -of_objects [get_pins mmcm_main/CLKOUT0]] \
  -group [get_clocks -of_objects [get_pins mmcm_main/CLKOUT2]] \
  -group [get_clocks -of_objects [get_pins mmcm_pix/CLKOUT0]]
# The C64's clocks pass through three MMCMs' worth of jitter budget in c64_basic too
set sysclk [get_clocks -of_objects [get_pins mmcm_sys/CLKOUT0]]
set sid2xclk [get_clocks -of_objects [get_pins mmcm_sys/CLKOUT1]]
set_clock_uncertainty -setup 1.2 -from $sysclk -to $sysclk
set_clock_uncertainty -setup 0.6 -from $sid2xclk -to $sid2xclk
set_clock_uncertainty -setup 0.6 -from $sysclk -to $sid2xclk
set_clock_uncertainty -setup 0.6 -from $sid2xclk -to $sysclk
