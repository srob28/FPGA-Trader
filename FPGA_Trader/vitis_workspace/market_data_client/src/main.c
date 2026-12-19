/*
 * Copyright (C) 2009 - 2022 Xilinx, Inc.
 * Copyright (C) 2022 - 2024 Advanced Micro Devices, Inc.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary format must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
 * SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
 * OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
 * IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
 * OF SUCH DAMAGE.
 */

#include <stdio.h>
#include <stdint.h>
#include "root_ca.h"
#include "mbedtls/x509_crt.h"
#include "xuartlite_l.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include <string.h>
#include "xparameters.h"
#include "netif/xadapter.h"
#include "netif/xemacliteif.h"
#include "xtmrctr_l.h"
#include "platform.h"
#include "platform_config.h"
#include "xil_printf.h"
#include "xil_cache.h"
#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/stats.h"
#include "lwip/pbuf.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/dhcp.h"
#include "mbedtls/ssl.h"
#include "mbedtls/gcm.h"
#include "mbedtls/platform_time.h"

#if LWIP_IPV6 || !LWIP_DNS || !LWIP_DHCP
#error "Use the IPv4 BSP with DHCP and DNS enabled."
#endif

extern volatile int dhcp_timoutcntr;
extern volatile int TcpFastTmrFlag, TcpSlowTmrFlag;
void tcp_fasttmr(void);
void tcp_slowtmr(void);
static struct netif server_netif;
struct netif *echo_netif;

#define TEST_HOST "external-api-ws.kalshi.com"
static ip_addr_t destination;
static int have_ip, seed_ready, resolving;
static uint32_t dns_attempt;
static mbedtls_x509_crt root;
static mbedtls_ctr_drbg_context rng;

static void dns_result(const char *name, const ip_addr_t *address, void *arg)
{
    (void)arg;
    resolving=0;
    if (!address) {
        xil_printf("DNS FAILED: %s\r\n", name);
        return;
    }
    xil_printf("DNS SUCCESS: %s -> %s\r\n", name, ipaddr_ntoa(address));
    destination = *address;
    have_ip = 1;
}

static void start_dns_test(void)
{
    dns_attempt=(uint32_t)mbedtls_ms_time();
    ip_addr_t resolved;
    if (ip_addr_isany(dns_getserver(0))) dns_setserver(0, &echo_netif->gw);
    if (ip_addr_isany(dns_getserver(0))) {
        xil_printf("No DNS server or gateway\r\n");
        return;
    }
    xil_printf("DNS server: %s\r\n", ipaddr_ntoa(dns_getserver(0)));
    xil_printf("Resolving " TEST_HOST "...\r\n");
    err_t err = dns_gethostbyname(TEST_HOST, &resolved, dns_result, NULL);
    if (err == ERR_OK) dns_result(TEST_HOST, &resolved, NULL);
    else if (err == ERR_INPROGRESS) resolving=1;
    else xil_printf("DNS start error: %d\r\n", (int)err);
}

#if !defined(MBEDTLS_PLATFORM_TIME_ALT) || !defined(MBEDTLS_HAVE_TIME_DATE)
#error "Install the UTC fpga_tls_config.h and clean rebuild the application."
#endif
static uint32_t base_sec, base_ms;

static mbedtls_time_t utc_now(mbedtls_time_t *out)
{
    uint32_t elapsed = (uint32_t)mbedtls_ms_time() - base_ms;
    mbedtls_time_t t = (mbedtls_time_t)(base_sec + elapsed / 1000U);
    if (out) *out = t;
    return t;
}

