module stream_fifo(
 input logic clk, rst, input logic [31:0] word_in,
 output logic room, overflow,
 output logic valid, input logic ready,
 output logic [3:0] cmd, output logic [25:0] data
);
 logic phase;
 logic [6:0] rd,wr;
 logic [7:0] used;
 logic [1:0] lane;
 logic [29:0] ram[0:127];
 wire [29:0] head=ram[rd];
 wire [3:0] tag=head[29:26];
 wire bytes=tag>=1 && tag<=3;
 wire push=phase!=word_in[31];
 wire pop=valid && ready && (!bytes || lane+2'd1==tag[1:0]);
 assign room=used<=96;
 assign valid=(used!=0);
 assign cmd=bytes ? 4'd1 : tag;
 assign data=bytes ? {18'b0,head[lane*8+:8]} : head[25:0];
 always_ff @(posedge clk) begin
   if(rst) begin
     phase<=0;rd<=0;wr<=0;used<=0;overflow<=0;lane<=0;
   end else begin
     phase<=word_in[31];
     if(push && used==128) overflow<=1;
     if(push) begin ram[wr]<=word_in[29:0];wr<=wr+1'b1;end
     if(pop) begin rd<=rd+1'b1;lane<=0;end
     else if(valid && ready) lane<=lane+1'b1;
     if(push && !pop)used<=used+1'b1;
     if(pop && !push)used<=used-1'b1;
   end
 end
endmodule
