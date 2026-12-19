module price_display(
    input logic clk, reset, valid,
    input logic [13:0] yes_bid, no_bid,
    output logic [7:0] seg_an, seg_cat
);
    logic [16:0] scan;
    wire [2:0] slot = scan[16:14];
    wire [13:0] phase = scan[13:0];
    logic good;
    logic [13:0] residue [0:1];
    logic [3:0] units [0:1], tenths [0:1], cents [0:1];
    localparam logic [3:0] Y=10, N=11, DASH=12;
    logic [3:0] glyph;
    logic [6:0] bars;
    always_comb begin
        case (slot[1:0])
            3: glyph = slot[2] ? Y : N;
            2: glyph = good ? units[slot[2]] : DASH;
            1: glyph = good ? tenths[slot[2]] : DASH;
            default: glyph = good ? cents[slot[2]] : DASH;
        endcase
        case (glyph)
            0: bars=7'h3f; 1: bars=7'h06; 2: bars=7'h5b; 3: bars=7'h4f;
            4: bars=7'h66; 5: bars=7'h6d; 6: bars=7'h7d; 7: bars=7'h07;
            8: bars=7'h7f; 9: bars=7'h6f;
            Y: bars=7'h6e; N: bars=7'h37;
            default: bars=7'h40;
        endcase
    end
    always_ff @(posedge clk) begin
        if (reset) begin
            scan <= 0;
            good <= 0;
            seg_an <= '1;
            seg_cat <= '1;
        end else begin
            scan <= scan + 1'b1;
            if (scan==0) begin
                good <= valid && yes_bid>0 && no_bid>0 && yes_bid<10000 && no_bid<10000;
                residue[0] <= no_bid+14'd50;
                residue[1] <= yes_bid+14'd50;
                for (int i=0;i<2;i++) begin
                    units[i]<=0; tenths[i]<=0; cents[i]<=0;
                end
            end else if (scan<24) begin
                for (int i=0;i<2;i++) begin
                    if (residue[i]>=10000) begin
                        residue[i]<=residue[i]-14'd10000; units[i]<=1;
                    end else if (residue[i]>=1000) begin
                        residue[i]<=residue[i]-14'd1000; tenths[i]<=tenths[i]+1'b1;
                    end else if (residue[i]>=100) begin
                        residue[i]<=residue[i]-14'd100; cents[i]<=cents[i]+1'b1;
                    end
                end
            end
            if (phase==0) seg_an <= '1;
            if (phase==32) seg_cat <= ~{good && slot[1:0]==2,bars};
            if (phase==64) seg_an <= ~(8'b1 << slot);
        end
    end
endmodule