static int check_root(uint32_t seconds)
{
    unsigned char digest[32];
    mbedtls_x509_time dt;
    base_sec = seconds;
    base_ms = (uint32_t)mbedtls_ms_time();
    if (mbedtls_platform_set_time(utc_now) != 0 ||
        mbedtls_x509_time_gmtime(mbedtls_time(NULL), &dt) != 0) {
        xil_printf("CHECK FAIL: UTC conversion\r\n");
        return -1;
    }
    xil_printf("UTC: %04d-%02d-%02d %02d:%02d:%02d\r\n",
               dt.year, dt.mon, dt.day, dt.hour, dt.min, dt.sec);
    if (mbedtls_sha256(root_ca_der, root_ca_der_len, digest, 0) ||
        memcmp(digest, root_ca_hash, sizeof(digest))) {
        xil_printf("CHECK FAIL: unexpected root_ca.h fingerprint\r\n");
        return -1;
    }
    mbedtls_x509_crt_init(&root);
    int rc = mbedtls_x509_crt_parse_der(&root, root_ca_der, root_ca_der_len);
    if (rc) {
        xil_printf("CHECK FAIL: root parse %d\r\n", rc);
    } else if (mbedtls_x509_time_is_future(&root.valid_from) ||
               mbedtls_x509_time_is_past(&root.valid_to)) {
        xil_printf("CHECK FAIL: root outside validity period\r\n");
        rc = -1;
    } else {
        xil_printf("ROOT PASS: Kalshi trust anchor, %d bytes\r\n",
                   (int)root_ca_der_len);
    }
    if (rc) mbedtls_x509_crt_free(&root);
    return rc;
}

enum { SEED_BYTES = 48, BODY_BYTES = SEED_BYTES + 4, FRAME_BYTES = BODY_BYTES + 32 };
struct seed_input {
    unsigned char data[FRAME_BYTES];
    int consumed;
};

static int take_seed(void *arg, unsigned char *out, size_t n)
{
    struct seed_input *in = arg;
    if (in->consumed || n != SEED_BYTES)
        return MBEDTLS_ERR_CTR_DRBG_ENTROPY_SOURCE_FAILED;
    memcpy(out, in->data, n);
    in->consumed = 1;
    mbedtls_platform_zeroize(in->data, SEED_BYTES);
    return 0;
}

static int test_rng(struct seed_input *in)
{
    unsigned char sample[32];
    static const unsigned char label[] = "Nexys4DDR-UART-test";
    mbedtls_ctr_drbg_init(&rng);
    mbedtls_ctr_drbg_set_entropy_len(&rng, SEED_BYTES);
    int rc = mbedtls_ctr_drbg_set_nonce_len(&rng, 0);
    if (!rc) rc = mbedtls_ctr_drbg_seed(&rng, take_seed, in, label, sizeof(label)-1);
    if (!rc) rc = mbedtls_ctr_drbg_random(&rng, sample, sizeof(sample));
    mbedtls_platform_zeroize(sample, sizeof(sample));
    if (rc) mbedtls_ctr_drbg_free(&rng);
    return rc;
}

static void poll_seed(void)
{
    static struct seed_input input;
    static unsigned pos, last, ready;
    static int done, announced;
    static const unsigned char magic[] = {'S','D','0','2'};
    if (done) return;
    unsigned now = (unsigned)mbedtls_ms_time();
    if (pos && now - last >= 3000U) {
        mbedtls_platform_zeroize(&input, sizeof(input));
        pos = 0;
        xil_printf("SEED RETRY: incomplete frame\r\n");
    }
    if (!pos && (!announced || now - ready >= 3000U)) {
        announced = 1;
        ready = now;
        xil_printf("SEED READY SD02\r\n");
    }
    for (int i = 0; i < 16; i++) {
        if (XUartLite_IsReceiveEmpty(XPAR_AXI_UARTLITE_0_BASEADDR)) break;
        unsigned char b = XUartLite_RecvByte(XPAR_AXI_UARTLITE_0_BASEADDR);
        last = now;
        if (pos < sizeof(magic)) {
            pos = (b == magic[pos]) ? pos + 1 : (unsigned)(b == magic[0]);
            continue;
        }
        input.data[pos - sizeof(magic)] = b;
        if (++pos != sizeof(magic) + FRAME_BYTES) continue;
        pos = 0;
        unsigned char hash[32];
        int rc = mbedtls_sha256(input.data, BODY_BYTES, hash, 0);
        int valid = !rc && !memcmp(hash, input.data + BODY_BYTES, sizeof(hash));
        mbedtls_platform_zeroize(hash, sizeof(hash));
        unsigned different = 0;
        for (unsigned j = 1; j < SEED_BYTES; j++)
            different |= input.data[j] ^ input.data[0];
        if (!valid || !different) {
            mbedtls_platform_zeroize(&input, sizeof(input));
            xil_printf("SEED RETRY: invalid frame\r\n");
            return;
        }
        uint32_t seconds = 0;
        for (unsigned j = 0; j < 4; ++j)
            seconds |= (uint32_t)input.data[SEED_BYTES + j] << (8U * j);
        if (seconds < 1735689600U || seconds >= 2145916800U) {
            mbedtls_platform_zeroize(&input, sizeof(input));
            done = 1;
            xil_printf("CHECK FAIL: expected PC clock in 2025-2037\r\n");
            return;
        }
        rc = test_rng(&input);
        mbedtls_platform_zeroize(&input, sizeof(input));
        done = 1;
        if (rc) xil_printf("RNG FAIL: %d\r\n", rc);
        else {
            xil_printf("RNG PASS: CTR_DRBG seeded, generated 32 bytes\r\n");
            if (check_root(seconds) == 0) {
                xil_printf("CHECK PASS: seed + UTC + root certificate\r\n");
                seed_ready = 1;
            } else mbedtls_ctr_drbg_free(&rng);
        }
        return;
    }
}

