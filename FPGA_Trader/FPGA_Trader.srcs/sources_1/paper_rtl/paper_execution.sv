module paper_execution #(
    parameter integer SLIP_CAP=100, ROUTE_MS=100
)(
    input logic clk, reset, quote_new, market_valid, trade_ready,
    input logic [1:0] kind,
    input logic [25:0] remaining,
    input logic [13:0] yes_ask, no_ask,
    input logic [13:0] yes_bid, no_bid,
    input logic [13:0] cash_limit,
    input logic [31:0] yes_size, no_size,
    input logic [3:0] decision,
    output logic [3:0] paper_state,
    output logic [13:0] paper_price
);
    localparam logic [3:0] WAITING=0, ARMED=1, SKIP_TAPE=2, WAIT_YES=5,
        WAIT_NO=6, FILLED_YES=7, FILLED_NO=8, MISSED=9, SKIP_CASH=11;
    logic saw_snapshot;
    logic [25:0] decision_left;
    wire wants_yes = paper_state==WAIT_YES;
    wire [13:0] ask = wants_yes ? yes_ask : no_ask;
    logic [13:0] minimum_one, minimum_two;
    wire [13:0] opposite_bid = wants_yes ? no_bid : yes_bid;
    wire [13:0] fill_fee;
    fee_calculator check_fee(.price(opposite_bid), .fee(fill_fee));
    wire funded = (opposite_bid >= minimum_one) &&
                  (fill_fee==100 || opposite_bid >= minimum_two);
    always_ff @(posedge clk) begin
        if (reset) begin
            minimum_one <= 14'd10100;
            minimum_two <= 14'd10200;
        end else if (quote_new && paper_state==ARMED) begin
            minimum_one <= 14'd10100 - cash_limit;
            minimum_two <= 14'd10200 - cash_limit;
        end
    end
    wire [31:0] size = wants_yes ? no_size : yes_size;
    wire [25:0] elapsed_ms = decision_left - remaining;
    wire [14:0] limit_price = {1'b0,paper_price} + 15'(SLIP_CAP);
    always_ff @(posedge clk) begin
        if (reset) begin
            paper_state <= WAITING;
            saw_snapshot <= 0;
            decision_left <= 0;
            paper_price <= 0;
        end else if (quote_new) begin
            if (kind==1) saw_snapshot <= 1;
            case (paper_state)
                WAITING: begin
                    if (cash_limit==0) paper_state <= SKIP_CASH;
                    else if (remaining<=330100) paper_state <= SKIP_TAPE;
                    else if (trade_ready && (kind==1 || saw_snapshot)) paper_state <= ARMED;
                end
                ARMED: begin
                    paper_state <= decision;
                    if (decision==WAIT_YES || decision==WAIT_NO) begin
                        decision_left <= remaining;
                        paper_price <= decision==WAIT_YES ? yes_ask : no_ask;
                    end
                end
                WAIT_YES, WAIT_NO: if (remaining<=decision_left) begin
                    if (elapsed_ms>26'(ROUTE_MS+1000)) paper_state <= MISSED;
                    else if (kind!=3 && elapsed_ms>=26'(ROUTE_MS)) begin
                        if (market_valid && size>=100 && ask>0 && {1'b0,ask}<=limit_price) begin
                            if (!funded) paper_state <= SKIP_CASH;
                            else begin
                                paper_state <= wants_yes ? FILLED_YES : FILLED_NO;
                                paper_price <= ask;
                            end
                        end else paper_state <= MISSED;
                    end
                end
                default: ;
            endcase
        end
    end
endmodule
