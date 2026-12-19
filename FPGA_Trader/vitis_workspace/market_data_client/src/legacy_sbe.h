static char legacy_fields[40*20000+128];
static char *legacy_q_num(char *dst,const unsigned char *p){
    uint64_t value=le64_ws(p);
    if(value>>63){*dst++='-';value=0ULL-value;}
    char digits[24],*end=digits+sizeof digits,*s=end;
    while(value>0xffffffffU){
        *--s=(char)('0'+value%10U);
        value/=10U;
    }
    uint32_t v=(uint32_t)value;
    do {
        *--s=(char)('0'+v%10U);
        v/=10U;
    }while(v || end-s<3);
    while(s<end){
        if(end-s==2)*dst++='.';
        *dst++=*s++;
    }
    return dst;
}
static char *legacy_q_price(char *dst,const unsigned char *p){
    unsigned v=le16_ws(p);
    dst[0]=(char)('0'+v/10000);dst[1]='.';
    for(int n=5;n>=2;n--){dst[n]=(char)('0'+v%10);v/=10;}
    return dst+6;
}
static size_t legacy_q_encode(unsigned kind,const unsigned char *src){
    char *d=legacy_fields;
#define PUT_Q(text) do{memcpy(d,text,sizeof(text)-1);d+=sizeof(text)-1;}while(0)
    if(kind==1){
        for(unsigned side=0;side<2;side++){
            if(side){PUT_Q(",\"no_dollars_fp\":[");}
            else{PUT_Q("{\"yes_dollars_fp\":[");}
            unsigned count=le32_ws(src+2);
            src+=6;
            for(unsigned i=0;i<count;i++,src+=10){
                if(i)*d++=',';
                PUT_Q("[\"");d=legacy_q_price(d,src);
                PUT_Q("\",\"");d=legacy_q_num(d,src+2);PUT_Q("\"]");
            }
            *d++=']';
        }
    }else{
        unsigned side=src[kind==2?10:18];
        if(side!=1 && side!=2)return 0;
        if(kind==2){
            PUT_Q("{\"price_dollars\":\"");d=legacy_q_price(d,src);
            PUT_Q("\",\"delta_fp\":\"");d=legacy_q_num(d,src+2);
            PUT_Q("\",\"side\":\"");
        }else{
            PUT_Q("{\"count_fp\":\"");d=legacy_q_num(d,src);
            PUT_Q("\",\"taker_side\":\"");
        }
        if(side==1){PUT_Q("yes\"");}else{PUT_Q("no\"");}
    }
    *d++='}';
#undef PUT_Q
    return (size_t)(d-legacy_fields);
}
