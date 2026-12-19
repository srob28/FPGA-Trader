module market_rebalancing #(parameter integer MIN_VOLUME=10000)(
    input logic clk, reset, quote_new, armed,
    input logic [1:0] kind,
    input logic side,
    input logic [31:0] amount,
    input logic [25:0] remaining,
    output logic flow_ok, buy_no
);
    logic [47:0] yes_flow, no_flow;
    logic overflow;
    wire [48:0] next_volume = {1'b0,(side ? no_flow : yes_flow)} + {17'b0,amount};
    always_ff @(posedge clk) begin
        if (reset) begin
            yes_flow <= 0;
            no_flow <= 0;
            overflow <= 0;
        end else if (quote_new && armed && kind==3 && remaining<330100 && remaining>=300100) begin
            if (next_volume[48]) overflow <= 1;
            if (side) no_flow <= next_volume[47:0];
            else yes_flow <= next_volume[47:0];
        end
    end

    wire [48:0] total = {1'b0,yes_flow}+{1'b0,no_flow};
    wire [51:0] yf = {4'b0,yes_flow}, nf = {4'b0,no_flow};
    wire yes_dominant = yf*52'd7 >= nf*52'd13;
    wire no_dominant  = nf*52'd7 >= yf*52'd13;
    assign flow_ok = !overflow && total >= 49'(MIN_VOLUME) && (yes_dominant || no_dominant);
    assign buy_no = yes_dominant;
endmodule
