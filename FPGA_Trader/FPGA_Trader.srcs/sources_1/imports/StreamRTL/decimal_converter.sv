module decimal_converter(
    input  logic clk, start, en,
    input  logic [7:0] ch,
    input  logic price_mode,
    output logic [31:0] magnitude,
    output logic negative, ok
);
    logic first, whole, dot, bad, nonzero, price;
    logic [2:0] fraction;
    logic [32:0] units;
    wire [3:0] digit = ch[3:0];
    wire is_digit = (ch[7:4] == 4'h3) && digit <= 9;

    logic [13:0] thousands;
    logic [9:0] hundreds;
    logic [6:0] tens;
    always_comb begin
        case (digit)
            1: {thousands,hundreds,tens} = {14'd1000,10'd100,7'd10};
            2: {thousands,hundreds,tens} = {14'd2000,10'd200,7'd20};
            3: {thousands,hundreds,tens} = {14'd3000,10'd300,7'd30};
            4: {thousands,hundreds,tens} = {14'd4000,10'd400,7'd40};
            5: {thousands,hundreds,tens} = {14'd5000,10'd500,7'd50};
            6: {thousands,hundreds,tens} = {14'd6000,10'd600,7'd60};
            7: {thousands,hundreds,tens} = {14'd7000,10'd700,7'd70};
            8: {thousands,hundreds,tens} = {14'd8000,10'd800,7'd80};
            9: {thousands,hundreds,tens} = {14'd9000,10'd900,7'd90};
            default: {thousands,hundreds,tens} = '0;
        endcase
    end

    logic [13:0] contribution;
    always_comb begin
        case (fraction)
            0: contribution = price ? thousands : {7'd0,tens};
            1: contribution = price ? {4'd0,hundreds} : {10'd0,digit};
            2: contribution = {7'd0,tens};
            default: contribution = {10'd0,digit};
        endcase
    end

    wire [32:0] whole_next = (units << 3) + (units << 1) + {23'd0,hundreds};
    wire [32:0] frac_next  = units + {19'd0,contribution};
    assign magnitude = units[31:0];
    assign ok = whole && !bad && !units[32] && (!dot || fraction != 0) &&
                (!price || (nonzero && !negative));

    always_ff @(posedge clk) begin
        if (start) begin
            price <= price_mode;
            units <= 0;
            first <= 1;
            negative <= 0;
            whole <= 0;
            dot <= 0;
            bad <= 0;
            nonzero <= 0;
            fraction <= 0;
        end else if (en) begin
            first <= 0;
            if (ch == "-" && first) begin
                negative <= 1;
            end else if (ch == "." && whole && !dot) begin
                dot <= 1;
            end else if (!is_digit) begin
                bad <= 1;
            end else if (!dot) begin
                whole <= 1;
                if (price) begin
                    if (digit != 0) bad <= 1;
                end else begin
                    if (units > 33'd429496700) bad <= 1;
                    units <= whole_next;
                end
            end else if (fraction >= (price ? 3'd4 : 3'd2)) begin
                bad <= 1;
            end else begin
                units <= frac_next;
                fraction <= fraction + 1'b1;
                if (digit != 0) nonzero <= 1;
            end
        end
    end
endmodule