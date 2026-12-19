module risk_manager(
    input logic [13:0] yes_ask, no_ask,
    input logic buy_no, holding,
    output logic risk_ok
);
    wire in_range = yes_ask>=500 && yes_ask<=9500 && no_ask>=500 && no_ask<=9500;
    assign risk_ok = !holding && in_range && (buy_no ? yes_ask<=9000 : no_ask<=9000);
endmodule
