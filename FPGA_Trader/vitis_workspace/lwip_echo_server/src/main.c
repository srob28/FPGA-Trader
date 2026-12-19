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
#include "platform.h"
#include "platform_config.h"
#include "xil_printf.h"
#include "xil_cache.h"
#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/pbuf.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/dhcp.h"
#include "mbedtls/ssl.h"
#include "mbedtls/platform_time.h"

#if LWIP_IPV6 || !LWIP_DNS || !LWIP_DHCP
#error "Use the IPv4 BSP with DHCP and DNS enabled."
#endif

extern volatile int dhcp_timoutcntr;
extern volatile int TcpFastTmrFlag, TcpSlowTmrFlag;
void tcp_fasttmr(void);
void tcp_slowtmr(void);
int start_application(void);
int transfer_data(void);
static struct netif server_netif;
struct netif *echo_netif;

#define TEST_HOST "example.com"
static const char request[] =
    "GET / HTTP/1.1\r\nHost: " TEST_HOST "\r\n"
    "Connection: close\r\nAccept: */*\r\n\r\n";

static struct tcp_pcb *client;
static unsigned ticks;
static char line[128];
static unsigned used;
static int status_done;

static void failed(void *arg, err_t err)
{
    (void)arg;
    client = NULL;
    xil_printf("HTTP TCP error: %d\r\n", (int)err);
}

static err_t cancel_request(struct tcp_pcb *pcb)
{
    tcp_err(pcb, NULL);
    client = NULL;
    tcp_abort(pcb);
    return ERR_ABRT;
}

static err_t receive_http(void *arg, struct tcp_pcb *pcb,
                          struct pbuf *p, err_t err)
{
    (void)arg;
    if (err != ERR_OK) {
        if (p) pbuf_free(p);
        xil_printf("HTTP receive error: %d\r\n", (int)err);
        return cancel_request(pcb);
    }
    if (!p) {
        if (!status_done) xil_printf("Closed before HTTP status line\r\n");
        tcp_recv(pcb, NULL);
        tcp_err(pcb, NULL);
        client = NULL;
        if (tcp_close(pcb) != ERR_OK) return cancel_request(pcb);
        return ERR_OK;
    }

    for (struct pbuf *q = p; q && !status_done; q = q->next) {
        const unsigned char *s = q->payload;
        for (unsigned i = 0; i < q->len; ++i) {
            if (s[i] == '\n') {
                line[used] = 0;
                status_done = 1;
                if (used >= 12 && !memcmp(line, "HTTP/1.", 7) &&
                    (line[7] == '0' || line[7] == '1') && line[8] == ' ' &&
                    line[9] >= '1' && line[9] <= '5' &&
                    line[10] >= '0' && line[10] <= '9' &&
                    line[11] >= '0' && line[11] <= '9' &&
                    (used == 12 || line[12] == ' ')) {
                    xil_printf("HTTP response: %s\r\n", line);
                } else {
                    xil_printf("Unexpected response (no HTTP status)\r\n");
                }
                break;
            }
            if (s[i] == '\r') continue;
            if (used == sizeof(line) - 1) {
                xil_printf("HTTP status line too long\r\n");
                status_done = 1;
                break;
            }
            line[used++] = (s[i] >= 32 && s[i] <= 126) ? (char)s[i] : '?';
        }
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static err_t connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err == ERR_OK) {
        xil_printf("TCP connected: " TEST_HOST ":80\r\n");
        err = tcp_write(pcb, request, sizeof(request)-1, TCP_WRITE_FLAG_COPY);
        if (err == ERR_OK) err = tcp_output(pcb);
    }
    if (err != ERR_OK) {
        xil_printf("HTTP connect/send error: %d\r\n", (int)err);
        return cancel_request(pcb);
    }
    xil_printf("Sent GET /\r\n");
    return ERR_OK;
}

