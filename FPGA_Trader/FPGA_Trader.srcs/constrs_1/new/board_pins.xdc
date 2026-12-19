set_property -dict {PACKAGE_PIN E3 IOSTANDARD LVCMOS33} [get_ports clk_in1_0]

set_property -dict {PACKAGE_PIN C12 IOSTANDARD LVCMOS33} [get_ports resetn_0]

set_property -dict {PACKAGE_PIN D5 IOSTANDARD LVCMOS33} [get_ports eth_ref_clk]
set_property -dict {PACKAGE_PIN B3 IOSTANDARD LVCMOS33} [get_ports phy_rst_n_0]

set_property -dict {PACKAGE_PIN D9 IOSTANDARD LVCMOS33} [get_ports phy_rmii_crsdv_0]
set_property -dict {PACKAGE_PIN C10 IOSTANDARD LVCMOS33} [get_ports phy_rmii_rxer_0]
set_property -dict {PACKAGE_PIN C11 IOSTANDARD LVCMOS33} [get_ports {phy_rmii_rxd_0[0]}]
set_property -dict {PACKAGE_PIN D10 IOSTANDARD LVCMOS33} [get_ports {phy_rmii_rxd_0[1]}]

set_property -dict {PACKAGE_PIN B9 IOSTANDARD LVCMOS33} [get_ports phy_rmii_txen_0]
set_property -dict {PACKAGE_PIN A10 IOSTANDARD LVCMOS33} [get_ports {phy_rmii_txd_0[0]}]
set_property -dict {PACKAGE_PIN A8 IOSTANDARD LVCMOS33} [get_ports {phy_rmii_txd_0[1]}]

set_property -dict {PACKAGE_PIN C9 IOSTANDARD LVCMOS33} [get_ports MDIO_0_mdc]
set_property -dict {PACKAGE_PIN A9 IOSTANDARD LVCMOS33} [get_ports MDIO_0_mdio_io]

create_generated_clock -name Market_Data_System_i/axi_ethernetlite_0/U0/phy_rx_clk -source [get_pins Market_Data_System_i/rmii_phy_if_0/inst/mac_mii_rxc_reg/C] -divide_by 2 [get_pins Market_Data_System_i/axi_ethernetlite_0/U0/phy_rx_clk]

create_generated_clock -name Market_Data_System_i/axi_ethernetlite_0/U0/phy_tx_clk -source [get_pins Market_Data_System_i/rmii_phy_if_0/inst/mac_mii_txc_reg/C] -divide_by 2 [get_pins Market_Data_System_i/axi_ethernetlite_0/U0/phy_tx_clk]

create_generated_clock -name eth_ref_clk_out -source [get_pins Market_Data_System_i/clk_wiz_1/clk_out3] -divide_by 1 [get_ports eth_ref_clk]

set_input_delay -clock [get_clocks eth_ref_clk_out] -min 3.000 [get_ports {phy_rmii_crsdv_0 phy_rmii_rxer_0 {phy_rmii_rxd_0[*]}}]

set_input_delay -clock [get_clocks eth_ref_clk_out] -max 15.000 [get_ports {phy_rmii_crsdv_0 phy_rmii_rxer_0 {phy_rmii_rxd_0[*]}}]

set_output_delay -clock [get_clocks eth_ref_clk_out] -max 5.000 [get_ports {phy_rmii_txen_0 {phy_rmii_txd_0[*]}}]

set_output_delay -clock [get_clocks eth_ref_clk_out] -min -2.500 [get_ports {phy_rmii_txen_0 {phy_rmii_txd_0[*]}}]

set_multicycle_path -setup -end -from [get_ports {phy_rmii_crsdv_0 phy_rmii_rxer_0 {phy_rmii_rxd_0[*]}}] -to [get_clocks clk_out2_Market_Data_System_clk_wiz_1_0] 2

set_property CFGBVS VCCO [current_design]
set_property CONFIG_VOLTAGE 3.3 [current_design]
