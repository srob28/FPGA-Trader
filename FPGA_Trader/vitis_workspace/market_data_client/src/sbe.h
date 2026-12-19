#ifndef KALSHI_SBE_H
#define KALSHI_SBE_H
#define SBE_PROTOCOL "kalshi.predictions.sbe.v1"

#include "paper_size.h"
#ifndef WS_RTL_SBE
#define WS_RTL_SBE 1
#endif
#if !WS_RTL_SBE
#include "legacy_sbe.h"
#endif
static int accept_sbe(void){
    const unsigned char *p=(const unsigned char *)message;
    if(msglen<8 || le16_ws(p+4)!=1 || le16_ws(p+6)!=1)return 0;
    unsigned block=le16_ws(p), tmpl=le16_ws(p+2);
    static const unsigned char required[]={0,57,75,83,68};
    if(!tmpl || tmpl>4 || block<required[tmpl] || 8U+block>msglen)return 0;
    size_t tail=8U+block,offset,len;
    unsigned kind,source=BOOK_EVENT_MS;
    uint64_t stamp;
    if(tmpl==1){
        kind=1; offset=tail;
        for(int side=0;side<2;side++){
            if(msglen-tail<6 || le16_ws(p+tail)!=10)return 0;
            uint32_t count=le32_ws(p+tail+2);
            tail+=6;
            if(count>9999 || 10U*count>msglen-tail)return 0;
            tail+=10U*count;
        }
        len=tail-offset;
        stamp=le64_ws(p+24); source=BOOK_SEND_MS;
    }else if(tmpl==4){
        kind=3; offset=40; len=19;
        stamp=le64_ws(p+48);
    }else{
        kind=2; offset=64; len=11;
        stamp=le64_ws(p+75);
        if(stamp==(1ULL<<63)){
            stamp=le64_ws(p+24); source=BOOK_SEND_MS;
        }
    }
    if(msglen-tail<4)return 0;
    uint32_t n=le32_ws(p+tail);
    tail+=4;
    if(n!=strlen(ticker) || n>msglen-tail || memcmp(p+tail,ticker,n))return 0;
    tail+=n;
    if(tmpl==3){
        if(msglen-tail<4 || le32_ws(p+tail)!=msglen-tail-4)return 0;
    }else if(tail!=msglen)return 0;
#if WS_RTL_SBE
    int rc=deliver_q(4U|kind,message+offset,len,le64_ws(p+8),le64_ws(p+16),stamp,source);
#else
    len=legacy_q_encode(kind,p+offset);
    if(!len)return 0;
    int rc=deliver_q(kind,legacy_fields,len,le64_ws(p+8),le64_ws(p+16),stamp,source);
#endif
    if(rc>0 && kind==2 && book_clock_q==BOOK_SEND_MS && source==BOOK_EVENT_MS){
        pending_stamp_q=le64_ws(p+24);
        pending_clock_q=BOOK_SEND_MS;
    }
    return rc;
}
#endif
