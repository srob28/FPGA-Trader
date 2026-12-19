#ifndef PAPER_SIZE_H
#define PAPER_SIZE_H
#include <stdint.h>
#include <string.h>
#define PAPER_CAP_Q 100000U
#define PAPER_MAX_QTY_Q 10U
static uint32_t order_limit_q, order_qty_q, order_fee_q, order_cost_q;
static uint32_t depth_q[2][10000];
static int depth_ready_q;

static void reset_order_q(void){
    order_limit_q=order_qty_q=order_fee_q=order_cost_q=0;
    depth_ready_q=0;
}

static uint32_t le16_ws(const unsigned char *p){
    return p[0] | ((uint32_t)p[1]<<8);
}
static uint32_t le32_ws(const unsigned char *p){
    return le16_ws(p) | (le16_ws(p+2)<<16);
}
static uint64_t le64_ws(const unsigned char *p){
    return le32_ws(p) | ((uint64_t)le32_ws(p+4)<<32);
}

static void depth_ack_q(unsigned kind,const unsigned char *p,size_t n){
    if(kind==1){
        depth_ready_q=0;
        memset(depth_q,0,sizeof depth_q);
        for(unsigned side=0;side<2;side++){
            if(n<6 || le16_ws(p)!=10)return;
            unsigned count=le32_ws(p+2);
            p+=6;n-=6;
            if(count>9999 || count*10U>n)return;
            while(count--){
                unsigned px=le16_ws(p),lots=le32_ws(p+2);
                if(!px || px>=10000 || !lots || le32_ws(p+6) || depth_q[side][px])return;
                depth_q[side][px]=lots;
                p+=10;n-=10;
            }
        }
        depth_ready_q=(n==0);
    }else if(kind==2 && depth_ready_q){
        if(n!=11 || p[10]<1 || p[10]>2){depth_ready_q=0;return;}
        unsigned px=le16_ws(p);
        if(!px || px>=10000){depth_ready_q=0;return;}
        uint32_t *level=&depth_q[p[10]-1][px];
        uint32_t lo=le32_ws(p+2),hi=le32_ws(p+6);
        if(!hi && lo<=UINT32_MAX-*level)*level+=lo;
        else if(hi==UINT32_MAX && lo && (0U-lo)<=*level)*level-=0U-lo;
        else depth_ready_q=0;
    }
}

static void size_fill_q(unsigned state,unsigned px){
    order_qty_q=order_cost_q=order_fee_q=0;
    if(!depth_ready_q || !order_limit_q || order_limit_q>PAPER_CAP_Q ||
       (state!=7 && state!=8) || !px || px>9600)return;
    unsigned qty=depth_q[state==7][10000-px]/100U;
    if(qty>PAPER_MAX_QTY_Q)qty=PAPER_MAX_QTY_Q;
    if(!qty)return;
    uint64_t rate=7ULL*px*(10000U-px);
    if(order_limit_q<qty*10000U){
        unsigned affordable=(unsigned)(order_limit_q*1000000ULL/(px*1000000ULL+rate));
        if(qty>affordable)qty=affordable;
        if(!qty)return;
    }
    unsigned fee=(unsigned)((qty*rate+999999ULL)/1000000ULL);
    unsigned cost=px*qty+fee;
    if(cost>order_limit_q)return;
    order_qty_q=qty;order_fee_q=fee;order_cost_q=cost;
}

static int order_mark_q(unsigned state,int bid,int *pnl){
    if(!order_qty_q || !depth_ready_q || bid<=0 || bid>=10000 ||
       depth_q[state==8][bid]<100U*order_qty_q)return 0;
    *pnl=bid*(int)order_qty_q-(int)order_cost_q;
    return 1;
}
#endif
