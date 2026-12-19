#ifndef KALSHI_WS_H
#define KALSHI_WS_H
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct { const char *p; size_t n; } token_t;
static const char *cur;
static void ws(void) {
    while (*cur==' ' || *cur=='\t' || *cur=='\r' || *cur=='\n') ++cur;
}
static int take(char c) { ws(); if (*cur != c) return 0; ++cur; return 1; }
static int eq(token_t t, const char *s) {
    return t.n == strlen(s) && !memcmp(t.p,s,t.n);
}
static int read_string(token_t *v) {
    if (!take('"')) return 0;
    v->p = cur;
    while (*cur != '"') {
        if ((unsigned char)*cur < 32) return 0;
        if (*cur == '\\') {
            ++cur;
            if (!*cur || !strchr("\"\\/bfnrtu",*cur)) return 0;
            if (*cur == 'u')
                for (int i=0;i<4;i++) if (!isxdigit((unsigned char)*++cur)) return 0;
        }
        ++cur;
    }
    v->n = (size_t)(cur-v->p);
    ++cur;
    return 1;
}
static int skip_value(unsigned depth) {
    if (depth > 24) return 0;
    token_t t;
    ws();
    if (*cur == '"') return read_string(&t);
    if (*cur == '[' || *cur == '{') {
        int obj = *cur++ == '{';
        char end = obj ? '}' : ']';
        if (take(end)) return 1;
        do {
            if (obj && (!read_string(&t) || !take(':'))) return 0;
            if (!skip_value(depth+1)) return 0;
        } while (take(','));
        return take(end);
    }
    const char *start = cur;
    while(*cur>='0' && *cur<='9')++cur;
    while (*cur && !strchr(" \r\n\t,]}",*cur)) ++cur;
    return cur != start;
}
typedef struct {
    token_t type,sid,seq,sending_ts_ms,msg;
    token_t market_ticker,ts_ms,ts,channel,code,channel_sid;
} ws_event_t;
static int scan_fields(ws_event_t *e,int inner){
    if(!take('{'))return 0;
    if(take('}'))return 1;
    do {
        token_t k,v;
        if(!read_string(&k)||!take(':'))return 0;
        ws();
        token_t *slot=NULL;
        if(!inner){
            if(eq(k,"type"))slot=&e->type;
            else if(eq(k,"sid"))slot=&e->sid;
            else if(eq(k,"seq"))slot=&e->seq;
            else if(eq(k,"sending_ts_ms"))slot=&e->sending_ts_ms;
            else if(eq(k,"msg"))slot=&e->msg;
        }else{
            if(eq(k,"market_ticker"))slot=&e->market_ticker;
            else if(eq(k,"ts_ms"))slot=&e->ts_ms;
            else if(eq(k,"ts"))slot=&e->ts;
            else if(eq(k,"channel"))slot=&e->channel;
            else if(eq(k,"sid"))slot=&e->channel_sid;
            else if(eq(k,"code"))slot=&e->code;
        }
        if(slot && slot->p)return 0;
        v.p=cur;
        if(slot==&e->msg && *cur=='{'){
            if(!scan_fields(e,1))return 0;
            v.n=(size_t)(cur-v.p);
        }else if(*cur=='"'){
            if(!read_string(&v))return 0;
        }else{
            if(!skip_value(0))return 0;
            v.n=(size_t)(cur-v.p);
        }
        if(slot)*slot=v;
    }while(take(','));
    return take('}');
}
static char ticker[64], accept_key[32], auth_line[1200];
static unsigned char tx[1600], wire[1048592];
static char message[1048577];
static size_t txlen, wirelen, wire_head, wire_peak, msglen, authlen;
static uint32_t expiry, last_rx, last_sign, last_print;
static int upgraded, fragmented, subscribed, dirty, limited;
static unsigned updates;

