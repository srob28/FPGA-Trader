module trade_selector(
    input logic [25:0] remaining,
    input logic book_ok, flow_ok, risk_ok, buy_no,
    output logic [3:0] decision
);
    always_comb begin
        if      (remaining>300000) decision = 1;
        else if (remaining<299000) decision = 2;
        else if (!book_ok)         decision = 3;
        else if (!flow_ok)         decision = 4;
        else if (!risk_ok)         decision = 10;
        else                       decision = buy_no ? 6 : 5;
    end
endmodule
