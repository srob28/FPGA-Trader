# CPE 487 Final Project: FPGA Trader
## Project Overview
For our final project, we wanted to explore how FPGAs could be used in financial trading. Our goal was to develop a system that receives market data, analyzes buying activity, and makes trading decisions using hardware logic instead of relying entirely on software.

We decided to focus on Kalshi's 15-minute Bitcoin markets. These markets have two contracts, YES and NO, which represent opposite outcomes. Our system monitors the prices and trading activity of both contracts and looks for opportunities to enter a position using a market rebalancing strategy.

We used SystemVerilog for the trading logic, C for the embedded networking application, and Python for the trading dashboard and simulated account. The project uses paper trading, meaning that all trades are simulated and no real money is used.
## Expected Behavior

Once the board is programmed and connected to the network, the system is designed to:

- Receive market data from Kalshi through an Ethernet connection.
- Maintain an order book containing the five best bid prices and quantities for YES and NO.
- Display the current best YES and NO bid prices on the Nexys seven-segment display.
- Monitor buying activity and determine whether there is a potential trading opportunity.
- Check liquidity, available funds, and market conditions before simulating a trade.
- Track positions, fees, and profit or loss through a Python dashboard.

<p align="center">
  <img src="images/FPGA%20GIF.gif" width="80%" alt="FPGA board showing live YES and NO bids">
</p>

<p align="center">
  <img src="images/Dashboard%20GIF.gif" width="80%" alt="Live paper-trading dashboard">
</p>

## Required Hardware and Software

- Nexys 4 DDR / compatible Nexys A7-100T FPGA board
- Micro-USB data cable for programming and serial communication
- Ethernet cable and a network with internet access and DHCP
- Computer running Vivado, Vitis, and Python 3
- Kalshi API credentials for receiving market data
## Main parts
- **Market data client** — The MicroBlaze processor runs C code that receives live prices and trades over Ethernet.
- **FPGA logic** — The hardware tracks YES and NO bids, measures buying activity, and decides whether to simulate a trade.
- **Python dashboard** — Your PC displays both bids, records simulated trades, and tracks profit or loss as markets settle.
## How to Run the Project

### What you need

### 1. Download the project

Open PowerShell and run these one at a time:

```powershell
git clone https://github.com/srob28/FPGA-Trader.git C:\FPGATrader
```

```powershell
cd C:\FPGATrader
```

### 2. Install the Python packages

```powershell
python -m pip install pyserial cryptography
```

### 3. Preview the dashboard (optional, no board needed)

```powershell
python .\FPGA_Trader\vitis_workspace\market_data_client\src\paper_plot.py --demo
```

This opens the dashboard with made-up prices. It does not use the FPGA or run
the strategy.

### 4. Prepare the files

Download and extract Mbed TLS, which the board uses for its secure connection:

```powershell
mkdir FPGA_Trader\third_party
```

```powershell
curl.exe -L -o mbedtls.tar.bz2 https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
```

```powershell
tar.exe -xf mbedtls.tar.bz2 -C FPGA_Trader\third_party
```

Some project files contain folder paths from the original computer. Paste this
whole block to change them to your folder:

```powershell
$old = 'C:\Users\Seanr\Downloads\FPGATrader'
$new = (Get-Location).Path
Get-ChildItem .\FPGA_Trader -Recurse -File -Include *.json,*.yaml,*.xpr | ForEach-Object {
  $text = [IO.File]::ReadAllText($_.FullName)
  $fixed = $text.Replace($old.Replace('\','\\'), $new.Replace('\','\\')).Replace($old.Replace('\','/'), $new.Replace('\','/')).Replace($old, $new)
  if ($fixed -ne $text) { [IO.File]::WriteAllText($_.FullName, $fixed) }
}
```

### 5. Build the program in Vitis

The FPGA bitstream is already included, so you do not need to build the hardware
in Vivado.

1. Open Vitis 2025.2 and choose **Open Workspace**.
2. Select `C:\FPGATrader\FPGA_Trader\vitis_workspace`. If Vitis asks to update
   the workspace, click **Update**.
3. In the **Flow** panel, select `market_data_platform` and click **Build**.
4. Select `market_data_client` and click **Build**.

### 6. Connect the board

