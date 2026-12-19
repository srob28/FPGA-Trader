module quote_rx #(parameter integer STALE_CYCLES=200000000)(
 input wire clk,resetn,input wire [31:0] word_in,
 output wire [31:0] status_out,
 (* mark_debug="true" *) output wire [69:0] yes_bid_prices,no_bid_prices,
 (* mark_debug="true" *) output wire [159:0] yes_bid_quantities,no_bid_quantities,
 (* mark_debug="true" *) output wire [51:0] yes_trade_volume,no_trade_volume,
 (* mark_debug="true" *) output wire [63:0] timestamp,(* mark_debug="true" *) output wire [25:0] time_remaining,
 (* mark_debug="true" *) output wire market_valid,quote_new,
 output wire [7:0] seg_an,seg_cat
);
 wire rst=!resetn || word_in==0;
 wire [3:0] cmd;
 wire [25:0] data,remaining;
 wire [31:0] amount;
 wire [51:0] stamp;
 wire [13:0] price;
 wire [1:0] kind;
 wire ready,valid,room,overflow,begin_book,level,finish,side,neg,parse_err,book_err,idle;
 reg [9:0] count;
 wire fault=overflow || parse_err || book_err;
 assign ready=idle && !begin_book && !finish && !level && !fault;
 stream_fifo u_fifo(.clk(clk),.rst(rst),.word_in(word_in),.room(room),.overflow(overflow),
   .valid(valid),.ready(ready),.cmd(cmd),.data(data));
 wire go=valid && ready;
 reg binary_mode;
 always @(posedge clk)
   if(rst)binary_mode<=0;
   else if(go && cmd==7)binary_mode<=data[2];
 wire binary_cmd=(cmd==7) ? data[2] : (cmd==1 || cmd==8) && binary_mode;
 wire [1:0] jk,bk;
 wire jb,jl,jf,js,jn,je,bb,bl,bf,bs,bn,be;
 wire [13:0] jp,bp;
 wire [31:0] ja,ba;
 json_parser u_parser(.clk(clk),.rst(rst),.go(go && !binary_cmd),.cmd(cmd),.data(data),
   .kind(jk),.begin_book(jb),.level(jl),.finish(jf),.side(js),
   .neg(jn),.fault(je),.price(jp),.amount(ja),.stamp(stamp),.remaining(remaining));
 data_decoder u_sbe(.clk(clk),.rst(rst),.go(go && binary_cmd),.cmd(cmd),.data(data),
   .kind(bk),.begin_book(bb),.level(bl),.finish(bf),.side(bs),
   .neg(bn),.fault(be),.price(bp),.amount(ba));
 assign parse_err=je || be;
 assign begin_book=jb || bb;
 assign level=jl || bl;
 assign finish=jf || bf;
 assign {kind,side,neg,price,amount}=binary_mode ? {bk,bs,bn,bp,ba} : {jk,js,jn,jp,ja};
 orderbook_manager #(.STALE_CYCLES(STALE_CYCLES)) u_book(
   .clk(clk),.rst(rst),.external_fault(overflow || parse_err),.begin_book(begin_book),
   .level(level),.finish(finish),.side(side),.neg(neg),.kind(kind),.price(price),.amount(amount),
   .stamp(stamp),.remaining(remaining),.idle(idle),.fault(book_err),
   .yes_bid_prices(yes_bid_prices),.no_bid_prices(no_bid_prices),
   .yes_bid_quantities(yes_bid_quantities),.no_bid_quantities(no_bid_quantities),
   .yes_trade_volume(yes_trade_volume),.no_trade_volume(no_trade_volume),
   .timestamp(timestamp),.time_remaining(time_remaining),.market_valid(market_valid),.quote_new(quote_new));
 always @(posedge clk) if(rst) count<=0;else if(quote_new)count<=count+1'b1;
 (* mark_debug="true" *) wire [3:0] paper_state;
 (* mark_debug="true" *) wire [13:0] paper_price;
 wire holding,held_no,mark_valid;
 wire [13:0] entry_fee;
 wire signed [14:0] unrealized;
 reg [13:0] cash_limit;
 always @(posedge clk)
   if(rst)cash_limit<=0;
   else if(word_in[29:26]==8)cash_limit<=word_in[15:2];
 paper_top u_paper (
    .clk(clk), .rst(rst), .fault(fault), .quote_new(quote_new),
    .market_valid(market_valid), .trade_ready(word_in[30]), .cash_limit(cash_limit),
    .kind(kind), .side(side), .amount(amount), .time_remaining(time_remaining),
    .yes_bid(yes_bid_prices[13:0]), .no_bid(no_bid_prices[13:0]),
    .yes_size(yes_bid_quantities[31:0]), .no_size(no_bid_quantities[31:0]),
    .paper_state(paper_state), .paper_price(paper_price),
    .holding(holding), .held_no(held_no), .entry_fee(entry_fee),
    .mark_valid(mark_valid), .unrealized(unrealized)
 );
 price_display u_display(.clk(clk),.reset(!resetn),.valid(market_valid && !fault && !rst),
    .yes_bid(yes_bid_prices[13:0]),.no_bid(no_bid_prices[13:0]),
    .seg_an(seg_an),.seg_cat(seg_cat));
 wire [13:0] display_value=(paper_state>=5 && paper_state<=9) ?
                             paper_price : yes_bid_prices[13:0];
 wire [1:0] view=(word_in[29:26]==8) ? word_in[1:0] : 2'b00;
 wire [15:0] details=(view==1) ? {holding,held_no,entry_fee} :
                     (view==2) ? {mark_valid,unrealized} :
                     {market_valid,1'b1,display_value};
 assign status_out=rst ? 32'h00015452 :
     (view==3) ? {3'b101,market_valid && !fault,yes_bid_prices[13:0],no_bid_prices[13:0]} :
                 {count,paper_state,fault,room,details};
endmodule