#include "stream_bridge.h"
#include "sbe.h"
#ifndef WS_USE_SBE
#define WS_USE_SBE 1
#endif
static int binary_ws, trade_pending;
enum { BOOK_INTERVAL_MS = 100 };
static void reset_ws(void) {
    reset_order_q();
    txlen=wire_head=wirelen=wire_peak=msglen=authlen=sent=0;
    expiry=0;upgraded=fragmented=subscribed=dirty=limited=0;
    updates=0;last_print=0;
    binary_ws=trade_pending=0;
    offered_q=paper_cash_q=last_plot_q=0;budget_market_q[0]=0;
    mbedtls_platform_zeroize(auth_line,sizeof(auth_line));
    mbedtls_platform_zeroize(tx,sizeof(tx));
}
static int make_upgrade(void) {
    char *v[8], *p=strtok(auth_line,"|");
    for (int i=0;i<8;i++) {
        if (!p || strspn(p,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_+-/=")!=strlen(p)) return 0;
        v[i]=p;p=strtok(NULL,"|");
    }
    if (p || strcmp(v[0],"WS1") || strncmp(v[1],"KXBTC15M-",9) || strlen(v[1])>=sizeof(ticker)
        || strlen(v[2])!=10 || strlen(v[4])!=13 || strlen(v[6])!=24 || strlen(v[7])!=28) return 0;
    expiry=(uint32_t)strtoul(v[2],NULL,10);
    strcpy(ticker,v[1]);strcpy(accept_key,v[7]);
    int n=snprintf((char*)tx,sizeof(tx),
        "GET /trade-api/ws/v2 HTTP/1.1\r\nHost: " TEST_HOST "\r\n"
        "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
#if WS_USE_SBE
        "Sec-WebSocket-Protocol: " SBE_PROTOCOL "\r\n"
#endif
        "Sec-WebSocket-Key: %s\r\nKALSHI-ACCESS-KEY: %s\r\nKALSHI-ACCESS-TIMESTAMP: %s\r\n"
        "KALSHI-ACCESS-SIGNATURE: %s\r\n\r\n",v[6],v[3],v[4],v[5]);
    if (n<=0 || (size_t)n>=sizeof(tx)) return 0;
    txlen=(size_t)n;sent=0;
    return 1;
}
static int frame(unsigned op,const unsigned char *data,size_t n) {
    if (txlen || n>sizeof(tx)-8) return -1;
    tx[0]=(unsigned char)(128|op);
    size_t i=2;
    if(n<126) tx[1]=(unsigned char)(128|n);
    else {tx[1]=254;tx[i++]=(unsigned char)(n>>8);tx[i++]=(unsigned char)n;}
    if(mbedtls_ctr_drbg_random(&rng,tx+i,4)) return -1;
    for(size_t j=0;j<n;j++) tx[i+4+j]=data[j]^tx[i+(j&3)];
    txlen=i+4+n;sent=0;return 1;
}
static size_t wire_pos(size_t offset){
    size_t i=wire_head+offset;
    return i<sizeof wire ? i : i-sizeof wire;
}
static size_t wire_room(void){
    size_t tail=wire_pos(wirelen), room=sizeof wire-wirelen;
    return room<sizeof wire-tail ? room : sizeof wire-tail;
}
static void wire_copy(void *dst,size_t offset,size_t n){
    size_t start=wire_pos(offset), first=sizeof wire-start;
    if(first>n)first=n;
    memcpy(dst,wire+start,first);
    if(first<n)memcpy((unsigned char*)dst+first,wire,n-first);
}
static void consume(size_t n) {
    wirelen-=n;
    wire_head=wirelen ? wire_pos(n) : 0;
}
static int subscribe_ws(int trade_only){
    char sub[240];
    int n;
    if(trade_only){
        n=snprintf(sub,sizeof sub,"{\"id\":2,\"cmd\":\"subscribe\",\"params\":{\"channels\":[\"trade\"],\"market_tickers\":[\"%s\"]}}",ticker);
    }else{
        n=snprintf(sub,sizeof sub,
            "{\"id\":1,\"cmd\":\"subscribe\",\"params\":{\"channels\":[\"orderbook_delta\"],"
            "\"market_tickers\":[\"%s\"],\"use_yes_price\":false,\"update_interval_ms\":%d}}",
            ticker,BOOK_INTERVAL_MS);
    }
    if(n<=0 || (size_t)n>=sizeof sub)return -1;
    return frame(1,(unsigned char*)sub,(size_t)n);
}
static int upgrade(void) {
    if(wirelen>=sizeof(wire)) return -1;
    wire[wirelen]=0;
    char *s=(char*)wire,*end=strstr(s,"\r\n\r\n");
    if(!end) return wirelen>12000?-1:0;
    size_t used=(size_t)(end-s)+4;
    if(strncmp(s,"HTTP/1.1 101",12) || (s[12]!=' ' && s[12]!='\r')) {
        int code=atoi(s+9);
        limited=code==429;
        xil_printf("WS HTTP status %d\r\n",code);
        return (code==401 || code==403)?-9:-2;
    }
    int ok=0,up=0,conn=0,protocol=0;
    *end=0;
    for(char *h=strtok(s,"\r\n");h;h=strtok(NULL,"\r\n")) {
        char *v=strchr(h,':'); if(!v) continue;
        *v++=0;while(*v==' '||*v=='\t')v++;
        for(char *q=h;*q;q++) *q=(char)tolower((unsigned char)*q);
        if(!strcmp(h,"sec-websocket-accept")) ok=!strcmp(v,accept_key);
        else if(!strcmp(h,"sec-websocket-protocol")){
            if(protocol || strcmp(v,SBE_PROTOCOL))return -3;
            protocol=1;
        }else {
            for(char *q=v;*q;q++) *q=(char)tolower((unsigned char)*q);
            if(!strcmp(h,"upgrade")) up=!strcmp(v,"websocket");
            if(!strcmp(h,"connection")) conn=strstr(v,"upgrade")!=NULL;
        }
    }
    if(!ok||!up||!conn) return -3;
    if(protocol!=WS_USE_SBE){
        xil_printf("WS protocol negotiation failed, expected SBE=%d\r\n",WS_USE_SBE);
        return -3;
    }
    consume(used);upgraded=1;
    binary_ws=protocol;
    trade_pending=1;
    xil_printf("WS 101 verified: %s feed=%s book_ms=%d trades=real-time gpio=%s\r\n",
               ticker,binary_ws?"SBE1":"JSON",BOOK_INTERVAL_MS,
               binary_ws && WS_RTL_SBE?"SBE":"JSON");
    return subscribe_ws(0);
}
static int handle_text(void) {
    ws_event_t e={0};
    cur=message;
    if(!scan_fields(&e,0) || !e.type.n)return -4;
    ws();
    if(cur!=message+msglen)return -4;
    token_t type=e.type;
    if(eq(type,"error")) {
        uint64_t id=0,code=0;
        unsigned_q(e.sid,&id);
        int c=unsigned_q(e.code,&code)?(int)code:-1;
        const char *channel=id && id==sid_q[0]?"book":id && id==sid_q[1]?"trade":"unknown";
        xil_printf("WS subscription error code=%d channel=%s events=%d queued=%d peak=%d\r\n",
                   c,channel,(int)updates,(int)wirelen,(int)wire_peak);
        return -5;
    }
    if(eq(type,"subscribed")){
        int t=eq(e.channel,"trade");
        if(!t && !eq(e.channel,"orderbook_delta"))return -5;
        if(e.channel_sid.p){
            uint64_t id;
            if(!unsigned_q(e.channel_sid,&id) || !id || id==sid_q[!t] ||
               (sid_q[t] && sid_q[t]!=id))return -5;
            sid_q[t]=id;
        }
        if(t)trade_ready_q=1;
        xil_printf("WS channel acknowledged: %s %s\r\n",ticker,t?"trade":"book");return 1;
    }
    if(eq(type,"unsubscribed"))return -5;
    if(!eq(type,"orderbook_snapshot")&&!eq(type,"orderbook_delta")&&!eq(type,"trade")){
        if(e.seq.p){
            uint64_t id,n;
            if(!unsigned_q(e.sid,&id) || !id || !unsigned_q(e.seq,&n))return -6;
            int t=id==sid_q[1];
            if(id!=sid_q[t] || !n || (seq_q[t] && n!=seq_q[t]+1))return -6;
            seq_q[t]=n;
        }
        return 1;
    }
    if(binary_ws)return -6;
    int accepted=accept_event(&e);
    if(accepted<0)return -10;
    if(!accepted){quote_clear();return -6;}
    return 1;
}
static int parse_ws(void) {
    if(!upgraded) return upgrade();
    if(trade_pending && !txlen){trade_pending=0;return subscribe_ws(1);}
    if(wirelen<2) return 0;
    unsigned char first=wire[wire_head],second=wire[wire_pos(1)];
    unsigned op=first&15,fin=first&128;
    if((first&112)||(second&128)) return -7;
    size_t n=second,k=2;
    if(n==127){
        if(wirelen<10)return 0;
        for(int j=2;j<6;j++)if(wire[wire_pos(j)])return -7;
        n=0;for(int j=6;j<10;j++)n=(n<<8)|wire[wire_pos(j)];
        if(n<65536)return -7;
        k=10;
    }else if(n==126) {
        if(wirelen<4) return 0;
        n=256U*wire[wire_pos(2)]+wire[wire_pos(3)];k=4;
        if(n<126)return -7;
    }
    if(n>=sizeof(message)||(op>=8 && (!fin||n>125))) return -7;
    if(wirelen<k+n) return 0;
    int result=1;
    if(op==8) {
        xil_printf("WS close %d\r\n",n>=2?wire[wire_pos(k)]*256+wire[wire_pos(k+1)]:0);
        return -8;
    } else if(op==9) {
        unsigned char ping[125];
        wire_copy(ping,k,n);result=frame(10,ping,n);
    } else if(op==1 || op==2 || op==0) {
        if((op && fragmented)||(!op && !fragmented)||(op==2 && !binary_ws)||
           msglen+n>=sizeof(message))return -7;
        if(op)fragmented=(int)op;
        wire_copy(message+msglen,k,n);msglen+=n;
        if(fin) {
            if(fragmented==2){
                int accepted=accept_sbe();
                if(accepted<0)result=-10;
                else if(!accepted){
                    xil_printf("WS SBE rejected template=%d len=%d\r\n",
                        msglen>=4?(int)le16_ws((unsigned char*)message+2):-1,(int)msglen);
                    quote_clear();result=-6;
                }
            }else{
                message[msglen]=0;result=handle_text();
            }
            fragmented=0;msglen=0;
        }
    } else if(op!=10) return -7;
    consume(k+n);return result;
}
static int service_ws(uint32_t now) {
    for(unsigned i=0;i<6;i++){
        if(waiting_q){
            size_t before=bytes_q;
            int done=pump_q();
            if(done<0)return -10;
            if(!done){
                if(bytes_q==before)break;
                continue;
            }
            ++updates;subscribed=dirty=1;
            monitor_tick(now);
        }else{
            int rc=parse_ws();
            if(rc<=0 || txlen)return rc;
        }
    }
    return 1;
}
#endif