1. Connect the board to the PC with the micro-USB cable.
2. Connect the board to the router with the Ethernet cable.
3. Turn the board on.
4. Open Windows Device Manager and look under **Ports (COM & LPT)**. If the board
   is not on `COM3`, change `COM3` in
   `FPGA_Trader\vitis_workspace\market_data_client\src\Watch-WS.py`.
5. Close any serial terminal using that port.

### 7. Run it

1. In PowerShell, start the PC program from `C:\FPGATrader`:

   ```powershell
   python .\FPGA_Trader\vitis_workspace\market_data_client\src\Watch-WS.py
   ```

2. Enter your Kalshi API key ID and the path to your `.pem` file. Keep the key
   file outside the project folder.
3. Wait for `Listening on COM3`.
4. In Vitis, select `market_data_client` and click **Run**. This programs the
   FPGA and starts the program.

### What you should see

- PowerShell prints `WS 101 verified` once the board connects to Kalshi.
- The seven-segment display shows the best YES and NO bids. Dashes mean there is
  no valid data yet.
- The dashboard shows live prices, the time remaining and the simulated account.
- The strategy makes one decision around minute ten. It may skip the market.

Press **Q** in PowerShell to stop. All trades are simulated.

## From Python backtesting to the reverse strategy
### Short rebalancing in Python