static mbedtls_ssl_context tls;
static mbedtls_ssl_config conf;
static struct tcp_pcb *peer;
static enum { HTTPS_WAIT_INPUT, HTTPS_CONNECTING, HTTPS_HANDSHAKE, SIGNING, STREAM, HTTPS_CLOSING, HTTPS_BACKOFF } phase;
static uint32_t started, retry_ms;
static unsigned backoff=2000U;
static int stop;
static int fin_seen, net_error, read_needs_write;
static unsigned char rx[128U * 1024U];
static size_t head, pending, sent;

static struct {
    uint32_t since, tcp_base, plain, tls_us, longest_us;
    unsigned mac_peak, encrypted_peak, refused;
    STAT_COUNTER drops, tcp_drops, checksums;
} net_meter;
static pq_queue_t *mac_rx;

static uint32_t stream_us(void)
{
    uint32_t ms,counter;
    do {
        ms=(uint32_t)mbedtls_ms_time();
        counter=XTmrCtr_GetTimerCounterReg(XPAR_AXI_TIMER_0_BASEADDR,0);
    } while(ms!=(uint32_t)mbedtls_ms_time());
    return (ms+50U)*1000U - counter/(XPAR_AXI_TIMER_0_CLOCK_FREQUENCY/1000000U);
}

static unsigned queued_bytes, ack_bytes, received_bytes, max_call_ms;
static void reset_net_meter(uint32_t now)
{
    memset(&net_meter,0,sizeof net_meter);
    net_meter.since=now;
    net_meter.tcp_base=received_bytes;
    net_meter.drops=lwip_stats.link.drop;
    net_meter.tcp_drops=lwip_stats.tcp.drop;
    net_meter.checksums=lwip_stats.tcp.chkerr;
}
static void report_net_meter(uint32_t now)
{
    xil_printf("NET ms=%d tcp_B=%d plain_B=%d mac_peak=%d enc_peak=%d full=%d link_drop=%d tcp_drop=%d csum=%d tls_ms=%d max_us=%d\r\n",
        (int)(now-net_meter.since),(int)(received_bytes-net_meter.tcp_base),
        (int)net_meter.plain,(int)net_meter.mac_peak,(int)net_meter.encrypted_peak,
        (int)net_meter.refused,(int)(STAT_COUNTER)(lwip_stats.link.drop-net_meter.drops),
        (int)(STAT_COUNTER)(lwip_stats.tcp.drop-net_meter.tcp_drops),
        (int)(STAT_COUNTER)(lwip_stats.tcp.chkerr-net_meter.checksums),
        (int)(net_meter.tls_us/1000U),(int)net_meter.longest_us);
    reset_net_meter(now);
}
static int last_ssl_rc, output_rc;
static const char *error_site = "none";
static struct event_entry {
    const char *label;
    unsigned ms, value;
} events[48];
static unsigned event_count;
static unsigned elapsed_ms(void)
{
    return (uint32_t)mbedtls_ms_time() - started;
}
static void note_event(const char *label, unsigned value)
{
    if (phase > HTTPS_HANDSHAKE) return;
    if (event_count < sizeof(events)/sizeof(events[0])) {
        struct event_entry *e = &events[event_count++];
        e->label = label;
        e->ms = elapsed_ms();
        e->value = value;
    }
}
static void dump_trace(void)
{
    unsigned end_ms = elapsed_ms();
    for (unsigned i = 0; i < event_count; i++)
        xil_printf("TLS +%d ms %s %d\r\n", (int)events[i].ms,
                   events[i].label, (int)events[i].value);
    event_count = 0;
    xil_printf("TLS total=%d ms queued=%d acked=%d rx=%d pending=%d\r\n",
               (int)end_ms, (int)queued_bytes, (int)ack_bytes,
               (int)received_bytes, (int)pending);
    xil_printf("TLS longest call=%d ms last_rc=%d output_rc=%d error_site=%s\r\n",
               (int)max_call_ms, last_ssl_rc, output_rc, error_site);
}
static err_t on_tls_ack(void *arg, struct tcp_pcb *pcb, u16_t n)
{
    (void)arg; (void)pcb;
    ack_bytes += n;
    note_event("acked", n);
    return ERR_OK;
}

