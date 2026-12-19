module orderbook_manager #(parameter integer STALE_CYCLES=200000000)(
 input logic clk,rst,external_fault,
 input logic begin_book,level,finish,side,neg, input logic [1:0] kind,
 input logic [13:0] price,input logic [31:0] amount,
 input logic [51:0] stamp,input logic [25:0] remaining,
 output logic idle,fault,
 output logic [69:0] yes_bid_prices,no_bid_prices,
 output logic [159:0] yes_bid_quantities,no_bid_quantities,
 output logic [51:0] yes_trade_volume,no_trade_volume,
 output logic [63:0] timestamp,output logic [25:0] time_remaining,
 output logic market_valid,quote_new
);
 typedef enum logic [3:0] {WAITING,CLEAR,READ_Q,APPLY,SCAN_INIT,SCAN,COMMIT} state_t;
 state_t state;
 logic [13:0] ix,rdaddr,wraddr;
 logic [31:0] wrvalue,old_y,old_n;
 logic we_y,we_n;
 (* ram_style="block" *) logic [31:0] yr[0:9999],nr[0:9999];
 logic [13:0] p[0:1][0:4];
 logic [31:0] q[0:1][0:4];
 logic [2:0] ny,nn;
 logic [31:0] age;
 logic synced;
 logic [16:0] divider;
 logic [25:0] left_ms;
 wire [31:0] oldval=side?old_n:old_y;
 wire [32:0] changed=neg?({1'b0,oldval}-{1'b0,amount}):({1'b0,oldval}+{1'b0,amount});
 assign idle=(state==WAITING);
 always_comb begin
   rdaddr=0;wraddr=price;wrvalue=amount;we_y=0;we_n=0;
   case(state)
    CLEAR:begin wraddr=ix;wrvalue=0;we_y=1;we_n=1;end
    WAITING:if(level)begin we_y=!side;we_n=side;end
    READ_Q:rdaddr=price;
    APPLY:begin wrvalue=changed[31:0];we_y=!side;we_n=side;end
    SCAN_INIT:rdaddr=9999;
    SCAN:rdaddr=ix-1'b1;
    default:;
   endcase
 end
 always_ff @(posedge clk)begin
   if(we_y)yr[wraddr]<=wrvalue;
   if(we_n)nr[wraddr]<=wrvalue;
   old_y<=yr[rdaddr];old_n<=nr[rdaddr];
 end
 always_ff @(posedge clk)begin
   quote_new<=0;
   if(rst)begin
     state<=WAITING;fault<=0;market_valid<=0;synced<=0;
     age<=0;divider<=0;left_ms<=0;ix<=0;
     yes_bid_prices<=0;no_bid_prices<=0;yes_bid_quantities<=0;no_bid_quantities<=0;
     yes_trade_volume<=0;no_trade_volume<=0;timestamp<=0;time_remaining<=0;
   end else if(external_fault || fault)begin market_valid<=0;fault<=1;end
   else begin
     if(age<STALE_CYCLES)age<=age+1;
     if(age>=STALE_CYCLES-1)market_valid<=0;
     if(divider==99999)begin
       divider<=0;
       if(left_ms!=0)left_ms<=left_ms-1'b1;
       if(left_ms<=1)market_valid<=0;
     end else divider<=divider+1'b1;
     case(state)
      WAITING:begin
       if(begin_book)begin ix<=0;state<=CLEAR;market_valid<=0;synced<=0;end
       else if(finish)case(kind)
         1:begin synced<=1;state<=SCAN_INIT;end
         2:if(!synced)fault<=1;else state<=READ_Q;
         3:begin
           if(side)no_trade_volume<=no_trade_volume+{20'b0,amount};
           else yes_trade_volume<=yes_trade_volume+{20'b0,amount};
           state<=COMMIT;
         end
         default:fault<=1;
       endcase
      end
      CLEAR:if(ix==9999)state<=WAITING;else ix<=ix+1'b1;
      READ_Q:state<=APPLY;
      APPLY:begin
        state<=COMMIT;
        if(changed[32])fault<=1;
        else if(changed==0)begin
          if(price>=p[side][4])state<=SCAN_INIT;
        end else if(oldval!=0)begin
          for(int i=0;i<5;i++)if(p[side][i]==price)q[side][i]<=changed[31:0];
        end else begin
          for(int i=4;i>0;i--)begin
            if(price>p[side][i-1])begin p[side][i]<=p[side][i-1];q[side][i]<=q[side][i-1];end
            else if(price>p[side][i])begin p[side][i]<=price;q[side][i]<=changed[31:0];end
          end
          if(price>p[side][0])begin p[side][0]<=price;q[side][0]<=changed[31:0];end
        end
      end
      SCAN_INIT:begin
        ix<=9999;ny<=0;nn<=0;
        for(int s=0;s<2;s++)for(int i=0;i<5;i++)begin p[s][i]<=0;q[s][i]<=0;end
        state<=SCAN;
      end
      SCAN:begin
        if(old_y!=0 && ny<5)begin p[0][ny]<=ix;q[0][ny]<=old_y;ny<=ny+1'b1;end
        if(old_n!=0 && nn<5)begin p[1][nn]<=ix;q[1][nn]<=old_n;nn<=nn+1'b1;end
        if(ix==1 || (ny==5 && nn==5))state<=COMMIT;
        else ix<=ix-1'b1;
      end
      COMMIT:begin
        for(int i=0;i<5;i++)begin
          yes_bid_prices[14*i+:14]<=synced?p[0][i]:0;
          no_bid_prices[14*i+:14]<=synced?p[1][i]:0;
          yes_bid_quantities[32*i+:32]<=synced?q[0][i]:0;
          no_bid_quantities[32*i+:32]<=synced?q[1][i]:0;
        end
        timestamp<={12'b0,stamp};time_remaining<=remaining;left_ms<=remaining;
        age<=0;divider<=0;quote_new<=1;
        market_valid<=synced && remaining!=0 && p[0][0]!=0 && p[1][0]!=0 &&
                      ({1'b0,p[0][0]}+{1'b0,p[1][0]}<15'd10000);
        state<=WAITING;
      end
      default:fault<=1;
     endcase
   end
 end
endmodule