Python replayed 96 consecutive 15-minute BTC markets from October 25, 2026 (UTC), using [Kalshi Eye’s historical order book sample on Hugging Face](https://huggingface.co/datasets/KalshiEye/kalshi-order-book-sample). It rebuilt YES and NO bids from timestamped snapshots and updates, checked them against recorded quotes and used settlement results only to calculate payouts.

The original strategy took a short position on YES by buying NO contracts. Every 240 seconds, Python compared the top three bid levels on each side and the last 10 seconds of trades. It bought or sold NO as buying pressure changed and tried to close the position in the final 30 seconds.

### Python retest results for short rebalancing

Each market started with $1,000 and a 1,000-contract cap. Python simulated a 100 ms delay before checking how many contracts were available, allowed partial fills, and deducted estimated fees.

| Markets with trades | Wins / losses | Gross | Fees | Net | Maximum drawdown | Partially filled orders |
|---:|---:|---:|---:|---:|---:|---:|
| 74 | 42 / 32 | $1,636.64 | $416.15 | $1,220.49 | $603.18 | 85 |

![Cumulative gross and net results for the Python short rebalancing retest](python-retest.webp)

In the chart title, **NO rebalancing** means adjusting the number of NO contracts held.

### Why the FPGA uses a reverse strategy

The Python results depended on an idealized schedule for each 15-minute BTC market. The 10-second window and 240-second interval put the regular checks at **0:10, 4:10, 8:10 and 12:10** after opening. Changing those times changes which trades and prices the model sees. To avoid relying on repeated adjustments at those specific times, the FPGA strategy makes one decision per market.

Around minute 10, the FPGA checks 30 seconds of executed trades. If at least 100 contracts traded and one side accounted for at least 65% of buying volume, it considers the **opposite side**. For example, 70 YES and 30 NO contracts trigger a NO signal. If price, liquidity and budget checks pass, the system simulates buying up to 10 contracts and holds them until settlement. Otherwise, it skips the market.

## How the parser and decoder work

1. **Assemble the message.** The MicroBlaze processor joins WebSocket fragments in `ws.h` and handles JSON messages such as subscription confirmations. For live binary data, `sbe.h` checks the Simple Binary Encoding (SBE) header, message length and market ticker. The firmware also checks the sequence of book updates.
2. **Send the fields to the FPGA.** The firmware sends the event type, timing and selected bytes over a 32-bit GPIO connection. A first-in, first-out buffer releases the bytes in order as the hardware becomes ready. `quote_rx.v` selects the binary decoder or the JSON parser.
3. **Decode binary data.** In `data_decoder.sv`, a state machine counts incoming bytes and uses a shift register to assemble numbers, least significant byte first. It reads prices in $0.0001 units and quantities in hundredths of a contract.

   | Event | What the decoder reads | What changes |
   |---|---|---|
   | Snapshot | YES levels followed by NO levels, each with a 2-byte price and an 8-byte quantity | Rebuilds both sides of the order book. |
   | Delta | 2-byte price, 8-byte signed quantity change and 1-byte side | Adds or removes quantity at one bid price. A zero balance removes the level. |
   | Trade | 8-byte quantity, then skips the timestamp and price to read the final side byte | Adds executed volume to the side the buyer took. |

4. **Parse JSON in development mode.** `json_parser.sv` tracks quotes and brackets to identify fields such as `price_dollars`, `delta_fp` and `side`. `decimal_converter.sv` converts decimal text into integers. Binary messages already contain integers. The parser still stores event time and time remaining in both modes.
5. **Confirm the update.** Once the record is complete, `orderbook_manager.sv` applies it. The FPGA advances an event counter so the firmware knows it can reuse the message buffer.

**Example.** A YES delta with price `2300` and quantity change `-500` removes five contracts at 23¢. Only a separate trade message counts toward buying volume.

## Run with live data on Windows

### Set up the board once

1. Install Vivado and Vitis 2025.2 and the Digilent Nexys 4 DDR board files. In PowerShell, run `python -m pip install pyserial cryptography`.
2. Download `mbedtls-3.6.8.tar.bz2` from [Mbed TLS releases](https://github.com/Mbed-TLS/mbedtls/releases). Extract it so that `FPGA_Trader/third_party/mbedtls-3.6.8/CMakeLists.txt` exists.
3. **Vivado** — Open `FPGA_Trader/FPGA_Trader.xpr`. Generate output products for `Market_Data_System`, then run `synth_funded` and `impl_funded` and generate the bitstream.
4. **Vitis** — Open `FPGA_Trader/vitis_workspace`. Regenerate `market_data_platform` from `market_data_platform/hw/Market_Data_System_RTL.xsa`, then build `market_data_client`. Update any paths that point to the original computer.

### Start a session

1. Connect the board to your PC by USB and to your router by Ethernet. Power it on. If Windows assigns a port other than `COM3`, change `COM3` in `Watch-WS.py` to match. Close any other program using that port.
2. Open PowerShell in the folder containing `FPGA_Trader` and start the watcher.

   ```powershell
   python .\FPGA_Trader\vitis_workspace\market_data_client\src\Watch-WS.py
   ```

3. Enter your Kalshi production API key ID and the path to your local PEM file when prompted. Keep the private key outside the project.
4. When the console says **Listening**, launch `market_data_client` in Vitis with device programming enabled. Look for `WS 101 verified` and changing YES and NO bids on the chart.
### Trading Modules

The main trading modules are located in the `paper_rtl` folder and are connected through `top.sv` (`paper_top`). Each module is responsible for a different part of the trading process, from receiving market data to tracking profits and losses.

#### 1. C Data Extraction and Parsing

Our C program collects live market data from Kalshi, including contract prices, the number of contracts available, and recent buying and selling activity. It then organizes this information into a format that can be sent to and understood by the FPGA.

By handling the extraction and parsing of market data in software, we allow the SystemVerilog modules to focus on performing trading calculations and making decisions rather than processing the original market data format.

#### 2. `data_decoder.sv`

The data decoder receives the information sent by the C program and separates it into individual variables. This allows each module on the FPGA to access the specific information it needs to perform its calculations.

These variables include market prices, available contract quantities, trading volume, and the time remaining before market expiration. Separating this information allows multiple modules to access the market data and perform their respective calculations.

#### 3. `fee_calculator.sv`

Whenever we purchase contracts, there may be a transaction fee, so this module calculates the estimated trading fee so that we can accurately determine our profits and losses and remain within our spending limit.

We use predefined price ranges to determine whether the estimated fee is zero, one, or two cents per contract, which simplifies the calculations on the FPGA. Without accounting for these fees, the strategy could appear more profitable than it actually is.

The RTL calculates an estimated fee for a single contract, while the software handles the fee calculation for the full simulated order quantity. This allows us to simplify the hardware calculations while still accounting for the cost of purchasing multiple contracts.

#### 4. `market_rebalancing.sv`

This is the main decision-making module of our trading strategy. It analyzes buying activity over a 30-second window to determine whether buyers are strongly favoring one side of the market.

If at least 100 contracts have been traded and at least 65% of the buying activity favors one side, our algorithm considers purchasing contracts on the opposite side. The idea is that high demand may cause one side to become overpriced, creating a trading opportunity on the opposite side.

The module accumulates YES and NO trading volume separately throughout the observation window. Once the observation window ends, it determines whether the minimum trading volume and buying pressure requirements have been met.

To avoid division in hardware, we determine whether either side has reached the 65% threshold using integer multiplication and comparison.

```systemverilog
wire yes_dominant = yf*52'd7 >= nf*52'd13;
wire no_dominant  = nf*52'd7 >= yf*52'd13;
```

The result is then used by the remaining trading modules to determine whether a purchase should be made.

#### 5. `liquidity_check.sv`

This module checks whether a trade can be executed based on current market conditions. It ensures that contracts are available, prices are valid, and the difference between the buying and selling prices is not too large. This helps us avoid trades under unfavorable market conditions.

Since YES and NO are complementary contracts, their combined value is $1. This allows us to calculate the asking price of one side using the bid price of the opposite side.

```systemverilog
assign yes_ask = 14'd10000 - no_bid;
assign no_ask  = 14'd10000 - yes_bid;
```

Prices are represented in units of $0.0001, meaning that 10,000 represents $1. Using integer values allows us to perform price calculations without floating-point arithmetic on the FPGA.

The module also verifies that the difference between the bid and ask prices is positive and no greater than two cents. Additionally, at least one contract must be available at each best bid.

Even if the market rebalancing module identifies a potential trading opportunity, the system should not proceed if the liquidity requirements are not met.

#### 6. `risk_manager.sv`

The risk manager helps ensure that our system operates within the financial restrictions we placed. It prevents the system from entering another position while it already holds one and checks whether the asking price of a contract is within an acceptable range.

Our updated paper trading strategy uses a $1,000 starting account, with a maximum spending limit of $10 per entry, including transaction fees. The overall paper trading system checks the available funds and determines how many contracts can be purchased without exceeding this limit.

These restrictions help prevent the system from committing too much money to a single trading opportunity or repeatedly entering the same market.

#### 7. `trade_selector.sv`

The trade selector was originally responsible for combining the outputs of the market rebalancing, liquidity check, and risk manager modules.

It also checks the time remaining before market expiration and uses this information to determine whether the system should purchase YES contracts, purchase NO contracts, or skip the trade entirely.

This functionality was later incorporated into the main paper execution logic, making the original standalone trade selector obsolete in our updated implementation.

#### 8. `paper_execution.sv`

Rather than spending actual money, we simulate purchasing contracts using market data. Once a simulated purchase is completed, we hold the contracts until the market settles. This allows us to evaluate the performance of our trading system without taking on any real financial risk.

Instead of assuming that every trading signal immediately results in a successful purchase, we use a finite state machine to simulate the execution process.

The module simulates a 100 ms routing delay between identifying a trading opportunity and attempting to purchase the contracts. During this time, market conditions may change, meaning that the price and quantity originally available may no longer be available when the trade is executed.

We allow the contract price to move against us by up to one cent. After the simulated routing delay, the module checks the updated market price, available contract quantity, and funding conditions before recording a successful purchase.

If the necessary requirements are not met, the trade is skipped. The module uses separate rejection codes for timing, liquidity, buying pressure, risk, and funding failures.

The 100 ms routing delay is a simulation parameter rather than a measurement of the actual latency of our FPGA.

#### 9. `inventory_manager.sv`

The inventory manager keeps track of the system's current position and whether YES or NO contracts were purchased. This information allows the system to keep track of its current position and prevent additional entries into the same market.

Once a simulated purchase is completed, the RTL records the side purchased, the entry fee, and the total entry cost per contract. This information is used by the profit tracker to determine whether the current position has increased or decreased in value.

The overall paper trading system also keeps track of the number of contracts purchased so that the correct payout can be calculated when the market settles.

#### 10. `profit_tracker.sv`

The profit tracker helps determine how much money our trading system makes or loses. It accounts for the cost of purchasing contracts and the associated transaction fees.

While a position is still open, the module compares the current bid price with the total entry cost per contract to calculate unrealized profit or loss. This calculation is performed when valid market data and sufficient market depth are available.

Unrealized profit or loss represents how much the position has increased or decreased in value before the market has settled.

Since our strategy holds contracts until expiration, the final realized profit or loss is determined by the overall paper trading system using the original purchase cost, transaction fees, and the payout received when the market settles.

By tracking both trading costs and market performance, we can evaluate whether our strategy is profitable rather than simply counting how many trades were successful.
## Team Contributions

### Michael Lugo
- Developed the SystemVerilog trading modules.
- Implemented the market rebalancing strategy.
- Developed the fee calculator, liquidity check, risk manager, inventory manager, and profit tracker.
### Adi Vaghasiya
- Backtested the short rebalancing strategy using historical Kalshi data from Hugging Face. 
- Implemented the decoder and its related functions.
- Helped in developing the Parser.
###
## Inputs and Outputs

The project uses the Nexys board's Ethernet interface as the main input for receiving live market data from Kalshi. Unlike projects that rely on buttons and switches for user interaction, our system receives information directly from an external source. The Ethernet receive signals `phy_rmii_rxd_0`, `phy_rmii_crsdv_0`, and `phy_rmii_rxer_0` are used to receive network data, determine whether incoming data is valid, and detect receiving errors. The system also uses `clk_in1_0` as the board clock and `resetn_0` to reset the system.

The main physical output of our project is the eight-digit seven-segment display on the Nexys board. The display is divided into two groups of four digits, with the current best YES bid price displayed on the left and the current best NO bid price displayed on the right. Prices are rounded to cents before being displayed. If valid market data is unavailable, the display shows dashes instead of displaying outdated prices. The `seg_an` signal controls which digit is active, while `seg_cat` controls the individual segments of each digit.

The system also uses USB serial communication to transfer information between the Nexys board and the computer. Our Python interface displays the current contract prices, simulated account balance, and trading performance, allowing us to monitor the system without relying entirely on the seven-segment display.

Internally, the trading system uses signals such as `yes_bid_prices`, `no_bid_prices`, `yes_bid_quantities`, `no_bid_quantities`, `yes_trade_volume`, and `no_trade_volume`. These signals provide the system with the five best bid prices and quantities for each side of the market, along with the accumulated trading volume. The `timestamp`, `time_remaining`, `market_valid`, and `quote_new` signals allow the system to determine when market data is updated, whether it is valid, and how much time remains before the market expires.

The `paper_top` module receives the market information needed to make trading decisions. Its outputs include `paper_state`, `paper_price`, `holding`, `held_no`, `entry_fee`, and `unrealized`. These signals represent the current trading state, simulated purchase price, whether a position is being held, which side was purchased, the estimated transaction fee, and the unrealized profit or loss per contract.

*top.sv:*

```systemverilog
module paper_top (
    input logic clk, rst, fault, quote_new, market_valid, trade_ready,
    input logic [1:0] kind,
    input logic side,
    input logic [31:0] amount,
    input logic [25:0] time_remaining,
    input logic [13:0] yes_bid, no_bid,
    input logic [13:0] cash_limit,
    input logic [31:0] yes_size, no_size,
    output logic [3:0] paper_state,
    output logic [13:0] paper_price,
    output logic holding, held_no, mark_valid,
    output logic [13:0] entry_fee,
    output logic signed [14:0] unrealized
);
```

The `price_display` module receives the current best YES and NO bid prices and converts them into the signals necessary to display the prices on the Nexys board. The `valid` input determines whether current market prices or dashes should be displayed.

*price_display.sv:*

```systemverilog
module price_display(
    input logic clk, reset, valid,
    input logic [13:0] yes_bid, no_bid,
    output logic [7:0] seg_an, seg_cat
);
```

The physical pin assignments for the Ethernet interface, board clock, and reset are defined in `board_pins.xdc`, while the pin assignments for the seven-segment display are defined in `price_display.xdc`. These constraint files connect the hardware signals to their corresponding physical pins on the Nexys board.

*price_display.xdc:*

```tcl
set_property -dict {PACKAGE_PIN J17 IOSTANDARD LVCMOS33} [get_ports {seg_an[0]}]
set_property -dict {PACKAGE_PIN T10 IOSTANDARD LVCMOS33} [get_ports {seg_cat[0]}]
```
