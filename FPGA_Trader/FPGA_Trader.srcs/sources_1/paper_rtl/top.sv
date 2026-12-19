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
    wire reset = rst || fault;
    wire flow_ok, buy_no, book_ok, risk_ok;
    wire [13:0] yes_ask, no_ask, fee, entry_cost;
    wire [3:0] decision;
    market_rebalancing flow(
        .clk, .reset, .quote_new, .armed(paper_state==1), .kind, .side, .amount,
        .remaining(time_remaining), .flow_ok, .buy_no);
    liquidity_check liquidity(
        .market_valid, .yes_bid, .no_bid, .yes_size, .no_size,
        .yes_ask, .no_ask, .book_ok);
    risk_manager risk(.yes_ask, .no_ask, .buy_no, .holding, .risk_ok);
    trade_selector selector(.remaining(time_remaining), .book_ok, .flow_ok,
        .risk_ok, .buy_no, .decision);
    paper_execution execution(
        .clk, .reset, .quote_new, .market_valid, .trade_ready, .kind,
        .remaining(time_remaining), .yes_ask, .no_ask, .yes_bid, .no_bid, .yes_size, .no_size,
        .cash_limit, .decision, .paper_state, .paper_price);
    fee_calculator fees(.price(paper_price), .fee);
    inventory_manager inventory(.clk, .reset, .paper_state, .price(paper_price),
        .fee, .holding, .held_no, .entry_fee, .entry_cost);
    profit_tracker profit(.clk, .reset, .holding, .held_no, .market_valid,
        .yes_bid, .no_bid, .yes_size, .no_size, .entry_cost, .mark_valid, .unrealized);
endmodule
