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
