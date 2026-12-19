module fee_calculator(
    input  logic [13:0] price,
    output logic [13:0] fee
);
    always_comb begin
        if (price == 0 || price >= 10000) fee = 0;
        else fee = (price >= 1727 && price <= 8273) ? 14'd200 : 14'd100;
    end
endmodule
