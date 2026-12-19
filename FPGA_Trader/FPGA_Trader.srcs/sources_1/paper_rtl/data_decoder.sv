module data_decoder(
 input wire clk,rst,go,input wire [3:0] cmd,input wire [25:0] data,
 output logic [1:0] kind,output logic begin_book,level,finish,side,neg,fault,
 output logic [13:0] price,output logic [31:0] amount
);
 localparam IDLE=0, HEADER=1, ENTRY=2, TRADE=3, SIDE=4, DONE=5;
 reg [2:0] state;
 reg [4:0] pos;
 reg [13:0] left;
 reg no_group;
 reg [71:0] shift;
 wire [7:0] ch=data[7:0];
 wire [79:0] record_bytes={ch,shift};
 wire [15:0] px=record_bytes[15:0];
 wire [31:0] lo=record_bytes[47:16];
 wire [31:0] hi=record_bytes[79:48];
 wire [31:0] num=record_bytes[79:48];
 always_ff @(posedge clk)begin
   begin_book<=0; level<=0; finish<=0;
   if(rst)begin state<=IDLE; fault<=0; kind<=0; end
   else if(go)case(cmd)
     7:begin
       if(state!=IDLE || data<5 || data>7)fault<=1;
       kind<=data[1:0]; begin_book<=data==5;
       state<=data==5 ? HEADER : data==6 ? ENTRY : TRADE;
       pos<=0; no_group<=0; side<=0; neg<=0; amount<=0; price<=0;
     end
     1:begin
       shift<=record_bytes[79:8];
       pos<=pos+1'b1;
       case(state)
         HEADER:if(pos==5)begin
           if(record_bytes[47:32]!=10 || num>9999)fault<=1;
           pos<=0; left<=num[13:0];
           if(num!=0)state<=ENTRY;
           else if(no_group)state<=DONE;
           side<=no_group; no_group<=1;
         end
         ENTRY:if(pos==9)begin
           pos<=0;
           if(px==0 || px>=10000)fault<=1;
           price<=px[13:0];
           if(kind==1)begin
             if(hi!=0 || lo==0)fault<=1;
             amount<=lo; level<=1; left<=left-1'b1;
             if(left==1)begin
               state<=side ? DONE : HEADER;
             end
           end else begin
             if(hi!=0 && (hi!=32'hffffffff || lo==0))fault<=1;
             neg<=hi[31]; amount<=hi[31] ? (~lo+1'b1) : lo; state<=SIDE;
           end
         end
         TRADE:begin
           if(pos==7)begin
             if(hi!=0 || lo==0)fault<=1;
             amount<=lo;
           end
           if(pos==17)state<=SIDE;
         end
         SIDE:begin
           if(ch!=1 && ch!=2)fault<=1;
           side<=ch==2; state<=DONE;
         end
         default:fault<=1;
       endcase
     end
     8:begin
       if(state!=DONE)fault<=1;
       else finish<=1;
       state<=IDLE;
     end
     default:fault<=1;
   endcase
 end
endmodule