static void net_failed(void *arg, err_t err)
{
    (void)arg;
    error_site = "tcp_err";
    peer = NULL;
    net_error = err;
}

static err_t net_up(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK) { error_site = "connect"; net_error = err; }
    else {
        phase = HTTPS_HANDSHAKE;
        note_event("connected port", 443);
        xil_printf("TCP connected: " TEST_HOST ":443 wnd=%d mss=%d\r\n",
                   (int)pcb->rcv_wnd,(int)pcb->mss);
    }
    return ERR_OK;
}

static err_t encrypted_input(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg;
    if (err != ERR_OK) { error_site = "receive"; net_error = err; }
    if (!p) {
        note_event("FIN", 0);
        fin_seen = 1;
        return ERR_OK;
    }
    size_t len = p->tot_len;
    if (len > sizeof(rx) - pending) {
        ++net_meter.refused;
        return ERR_MEM;
    }
    size_t tail = (head + pending) % sizeof(rx);
    size_t first = sizeof(rx) - tail;
    if (first > len) first = len;
    if (pbuf_copy_partial(p, rx + tail, (u16_t)first, 0) != first ||
        (first < len && pbuf_copy_partial(p, rx, (u16_t)(len-first), (u16_t)first) != len-first))
        net_error = ERR_BUF;
    else {
        received_bytes += len;
        note_event("received", len);
        pending += len;
        if(pending>net_meter.encrypted_peak)net_meter.encrypted_peak=pending;
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static int tls_recv(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    if (!pending) return fin_seen ? 0 : MBEDTLS_ERR_SSL_WANT_READ;
    if (len > pending) len = pending;
    if (len > sizeof(rx)-head) len = sizeof(rx)-head;
    memcpy(out, rx + head, len);
    pending -= len;
    head = (head + len) % sizeof(rx);
    return (int)len;
}

static int tls_send(void *ctx, const unsigned char *buf, size_t len)
{
    (void)ctx;
    if (!peer) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    size_t avail = tcp_sndbuf(peer);
    if (len > avail) len = avail;
    if (len > 1024) len = 1024;
    if (!len) return MBEDTLS_ERR_SSL_WANT_WRITE;
    err_t err = tcp_write(peer, buf, (u16_t)len, TCP_WRITE_FLAG_COPY);
    if (err == ERR_MEM) return MBEDTLS_ERR_SSL_WANT_WRITE;
    if (err != ERR_OK) {
        error_site = "tcp_write";
        net_error = err;
        return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    }
    queued_bytes += len;
    note_event("queued", len);
    err_t output_status = tcp_output(peer);
    if (output_status != ERR_OK) output_rc = output_status;
    return (int)len;
}

#include "ws.h"
static void finish_tls(unsigned delay)
{
    quote_clear();
    if (peer) {
        tcp_sent(peer, NULL);
        tcp_err(peer, NULL);
        tcp_recv(peer, NULL);
        if (phase != HTTPS_CLOSING || tcp_close(peer) != ERR_OK) tcp_abort(peer);
        peer = NULL;
    }
    phase = HTTPS_BACKOFF;
    have_ip=0;
    retry_ms=delay;
    started=(uint32_t)mbedtls_ms_time();
    xil_printf("Reconnect in %d ms\r\n",(int)delay);
    mbedtls_ssl_free(&tls);
    mbedtls_ssl_config_free(&conf);
}

static void https_fail(const char *stage, int rc)
{
    if (phase<=HTTPS_HANDSHAKE) dump_trace();
    if (phase==STREAM) report_net_meter((uint32_t)mbedtls_ms_time());
    xil_printf("HTTPS retry: %s rc=%d\r\n", stage, rc);
    finish_tls(limited ? 60000U : backoff);
    backoff=backoff>=30000U ? 60000U : backoff*2U;
}

static void start_tls(void)
{
    started = (uint32_t)mbedtls_ms_time();
    reset_ws();
    head=pending=sent=0;
    net_error=fin_seen=read_needs_write=last_ssl_rc=output_rc=0;
    event_count=queued_bytes=ack_bytes=received_bytes=max_call_ms=0;
    error_site="none";

    mbedtls_ssl_init(&tls);
    mbedtls_ssl_config_init(&conf);
    int rc = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                  MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc) { https_fail("defaults", rc); return; }
    mbedtls_ssl_conf_max_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &root, NULL);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &rng);
    rc = mbedtls_ssl_setup(&tls, &conf);
    if (rc) { https_fail("setup", rc); return; }
    rc = mbedtls_ssl_set_hostname(&tls, TEST_HOST);
    if (rc) { https_fail("hostname", rc); return; }
    mbedtls_ssl_set_bio(&tls, &tls, tls_send, tls_recv, NULL);
    peer = tcp_new();
    if (!peer) { https_fail("tcp_new", ERR_MEM); return; }
    tcp_sent(peer, on_tls_ack);
    tcp_err(peer, net_failed);
    tcp_recv(peer, encrypted_input);
    phase = HTTPS_CONNECTING;
    xil_printf("Kalshi: connecting to " TEST_HOST ":443\r\n");
    rc = tcp_connect(peer, &destination, 443, net_up);
    if (rc) https_fail("tcp_connect", rc);
}

