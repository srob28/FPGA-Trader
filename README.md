# FPGA Trader

## Project Description

FPGA Trader is a live market-data and **paper-trading** system on a Nexys 4 DDR
board. It connects to Kalshi over Ethernet and follows the current 15-minute
Bitcoin YES/NO market. Custom SystemVerilog hardware decodes the data, maintains
the order book and runs the trading strategy. All trades are simulated. No real
orders are ever sent.

### Expected Behavior

1. **Connect.** The board gets an IP address and opens a secure TLS WebSocket
   connection to Kalshi. A Python script on the PC finds the current market and
   signs the login request, so the private key never leaves the PC.
2. **Process the data.** The MicroBlaze processor handles networking and
   encryption, then passes each market event to the FPGA logic. The hardware
   decodes it and updates the YES and NO order books.
3. **Display prices.** The 7-segment display shows the best YES and NO bids in
   dollars, for example `Y0.43 n0.55`. It shows dashes when the order book is not
   valid.
4. **Make one decision.** The strategy measures trading volume for 30 seconds,
   ending just before minute ten of the 15-minute market. It considers buying the
   opposite side if at least 100 contracts traded and at least 65% were bought on
   one side. It also checks price, spread and available quantity, and skips the
   market if any check fails.
5. **Simulate the trade.** A trade buys up to 10 contracts and costs at most $10
   including estimated fees. It is held until the market settles.
6. **Show the results.** A live chart on the PC shows both bids, time remaining,
   cash, position, and profit or loss. Trades are saved in a local database with a
   simulated $1,000 starting balance.
7. **Start the next market.** When a market ends, the system moves to the next one.

Lets Put a pic here or the board and terminal
