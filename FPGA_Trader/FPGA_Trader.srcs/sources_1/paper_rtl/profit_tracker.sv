module profit_tracker(
    input logic clk, reset, holding, held_no, market_valid,
    input logic [13:0] yes_bid, no_bid, entry_cost,
    input logic [31:0] yes_size, no_size,
    output logic mark_valid,
    output logic signed [14:0] unrealized
);
    wire [13:0] bid = held_no ? no_bid : yes_bid;
    wire [31:0] depth = held_no ? no_size : yes_size;
    always_ff @(posedge clk) begin
        if (reset || !holding || !market_valid || depth<100 || bid==0) begin
            mark_valid <= 0;
            unrealized <= 0;
        end else begin
            mark_valid <= 1;
            unrealized <= $signed({1'b0,bid}) - $signed({1'b0,entry_cost});
        end
    end
endmodule