static ip_addr_t destination;
static int have_ip, seed_ready;
static mbedtls_x509_crt root;
static mbedtls_ctr_drbg_context rng;

static void dns_result(const char *name, const ip_addr_t *address, void *arg)
{
    (void)arg;
    if (!address) {
        xil_printf("DNS FAILED: %s\r\n", name);
        return;
    }
    xil_printf("DNS SUCCESS: %s -> %s\r\n", name, ipaddr_ntoa(address));
    destination = *address;
    have_ip = 1;
    client = tcp_new();
    if (!client) {
        xil_printf("Cannot allocate TCP client\r\n");
        return;
    }
    ticks = used = status_done = 0;
    tcp_err(client, failed);
    tcp_recv(client, receive_http);
    err_t err = tcp_connect(client, address, 80, connected);
    if (err != ERR_OK) {
        xil_printf("TCP connect failed: %d\r\n", (int)err);
        cancel_request(client);
    }
}

static void start_dns_test(void)
{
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
    else if (err != ERR_INPROGRESS) xil_printf("DNS start error: %d\r\n", (int)err);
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
    static const unsigned char expected[32] = {0xc3,0x2f,0xfd,0x9f,0x46,0xf9,0x36,0xd1,0x6c,0x36,0x73,0x99,0x09,0x59,0x43,0x4b,0x9a,0xd6,0x0a,0xaf,0xbb,0x9e,0x7c,0xf3,0x36,0x54,0xf1,0x44,0xcc,0x1b,0xa1,0x43};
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
        memcmp(digest, expected, sizeof(expected))) {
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
        xil_printf("ROOT PASS: SSL.com TLS ECC Root CA 2022, %d bytes\r\n",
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
static enum { HTTPS_WAIT_INPUT, HTTPS_CONNECTING, HTTPS_HANDSHAKE, HTTPS_WRITING, HTTPS_READING, HTTPS_CLOSING, HTTPS_FINISHED } phase;
static uint32_t started;
static int fin_seen, net_error;
static unsigned char rx[65536];
static size_t head, pending, sent, nline;
static char status[192];

static unsigned queued_bytes, ack_bytes, received_bytes, max_call_ms;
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
    (void)arg; (void)pcb;
    if (err != ERR_OK) { error_site = "connect"; net_error = err; }
    else {
        phase = HTTPS_HANDSHAKE;
        note_event("connected port", 443);
        xil_printf("TCP connected: " TEST_HOST ":443\r\n");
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
    if (len > sizeof(rx) - pending) return ERR_MEM;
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

static void finish_tls(void)
{
    if (peer) {
        tcp_sent(peer, NULL);
        tcp_err(peer, NULL);
        tcp_recv(peer, NULL);
        if (phase != HTTPS_CLOSING || tcp_close(peer) != ERR_OK) tcp_abort(peer);
        peer = NULL;
    }
    phase = HTTPS_FINISHED;
    mbedtls_ssl_free(&tls);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&root);
    mbedtls_ctr_drbg_free(&rng);
}

static void https_fail(const char *stage, int rc)
{
    dump_trace();
    xil_printf("HTTPS FAIL: %s rc=%d\r\n", stage, rc);
    finish_tls();
}

static void start_tls(void)
{
    started = (uint32_t)mbedtls_ms_time();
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
    xil_printf("HTTPS diagnostic v1: connecting to " TEST_HOST ":443\r\n");
    rc = tcp_connect(peer, &destination, 443, net_up);
    if (rc) https_fail("tcp_connect", rc);
}

static int retry_tls(int rc)
{
    return rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE;
}

static void poll_https(void)
{
    if (phase == HTTPS_FINISHED) return;
    if (phase == HTTPS_WAIT_INPUT) {
        if (seed_ready && have_ip) start_tls();
        return;
    }
    if (net_error) { https_fail("TCP", net_error); return; }
    if ((uint32_t)mbedtls_ms_time() - started > 90000U) {
        https_fail("timeout, phase", (int)phase);
        return;
    }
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
        xil_printf("TLS PASS: %s, " TEST_HOST " verified\r\n", mbedtls_ssl_get_version(&tls));
        phase = HTTPS_WRITING;
    } else if (phase == HTTPS_WRITING) {
        rc = mbedtls_ssl_write(&tls, (const unsigned char *)request + sent,
                               sizeof(request)-1-sent);
        if (retry_tls(rc)) return;
        if (rc <= 0) { https_fail("write", rc); return; }
        sent += (size_t)rc;
        if (sent == sizeof(request)-1) {
            xil_printf("HTTPS: sent GET /\r\n");
            phase = HTTPS_READING;
        }
    } else if (phase == HTTPS_READING) {
        unsigned char buf[1024];
        rc = mbedtls_ssl_read(&tls, buf, sizeof(buf));
        if (retry_tls(rc)) return;
        if (rc <= 0) { https_fail("read before status", rc); return; }
        for (int i = 0; i < rc; i++) {
            unsigned char c = buf[i];
            if (c == '\n') {
                status[nline] = 0;
                if (nline < 12 || memcmp(status, "HTTP/1.", 7) ||
                    (status[7] != '0' && status[7] != '1') || status[8] != ' ' ||
                    status[9] < '1' || status[9] > '5' ||
                    status[10] < '0' || status[10] > '9' ||
                    status[11] < '0' || status[11] > '9' ||
                    (nline > 12 && status[12] != ' ')) {
                    https_fail("bad status", -1); return;
                }
                xil_printf("HTTPS response: %s\r\n", status);
                phase = HTTPS_CLOSING;
                break;
            }
            if (c == '\r') continue;
            if (nline == sizeof(status)-1) { https_fail("status too long", -1); return; }
            status[nline++] = (c >= 32 && c <= 126) ? (char)c : '?';
        }
    } else if (phase == HTTPS_CLOSING) {
        rc = mbedtls_ssl_close_notify(&tls);
        if (!retry_tls(rc)) finish_tls();
    }
}

int main(void)
{
    ip_addr_t ipaddr = {0}, netmask = {0}, gw = {0};
    unsigned char mac[] = {0x00,0x0a,0x35,0x00,0x01,0x02};
    unsigned dns_ms = 0;
    echo_netif = &server_netif;
    init_platform();
    mbedtls_ms_time_t tls_start_ms = mbedtls_ms_time();
    xil_printf("\r\n--- TCP echo + HTTP + HTTPS test ---\r\n");
    lwip_init();
    if (!xemac_add(echo_netif, &ipaddr, &netmask, &gw, mac, PLATFORM_EMAC_BASEADDR)) {
        xil_printf("Error adding network interface\r\n");
        return -1;
    }
    netif_set_default(echo_netif);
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
    if (start_application() != 0) xil_printf("Echo startup failed\r\n");

    xil_printf("\r\n--- Mbed TLS test ---\r\n");
    xil_printf("TLS clock elapsed: %d ms\r\n",
               (int)(mbedtls_ms_time() - tls_start_ms));

    mbedtls_ssl_config cfg;
    mbedtls_ssl_config_init(&cfg);
    int tls_rc = mbedtls_ssl_config_defaults(
        &cfg,
        MBEDTLS_SSL_IS_CLIENT,
        MBEDTLS_SSL_TRANSPORT_STREAM,
        MBEDTLS_SSL_PRESET_DEFAULT);
    xil_printf("TLS client config: %d\r\n", tls_rc);
    mbedtls_ssl_config_free(&cfg);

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
            if (client && ++ticks >= 40) {
                xil_printf(status_done ? "HTTP close timeout\r\n" : "HTTP timeout\r\n");
                cancel_request(client);
            }
        }
        xemacif_input(echo_netif);
        transfer_data();
        poll_seed();
        poll_https();
    }
}
