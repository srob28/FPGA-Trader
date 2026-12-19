module liquidity_check #(parameter integer MAX_SPREAD=200)(
    input logic market_valid,
    input logic [13:0] yes_bid, no_bid,
    input logic [31:0] yes_size, no_size,
    output logic [13:0] yes_ask, no_ask,
    output logic book_ok
);
    assign yes_ask = 14'd10000 - no_bid;
    assign no_ask  = 14'd10000 - yes_bid;
    wire [13:0] spread = yes_ask - yes_bid;
    assign book_ok = market_valid && yes_bid>0 && no_bid>0 &&
                     yes_bid<10000 && no_bid<10000 && yes_ask>yes_bid &&
                     yes_size>=100 && no_size>=100 && spread<=14'(MAX_SPREAD);
endmodule
