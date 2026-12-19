#include "paper_size.h"
#include "xil_io.h"
#ifndef XPAR_AXI_GPIO_QUOTES_BASEADDR
#error "Update market_data_platform from the new XSA with axi_gpio_quotes first."
#endif
#define QBASE XPAR_AXI_GPIO_QUOTES_BASEADDR
#define QERR 0x20000U
#define QROOM 0x10000U
#define QID 0x4000U
#define QSTATUS() Xil_In32(QBASE+8U)
static uint32_t toggle_q,send_start,goal;
static int sbe_payload_q;
static uint32_t paper_cash_q, last_plot_q, remaining_q;
static char budget_market_q[sizeof ticker];
static uint32_t offered_q;
static void budget_line_q(const char *s){
    offered_q=0;budget_market_q[0]=0;
    if(strncmp(s,"PAPER2|KXBTC15M-",16))return;
    const char *m=s+7,*end=strchr(m,'|');
    if(!end || end-m>= (int)sizeof budget_market_q || strlen(end+1)!=13 || end[7]!='|')return;
    unsigned cash=0,check=0;
    for(int i=1;i<=6;i++){
        unsigned a=end[i]-'0',b=end[i+7]-'0';
        if(a>9 || b>9)return;
        cash=10*cash+a;check=10*check+b;
    }
    if(cash+check!=PAPER_CAP_Q)return;
    memcpy(budget_market_q,m,(size_t)(end-m));budget_market_q[end-m]=0;
    offered_q=cash;
}
static void apply_budget_q(void){
    order_limit_q=!strcmp(ticker,budget_market_q)?offered_q:0;
    paper_cash_q=order_limit_q ? (order_limit_q>=9901U?10000U:order_limit_q+99U) : 0;
    offered_q=0;budget_market_q[0]=0;
}
static uint64_t seq_q[2],sid_q[2];
static const char *payload_q;
static size_t bytes_q,total_q;
static int waiting_q,trade_ready_q,snapshot_ack_q;
static unsigned kind_q;
static unsigned prior_state;
enum { BOOK_NO_MS, BOOK_EVENT_MS, BOOK_SEND_MS };
static unsigned pending_clock_q,book_clock_q,book_samples_q;
static uint64_t pending_stamp_q,first_stamp_q,last_stamp_q;
static uint32_t first_ack_ms_q;
static int32_t book_drift_ms_q;
static void book_ack_q(uint32_t now){
    if(!pending_clock_q)return;
    if(!book_samples_q){
        book_clock_q=pending_clock_q;
        first_stamp_q=pending_stamp_q;
        first_ack_ms_q=now;
    }else if(pending_clock_q!=book_clock_q || pending_stamp_q<last_stamp_q ||
             pending_stamp_q-first_stamp_q>3600000U)return;
    last_stamp_q=pending_stamp_q;
    book_samples_q++;
    book_drift_ms_q=(int32_t)(now-first_ack_ms_q)-(int32_t)(last_stamp_q-first_stamp_q);
}
static const char *event_name_q(void){
    return kind_q==1 ? "snapshot" : kind_q==2 ? "delta" : "trade";
}
static void diag_q(unsigned s,const char *stage,const char *reason){
    size_t sent_q=total_q-bytes_q;
    size_t first=sent_q>96 ? sent_q-96 : 0;
    const char *base=payload_q-sent_q;
    char context[121];
    size_t i=0;
    while(i<sizeof(context)-1 && first+i<total_q){
        unsigned char c=(unsigned char)base[first+i];
        context[i++]=(c>='0' && c<='9') || (c && strchr("[]{}\":,.- ",c)) ? (char)c : '_';
    }
    context[i]=0;
    xil_printf("RTL DIAG kind=%s stage=%s reason=%s sent=%d len=%d status=0x%x count=%d goal=%d room=%d snapshot_ack=%d\r\n",
        event_name_q(),stage,reason,(int)sent_q,(int)total_q,s,(int)(s>>22),
        (int)goal,!!(s&QROOM),snapshot_ack_q);
    xil_printf("RTL CONTEXT offset=%d %s\r\n",(int)first,context);
}
static void quote_clear(void){
    Xil_Out32(QBASE,0);
    reset_order_q();
    prior_state=0;trade_ready_q=0;snapshot_ack_q=0;
    paper_cash_q=offered_q=last_plot_q=0;budget_market_q[0]=0;
    pending_clock_q=book_clock_q=book_samples_q=0;
    book_drift_ms_q=0;
    toggle_q=goal=waiting_q=0;bytes_q=0;
    memset(seq_q,0,sizeof seq_q);memset(sid_q,0,sizeof sid_q);
}
static void send_q(uint32_t cmd,uint32_t x){
    toggle_q^=0x80000000U;
    if(cmd==8)x=paper_cash_q<<2;
    Xil_Out32(QBASE,toggle_q|((cmd==8 && trade_ready_q)?0x40000000U:0U)|(cmd<<26)|(x&0x3ffffffU));
}
static int begin_q(unsigned type,const char *p,size_t n,uint64_t stamp,uint32_t left){
    unsigned s=QSTATUS();
    if(waiting_q)return 0;
    kind_q=type&3U;payload_q=p;total_q=bytes_q=n;goal=(goal+1U)&1023U;
    remaining_q=left;sbe_payload_q=(type&4U)!=0;
    if(!updates)
        xil_printf("RTL FIRST kind=%s len=%d status=0x%x\r\n",event_name_q(),(int)n,s);
    if((s&(QID|QERR|QROOM))!=(QID|QROOM)){
        diag_q(s,"begin",(s&QERR)?"fault":!(s&QID)?"id":"no_room");
        return -1;
    }
    send_q(4,(uint32_t)stamp);send_q(5,(uint32_t)(stamp>>26));
    send_q(6,left);send_q(7,type);
    waiting_q=1;send_start=(uint32_t)mbedtls_ms_time();
    return 1;
}
static int pump_q(void){
    unsigned s=QSTATUS();
    uint32_t now=(uint32_t)mbedtls_ms_time();
    if((s&QERR)||!(s&QID)||now-send_start>5000U){
        diag_q(s,waiting_q==2?"commit":"payload",(s&QERR)?"fault":!(s&QID)?"id":"timeout");
        return -1;
    }
    if(waiting_q==2){
        if((s>>22)==goal){
            if(kind_q!=3){
                if(sbe_payload_q)depth_ack_q(kind_q,(const unsigned char *)(payload_q-total_q),total_q);
                else depth_ready_q=0;
            }
            if(kind_q==2)book_ack_q(now);
            if(!updates || (kind_q==1 && !snapshot_ack_q))
                xil_printf("RTL FIRST ACK kind=%s count=%d valid=%d display=%d status=0x%x\r\n",
                   event_name_q(),(int)goal,(int)((s>>15)&1U),(int)(s&16383U),s);
            if(kind_q==1)snapshot_ack_q=1;
            waiting_q=0;return 1;
        }
        return 0;
    }
    if(!(s&QROOM))return 0;
    for(unsigned i=0;i<16 && bytes_q;i++){
        unsigned n=bytes_q>3?3:(unsigned)bytes_q;
        uint32_t v=(unsigned char)payload_q[0];
        if(n>1)v|=(uint32_t)(unsigned char)payload_q[1]<<8;
        if(n>2)v|=(uint32_t)(unsigned char)payload_q[2]<<16;
        send_q(n,v);payload_q+=n;bytes_q-=n;
    }
    if(!bytes_q){send_q(8,0);waiting_q=2;}
    return 0;
}
static int unsigned_q(token_t v,uint64_t *out){
    if(!v.n||v.n>18)return 0;
    uint32_t hi=0,x=0;
    for(size_t i=0;i<v.n;i++){
        if(v.p[i]<'0'||v.p[i]>'9')return 0;
        if(v.n-i==9){hi=x;x=0;}
        x=x*10U+(v.p[i]-'0');
    }
    *out=hi ? (uint64_t)hi*1000000000U+x : x;return 1;
}
static int deliver_q(unsigned type,const char *p,size_t len,uint64_t id,
                     uint64_t seq,uint64_t stamp,unsigned clock_source){
    int t=(type&3U)==3, snap=(type&3U)==1;
    if(!id || (sid_q[t] && sid_q[t]!=id) || !stamp || stamp>=1ULL<<52)return 0;
    if(seq){
        if(seq_q[t] && !snap && seq!=seq_q[t]+1)return 0;
        seq_q[t]=seq;
    }else if(!t || seq_q[t])return 0;
    sid_q[t]=id;
    pending_clock_q=clock_source;
    pending_stamp_q=stamp;
    uint64_t end=(uint64_t)expiry*1000U;
    uint32_t left=(end>stamp && end-stamp<=0x3ffffffU)?(uint32_t)(end-stamp):0;
    if(t)trade_ready_q=1;
    return begin_q(type,p,len,stamp,left);
}
static int accept_event(const ws_event_t *e){
    token_t m=e->msg;
    int t=eq(e->type,"trade"),snap=eq(e->type,"orderbook_snapshot");
    uint64_t id,n=0,stamp;
    unsigned source;
    if(!m.n || m.p[0]!='{' || !eq(e->market_ticker,ticker) ||
       !unsigned_q(e->sid,&id) || (e->seq.p && !unsigned_q(e->seq,&n)))return 0;
    if(unsigned_q(e->ts_ms,&stamp))source=BOOK_EVENT_MS;
    else if(unsigned_q(e->sending_ts_ms,&stamp))source=BOOK_SEND_MS;
    else{
        if(!unsigned_q(e->ts,&stamp)||stamp>4294967295ULL)return 0;
        stamp*=1000;
        source=BOOK_NO_MS;
    }
    return deliver_q(snap?1:t?3:2,m.p,m.n,id,n,stamp,source);
}
static int paper_read_q(unsigned normal,unsigned *fee,int *pnl){
    unsigned state=(normal>>18)&15U;
    if(waiting_q || !trade_ready_q || (normal&QERR) || (state!=7 && state!=8))return 0;
    uint32_t commit=toggle_q|0x40000000U|(8U<<26)|(paper_cash_q<<2);
    Xil_Out32(QBASE,commit|1U);
    unsigned position=QSTATUS();
    Xil_Out32(QBASE,commit|2U);
    unsigned mark=QSTATUS();
    Xil_Out32(QBASE,commit);
    if(((position^normal)>>16) || ((mark^normal)>>16) || position==normal ||
       !(position&0x8000U) || !!(position&0x4000U)!=(state==8))return 0;
    *fee=position&0x3fffU;
    if(*fee!=100 && *fee!=200)return 0;
    *pnl=(int)(mark&0x3fffU)-(int)(mark&0x4000U);
    return (mark&0x8000U)?2:1;
}
static void plot_tick_q(uint32_t now,unsigned normal){
    if(waiting_q || !snapshot_ack_q || (normal&QERR) || now-last_plot_q<500U)return;
    last_plot_q=now;
    uint32_t commit=toggle_q|(trade_ready_q?0x40000000U:0U)|(8U<<26)|(paper_cash_q<<2);
    Xil_Out32(QBASE,commit|3U);
    unsigned pair=QSTATUS();
    Xil_Out32(QBASE,commit);
    if((pair>>29)!=5U || pair==normal)return;
    unsigned yes=(pair>>14)&16383U,no=pair&16383U;
    int valid=(pair&0x10000000U) && yes && no && yes+no<10000;
    xil_printf("PLOT %s %d %d %d %d\r\n",ticker,(int)remaining_q,
               valid?(int)yes:0,valid?(int)no:0,(int)((normal>>18)&15U));
}
static void monitor_tick(uint32_t now){
    if(!dirty)return;
    unsigned s=QSTATUS(), state=(s>>18)&15U, px=s&16383U;
    if(state!=prior_state){
        prior_state=state;
        const char *reason=NULL;
        switch(state){
            case 1:reason="ARMED: waiting for minute 10";break;
            case 2:reason="SKIP: late start or missed decision";break;
            case 3:reason="SKIP: book, size or spread";break;
            case 4:reason="SKIP: volume or imbalance";break;
            case 10:reason="SKIP: price filter";break;
            case 11:reason="SKIP: paper cash limit or market already traded";break;
            case 9:reason="UNFILLED: price, size or deadline";break;
            case 5:case 6:
                xil_printf("PAPER SIGNAL %s %s ask=%d limit=%d\r\n",ticker,
                         state==5?"YES":"NO",(int)px,(int)px+100);break;
            case 7:case 8:{
                size_fill_q(state,px);
                if(!order_qty_q){reason="UNFILLED: insufficient cash or depth for one contract";break;}
                xil_printf("PAPER FILL %s %s qty=%d px=%d fee_est=%d cost=%d\r\n",
                    ticker,state==7?"YES":"NO",(int)order_qty_q,(int)px,
                    (int)order_fee_q,(int)order_cost_q);
                break;
            }
        }
        if(reason)xil_printf("PAPER %s %s\r\n",ticker,reason);
    }
    unsigned shown=((state==7 || state==8) && !order_qty_q)?(s&~(15U<<18))|(9U<<18):s;
    plot_tick_q(now,shown);
    if(now-last_print>=2000U){
        if((state==7 || state==8) && order_qty_q){
            unsigned fee;
            int pnl;
            int readback=paper_read_q(s,&fee,&pnl);
            if(readback==2 && order_mark_q(state,pnl+(int)px+(int)fee,&pnl))
                xil_printf("PAPER MARK %s %s qty=%d entry_cost=%d unrealized=%d px=%d fee_est=%d\r\n",
                           ticker,state==7?"YES":"NO",(int)order_qty_q,(int)order_cost_q,pnl,(int)px,(int)order_fee_q);
            else xil_printf("PAPER MARK %s %s qty=%d entry_cost=%d unrealized=NA px=%d fee_est=%d\r\n",
                           ticker,state==7?"YES":"NO",(int)order_qty_q,(int)order_cost_q,(int)px,(int)order_fee_q);
        }
        xil_printf("RTL events=%d valid=%d trade_ready=%d state=%d queued=%d peak=%d book_n=%d clock=%s drift_ms=%d\r\n",
           (int)updates,(int)((s>>15)&1U),trade_ready_q,(int)state,(int)wirelen,(int)wire_peak,
           (int)book_samples_q,book_clock_q==BOOK_EVENT_MS?"event":book_clock_q==BOOK_SEND_MS?"send":"none",
           (int)book_drift_ms_q);
        wire_peak=wirelen;
        last_print=now;
    }
    dirty=0;
}
