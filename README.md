# FPGA Trader
FPGA Trader follows Kalshi's 15-minute Bitcoin Markets and simulates trades on a Nexys 4 DDR board. **It never places real orders**.

## Main parts
- **Market data client** — The MicroBlaze processor runs C code that receives live prices and trades over Ethernet.
- **FPGA logic** — The hardware tracks YES and NO bids, measures buying activity, and decides whether to simulate a trade.
- **Python dashboard** — Your PC displays both bids, records simulated trades, and tracks profit or loss as markets settle.
## Download and try the dashboard
1. Download the FPGA Trader ZIP and choose **Extract All**. Keep `FPGA_Trader` and `stream_check` together.
2. Install Python 3 with Tkinter. Open PowerShell in the extracted folder that contains both folders.
3. Run the command below. A chart labeled **DEMO** will open with simulated prices. No board or API key is needed.

   ```powershell
   python .\FPGA_Trader\vitis_workspace\market_data_client\src\paper_plot.py --demo
   ```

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

Press **Q** in PowerShell to stop. The simulated account is saved in `paper_data/paper.sqlite3`.