static int retry_tls(int rc)
{
    return rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE;
}

static void uart_ws(void) {
    for(int i=0;i<16 && !XUartLite_IsReceiveEmpty(XPAR_AXI_UARTLITE_0_BASEADDR);i++) {
        unsigned char c=XUartLite_RecvByte(XPAR_AXI_UARTLITE_0_BASEADDR);
        if(c==3) { stop=1;return; }
        if(phase!=SIGNING) continue;
        if(c=='\n') {
            auth_line[authlen]=0;
            if(!strncmp(auth_line,"PAPER2|",7) || !strncmp(auth_line,"PAPER1|",7)){
                budget_line_q(auth_line);
                mbedtls_platform_zeroize(auth_line,sizeof(auth_line));authlen=0;
                continue;
            }
            int ready=make_upgrade();
            mbedtls_platform_zeroize(auth_line,sizeof(auth_line));authlen=0;
            if(ready) {
                apply_budget_q();
                xil_printf("PAPER LIMIT %s units=%d sizing=depth max_contracts=%d\r\n",ticker,(int)order_limit_q,(int)PAPER_MAX_QTY_Q);
                phase=STREAM;
                started=last_rx=(uint32_t)mbedtls_ms_time();
                reset_net_meter(started);
            } else xil_printf("WS invalid serial packet; retrying\r\n");
            return;
        }
        if(authlen+1<sizeof(auth_line)) auth_line[authlen++]=(char)c;
    }
}
static void stream_step(uint32_t now) {
    if(now-net_meter.since>=10000U)report_net_meter(now);
    if((uint32_t)utc_now(NULL)>=expiry) {
        xil_printf("WS rollover; selecting next BTC contract\r\n");
        phase=HTTPS_CLOSING;finish_tls(1000U);return;
    }
    if(now-last_rx>35000U || (!subscribed && now-started>15000U)) {
        https_fail("stream timeout",0);return;
    }
    if(txlen) {
        int n=mbedtls_ssl_write(&tls,tx+sent,txlen-sent);
        if(retry_tls(n)) return;
        if(n<=0) { https_fail("WS write",n);return; }
        sent+=(size_t)n;
        if(sent==txlen) { mbedtls_platform_zeroize(tx,txlen);sent=txlen=0; }
        return;
    }
    int rc=service_ws(now);
    if(subscribed)backoff=2000U;
    if(rc==-10){stop=1;return;}
    if(rc==-9) {xil_printf("WS AUTH FAILED: check production key and PC UTC\r\n");stop=1;return;}
    if(rc<0) {https_fail("WS protocol",rc);return;}
    if(txlen)return;
    if(!pending && !fin_seen && !read_needs_write && !mbedtls_ssl_check_pending(&tls))return;
    size_t room=wire_room();
    if(!room){
        if(!rc)https_fail("WS buffer full",0);
        return;
    }
    uint32_t before=stream_us();
    rc=mbedtls_ssl_read(&tls,wire+wire_pos(wirelen),room>16384?16384:room);
    read_needs_write=(rc==MBEDTLS_ERR_SSL_WANT_WRITE);
    uint32_t duration=stream_us()-before;
    net_meter.tls_us+=duration;
    if(duration>net_meter.longest_us)net_meter.longest_us=duration;
    if(retry_tls(rc)) {monitor_tick(now);return;}
    if(rc<=0) {https_fail("WS read",rc);return;}
    last_rx=now;wirelen+=(size_t)rc;
    net_meter.plain+=(unsigned)rc;
    if(wirelen>wire_peak)wire_peak=wirelen;
}
static void poll_https(void)
{
    uint32_t now=(uint32_t)mbedtls_ms_time();
    if (phase==HTTPS_BACKOFF) {
        if (now-started < retry_ms) return;
        phase=HTTPS_WAIT_INPUT;
        start_dns_test();
        return;
    }
    if (phase==HTTPS_WAIT_INPUT) {
        if (seed_ready && have_ip) start_tls();
        else if (!have_ip && !resolving && now-dns_attempt>=15000U) start_dns_test();
        return;
    }
    if (net_error) { https_fail("TCP",net_error); return; }
    if(phase==STREAM) {stream_step(now);return;}
    if(phase==SIGNING) {
        if(fin_seen || now-started>30000U) {https_fail("sign timeout",0);return;}
        if(now-last_sign>=7000U) {
            authlen=0;last_sign=now;xil_printf("WS SIGN\r\n");
        }
        return;
    }
    if(now-started>30000U) {https_fail("connect timeout",0);return;}
    int rc;
    if (phase == HTTPS_HANDSHAKE) {
        unsigned before = elapsed_ms();
        rc = mbedtls_ssl_handshake(&tls);
        unsigned duration = elapsed_ms() - before;
        if (duration > max_call_ms) max_call_ms = duration;
        if (duration >= 100U) note_event("handshake call ms", duration);
        last_ssl_rc = rc;
        if (retry_tls(rc)) return;
        uint32_t flags = mbedtls_ssl_get_verify_result(&tls);
        if (rc || flags) {
            xil_printf("Certificate flags: 0x%08x\r\n", (unsigned)flags);
            https_fail("handshake", rc);
            return;
        }
        dump_trace();
        xil_printf("TLS PASS: %s, " TEST_HOST " verified %s\r\n",
                   mbedtls_ssl_get_version(&tls),mbedtls_ssl_get_ciphersuite(&tls));
        started=last_sign=(uint32_t)mbedtls_ms_time();
        phase=SIGNING;xil_printf("WS SIGN\r\n");
    }
}

