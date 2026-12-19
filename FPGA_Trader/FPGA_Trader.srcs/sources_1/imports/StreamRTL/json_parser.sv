module json_parser(
 input logic clk,rst,go, input logic [3:0] cmd,input logic [25:0] data,
 output logic [1:0] kind,
 output logic begin_book,level,finish,side,neg,fault,
 output logic [13:0] price,output logic [31:0] amount,
 output logic [51:0] stamp,output logic [25:0] remaining
);
 typedef enum logic[3:0] {OTHER,YESLIST,NOLIST,PRICE,DELTA,SIDE,COUNT,TAKER,OUTCOME} field_t;
 field_t key;
 logic [143:0] token;
 logic [5:0] len;
 logic [4:0] depth;
 logic in_str,esc,is_key,pair_qty,active,got_side,got_price,got_qty,got_outcome;
 wire [7:0] ch=data[7:0];
 wire byte_en=go && cmd==1;
 wire quoted=ch==8'h22;
 wire list_key=key==YESLIST || key==NOLIST;
 wire price_mode=key==PRICE || (list_key && !pair_qty);
 wire [31:0] value;
 wire minus,ok;
 decimal_converter u_decimal(.clk(clk),.ch(ch),.price_mode(price_mode),
    .start(byte_en && !in_str && quoted),.en(byte_en && in_str && !quoted),
    .magnitude(value),.negative(minus),.ok(ok));
 function automatic field_t decode(input logic [143:0] name);
   case(name)
     "yes_dollars_fp":decode=YESLIST;
     "no_dollars_fp":decode=NOLIST;
     "price_dollars":decode=PRICE;
     "delta_fp":decode=DELTA;
     "side":decode=SIDE;
     "count_fp":decode=COUNT;
     "taker_side":decode=TAKER;
     "taker_outcome_side":decode=OUTCOME;
     default:decode=OTHER;
   endcase
 endfunction
 always_ff @(posedge clk)begin
   begin_book<=0;level<=0;finish<=0;
   if(rst)begin fault<=0;active<=0;kind<=0;stamp<=0;remaining<=0;end
   else if(go)case(cmd)
     4:stamp[25:0]<=data;
     5:stamp[51:26]<=data;
     6:remaining<=data;
     7:begin
       if(active || data<1 || data>3)fault<=1;
       active<=1;kind<=data[1:0];begin_book<=data==1;
       depth<=0;in_str<=0;esc<=0;is_key<=0;key<=OTHER;pair_qty<=0;
       got_side<=0;got_price<=0;got_qty<=0;got_outcome<=0;
       side<=0;neg<=0;amount<=0;price<=0;
     end
     1:begin
       if(!active)fault<=1;
       if(in_str)begin
         if(esc) begin esc<=0;len<=31;end
         else if(ch==8'h5c)esc<=1;
         else if(!quoted) begin
           token<={token[135:0],ch};if(len<31)len<=len+1'b1;
         end else begin
           in_str<=0;
           if(depth==1 && is_key)begin
             key<=len>18 ? OTHER : decode(token);is_key<=0;
           end else if(depth==3 && list_key && kind==1)begin
             if(!ok || minus)fault<=1;
             if(!pair_qty)begin price<=value[13:0];pair_qty<=1;end
             else begin
               if(value==0)fault<=1;
               amount<=value;side<=key==NOLIST;level<=1;pair_qty<=0;
             end
           end else if(depth==1)case(key)
             PRICE:if(kind==2)begin
               if(!ok || got_price)fault<=1;
               price<=value[13:0];got_price<=1;
             end
             DELTA,COUNT:if((kind==2 && key==DELTA)||(kind==3 && key==COUNT))begin
               if(!ok || got_qty || (kind==3 && (minus || value==0)))fault<=1;
               amount<=value;neg<=minus;got_qty<=1;
             end
             SIDE,TAKER,OUTCOME:if((kind==2 && key==SIDE) ||
                 (kind==3 && (key==OUTCOME || (key==TAKER && !got_outcome))))begin
               if(token!="yes" && token!="no")fault<=1;
               side<=token=="no";got_side<=1;
               if(key==OUTCOME)got_outcome<=1;
             end
             default:;
           endcase
         end
       end else if(quoted)begin in_str<=1;token<=0;len<=0;end
       else if(ch=="{" || ch=="[")begin
         if(depth==31)fault<=1;
         if(depth==0)is_key<=1;
         depth<=depth+1'b1;
       end else if(ch=="}" || ch=="]")begin
         if(depth==0 || (list_key && depth==3 && pair_qty))fault<=1;
         depth<=depth-1'b1;
       end else if(depth==1 && ch==",")begin is_key<=1;key<=OTHER;end
     end
     8:begin
       active<=0;
       if(!active || in_str || depth!=0 || pair_qty ||
           (kind!=1 && (!got_qty || !got_side)) || (kind==2 && !got_price))fault<=1;
       else finish<=1;
     end
     default:fault<=1;
   endcase
 end
endmodule
