module inventory_manager(
    input logic clk, reset,
    input logic [3:0] paper_state,
    input logic [13:0] price, fee,
    output logic holding, held_no,
    output logic [13:0] entry_fee, entry_cost
);
    always_ff @(posedge clk) begin
        if (reset) begin
            holding <= 0;
            held_no <= 0;
            entry_fee <= 0;
            entry_cost <= 0;
        end else if (!holding && (paper_state==7 || paper_state==8)) begin
            holding <= 1;
            held_no <= paper_state==8;
            entry_fee <= fee;
            entry_cost <= price + fee;
        end
    end
endmodule