int main(void)
{
    ip_addr_t ipaddr = {0}, netmask = {0}, gw = {0};
    unsigned char mac[] = {0x00,0x0a,0x35,0x00,0x01,0x02};
    unsigned dns_ms = 0;
    echo_netif = &server_netif;
    init_platform();
    quote_clear();
    if(QSTATUS()!=0x15452U) {xil_printf("Load PaperRTL bitstream first.\r\n");return 1;}
    if(mbedtls_gcm_self_test(0)!=0){
        xil_printf("CHECK FAIL: AES-GCM self-test\r\n");
        return 1;
    }
    xil_printf("GCM PASS table=%d rx_KiB=%d\r\n",MBEDTLS_GCM_HTABLE_SIZE,(int)(sizeof rx/1024U));
    mbedtls_ms_time_t tls_start_ms = mbedtls_ms_time();
    xil_printf("\r\n--- Kalshi read-only KXBTC15M PaperRTL | SIMULATED entries only ---\r\n");
    lwip_init();
    if (!xemac_add(echo_netif, &ipaddr, &netmask, &gw, mac, PLATFORM_EMAC_BASEADDR)) {
        xil_printf("Error adding network interface\r\n");
        return -1;
    }
    netif_set_default(echo_netif);
    struct xemac_s *adapter=(struct xemac_s *)echo_netif->state;
    if(adapter->type==xemac_type_xps_emaclite)
        mac_rx=((xemacliteif_s *)adapter->state)->recv_q;
#ifndef SDT
    platform_enable_interrupts();
#endif
    netif_set_up(echo_netif);
    dhcp_timoutcntr = 240;
    if (dhcp_start(echo_netif) != ERR_OK) {
        xil_printf("DHCP start failed\r\n");
        return -1;
    }
    while (!echo_netif->ip_addr.addr) {
        xemacif_input(echo_netif);
        if (dhcp_timoutcntr <= 0 && !echo_netif->ip_addr.addr) {
            xil_printf("Still waiting for DHCP; check Ethernet cable/router\r\n");
            dhcp_timoutcntr = 240;
        }
    }
    xil_printf("Board IP: %s\r\n", ipaddr_ntoa(&echo_netif->ip_addr));
    xil_printf("Netmask : %s\r\n", ipaddr_ntoa(&echo_netif->netmask));
    xil_printf("Gateway : %s\r\n", ipaddr_ntoa(&echo_netif->gw));
    xil_printf("Network setup: %d ms\r\n",(int)(mbedtls_ms_time()-tls_start_ms));
    start_dns_test();

    while (1) {
        if (TcpFastTmrFlag) {
            TcpFastTmrFlag = 0;
            tcp_fasttmr();
        }
        if (TcpSlowTmrFlag) {
            TcpSlowTmrFlag = 0;
            tcp_slowtmr();
            dns_ms += 500;
            if (dns_ms >= DNS_TMR_INTERVAL) {
                dns_ms -= DNS_TMR_INTERVAL;
                dns_tmr();
            }
        }
        unsigned budget=1;
        if(phase==STREAM && mac_rx){
            unsigned depth=(unsigned)pq_qlength(mac_rx);
            if(depth>net_meter.mac_peak)net_meter.mac_peak=depth;
            if(depth>1)budget=depth>4 ? 4 : depth;
        }
        for(unsigned i=0;i<budget;i++)if(xemacif_input(echo_netif)<=0)break;
        poll_seed();
        if(seed_ready) uart_ws();
        if(stop) {
            quote_clear();
            if (phase!=HTTPS_BACKOFF && phase!=HTTPS_WAIT_INPUT) {
                if (peer) {
                    tcp_err(peer,NULL);
                    tcp_recv(peer,NULL);
                    tcp_sent(peer,NULL);
                    tcp_abort(peer);
                    peer=NULL;
                }
                mbedtls_ssl_free(&tls);
                mbedtls_ssl_config_free(&conf);
            }
            mbedtls_ctr_drbg_free(&rng);
            mbedtls_x509_crt_free(&root);
            xil_printf("WS STOPPED\r\n");
            return 0;
        }
        poll_https();
    }
}
