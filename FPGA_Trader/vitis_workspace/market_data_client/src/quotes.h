#ifndef QUOTES_H
#define QUOTES_H
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct { const char *p; size_t n; } token_t;
static const char *cur;
static unsigned rows;
static token_t quotes[10][5];
static const char *keys[] = {"ticker","yes_bid_dollars","yes_ask_dollars",
                             "no_bid_dollars","no_ask_dollars"};
static void ws(void) { while (*cur && strchr(" \t\r\n",*cur)) ++cur; }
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
    while (*cur && !strchr(" \r\n\t,]}",*cur)) ++cur;
    return cur != start;
}
static int read_row(void) {
    if (rows>=10 || !take('{')) return 0;
    token_t *q=quotes[rows];
    do {
        token_t k;
        if (!read_string(&k) || !take(':')) return 0;
        unsigned i=0;
        while (i<5 && !eq(k,keys[i])) ++i;
        if (i==5) { if (!skip_value(0)) return 0; continue; }
        ws();
        if (i && !strncmp(cur,"null",4)) { cur+=4; continue; }
        if (q[i].p || !read_string(&q[i]) || !q[i].n || q[i].n>63) return 0;
        for (size_t j=0;j<q[i].n;j++) {
            unsigned char c=(unsigned char)q[i].p[j];
            if (i ? (!isdigit(c) && c!='.') : (!isalnum(c) && !strchr("-_.",c)))
                return 0;
        }
    } while (take(','));
    if (!take('}') || !q[0].p) return 0;
    ++rows;
    return 1;
}
static int show_quotes(const char *json) {
    cur=json;
    rows=0;
    int found=0;
    memset(quotes,0,sizeof(quotes));
    if (!take('{')) return 0;
    do {
        token_t k;
        if (!read_string(&k) || !take(':')) return 0;
        if (!eq(k,"markets")) { if (!skip_value(0)) return 0; continue; }
        if (found || !take('[')) return 0;
        found=1;
        if (!take(']')) {
            do { if (!read_row()) return 0; } while (take(','));
            if (!take(']')) return 0;
        }
    } while (take(','));
    if (!take('}') || !found) return 0;
    ws();
    if (*cur) return 0;
    xil_printf("ticker,yes_bid_dollars,yes_ask_dollars,no_bid_dollars,no_ask_dollars\r\n");
    for (unsigned r=0;r<rows;r++) {
        char val[5][64];
        for (unsigned i=0;i<5;i++) {
            token_t t=quotes[r][i];
            if (!t.p) strcpy(val[i],"NA");
            else { memcpy(val[i],t.p,t.n); val[i][t.n]=0; }
        }
        xil_printf("%s,%s,%s,%s,%s\r\n",val[0],val[1],val[2],val[3],val[4]);
    }
    xil_printf("KALSHI DONE: %d markets\r\n",(int)rows);
    return 1;
}

enum { H_STATUS,H_HEADERS,H_LENGTH,H_CLOSE,H_SIZE,H_DATA,H_CR,H_LF,H_TRAILER };
static struct {
    int state, chunked, known, close_after, limited;
    size_t left, used, n, meta;
    char line[4096], body[256*1024+1];
} http_rx;
static void reset_http(void) {
    http_rx.state=H_STATUS;
    http_rx.chunked=http_rx.known=http_rx.close_after=http_rx.limited=0;
    http_rx.left=http_rx.used=http_rx.n=http_rx.meta=0;
}
static int finish_body(void) {
    http_rx.body[http_rx.used]=0;
    return 1;
}
static int http_block(const unsigned char *p, size_t len) {
    while (len--) {
        unsigned char c=*p++;
        if (!c) return -1;
        switch (http_rx.state) {
        case H_LENGTH: case H_CLOSE: case H_DATA:
            if (http_rx.used>=sizeof(http_rx.body)-1) return -2;
            http_rx.body[http_rx.used++]=(char)c;
            if (http_rx.state!=H_CLOSE && --http_rx.left==0) {
                if (http_rx.state==H_LENGTH) return len ? -1 : finish_body();
                http_rx.state=H_CR;
            }
            continue;
        case H_CR: if (c!='\r') return -1; http_rx.state=H_LF; continue;
        case H_LF: if (c!='\n') return -1; http_rx.state=H_SIZE; continue;
        }
        if (++http_rx.meta>65536) return -2;
        char *s=http_rx.line;
        if (c!='\n') {
            if (http_rx.n>=sizeof(http_rx.line)-1) return -2;
            s[http_rx.n++]=(char)c;
            continue;
        }
        if (!http_rx.n || s[http_rx.n-1]!='\r') return -1;
        s[http_rx.n-1]=0;
        http_rx.n=0;
        if (http_rx.state==H_STATUS) {
            if (strncmp(s,"HTTP/1.",7) || strlen(s)<12) return -1;
            s[12]=0;
            http_rx.close_after = s[7]!='1';
            http_rx.limited = !strcmp(s+8," 429");
            if (strcmp(s+8," 200")) xil_printf("Kalshi HTTP status: %s\r\n",s);
            if (strcmp(s+8," 200")) return -3;
            http_rx.state=H_HEADERS;
        } else if (http_rx.state==H_HEADERS) {
            if (!*s) {
                if (http_rx.chunked && http_rx.known) return -1;
                http_rx.state=http_rx.chunked ? H_SIZE : http_rx.known ? H_LENGTH : H_CLOSE;
                continue;
            }
            for (char *q=s;*q;q++) *q=(char)tolower((unsigned char)*q);
            char *v=strchr(s,':');
            if (!v) return -1;
            *v++=0;
            while (*v==' ' || *v=='\t') ++v;
            if (!strcmp(s,"connection") && strstr(v,"close")) http_rx.close_after=1;
            if (!strcmp(s,"content-length")) {
                char *end;
                unsigned long size=strtoul(v,&end,10);
                if (*end || !size || size>=sizeof(http_rx.body) || http_rx.known) return -2;
                http_rx.known=1; http_rx.left=size;
            } else if (!strcmp(s,"transfer-encoding")) {
                if (strcmp(v,"chunked")) return -4;
                http_rx.chunked=1;
            } else if (!strcmp(s,"content-encoding") && strcmp(v,"identity")) return -4;
        } else if (http_rx.state==H_SIZE) {
            char *end;
            unsigned long size=strtoul(s,&end,16);
            if (s==end || (*end && *end!=';') || size>=sizeof(http_rx.body)-http_rx.used) return -2;
            http_rx.left=size;
            http_rx.state=size ? H_DATA : H_TRAILER;
        } else if (http_rx.state==H_TRAILER && !*s) return len ? -1 : finish_body();
    }
    return 0;
}
#endif
