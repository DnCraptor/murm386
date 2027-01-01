/*
 * frank-dev — miniJVM's sockets (jni_io.c's mbedtls_net_* and sslc_*) over
 * the board's network: fk_sock_* through the ESP module, four sockets, TCP,
 * TLS (no certificate check: the module has no room for one) and UDP. A
 * server socket (bind, accept) is not there. The BSD calls a few places name
 * fail.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

typedef struct { int fd; int nonblock; } mbedtls_net_context;
#define MBEDTLS_ERR_NET_CONNECT_FAILED -0x0044
#define MBEDTLS_ERR_NET_BIND_FAILED -0x0046
#define MBEDTLS_ERR_NET_ACCEPT_FAILED -0x0049
#define MBEDTLS_ERR_NET_RECV_FAILED -0x004C
#define MBEDTLS_ERR_NET_SEND_FAILED -0x004E
#define MBEDTLS_ERR_NET_CONN_RESET -0x0050
#define MBEDTLS_ERR_SSL_WANT_READ -0x6900
#define MBEDTLS_ERR_SSL_TIMEOUT -0x6800

void mbedtls_net_init(mbedtls_net_context *c) { c->fd = -1, c->nonblock = 0; }

static int open_sock(mbedtls_net_context *c, int type, const char *host, const char *port) {
    c->fd = fk_sock_open(type, host, atoi(port));
    return c->fd < 0 ? MBEDTLS_ERR_NET_CONNECT_FAILED : 0;
}

int mbedtls_net_connect(mbedtls_net_context *c, const char *host, const char *port, int proto) {
    return open_sock(c, proto == 1 ? FK_UDP : FK_TCP, host, port);
}
int mbedtls_net_bind(mbedtls_net_context *c, const char *ip, const char *port, int proto) {
    (void)c, (void)ip, (void)port, (void)proto;
    return MBEDTLS_ERR_NET_BIND_FAILED;
}
int mbedtls_net_accept(mbedtls_net_context *b, mbedtls_net_context *c, void *ip, size_t n, size_t *len) {
    (void)b, (void)c, (void)ip, (void)n, (void)len;
    return MBEDTLS_ERR_NET_ACCEPT_FAILED;
}
int mbedtls_net_set_block(mbedtls_net_context *c) {
    c->nonblock = 0;
    return 0;
}
int mbedtls_net_set_nonblock(mbedtls_net_context *c) {
    c->nonblock = 1;
    return 0;
}
void mbedtls_net_usleep(unsigned long us) { fk_sleep_ms((unsigned)(us / 1000)); }

/* what has come; a blocking socket waits for some (or the timeout) */
static int recv_ms(int fd, unsigned char *b, size_t n, int nonblock, uint32_t ms) {
    const unsigned long long until = fk_time_us() + (unsigned long long)ms * 1000;
    for (;;) {
        const int r = fk_sock_recv(fd, b, (int)n);
        if (r > 0) return r;
        if (r < 0) return 0;                      /* closed: the end of the stream */
        if (nonblock) return MBEDTLS_ERR_SSL_WANT_READ;
        if (ms && fk_time_us() >= until) return MBEDTLS_ERR_SSL_TIMEOUT;
        fk_sleep_ms(2);
    }
}
int mbedtls_net_recv(void *c, unsigned char *b, size_t n) {
    mbedtls_net_context *x = c;
    return recv_ms(x->fd, b, n, x->nonblock, 0);
}
int mbedtls_net_recv_timeout(void *c, unsigned char *b, size_t n, uint32_t ms) {
    mbedtls_net_context *x = c;
    return recv_ms(x->fd, b, n, 0, ms);
}
int mbedtls_net_send(void *c, const unsigned char *b, size_t n) {
    mbedtls_net_context *x = c;
    const int r = fk_sock_send(x->fd, b, (int)n);
    return r < 0 ? MBEDTLS_ERR_NET_SEND_FAILED : r;
}
void mbedtls_net_free(mbedtls_net_context *c) {
    if (c->fd >= 0) fk_sock_close(c->fd);
    c->fd = -1;
}

/* ---- HTTPS: a TLS socket of the module ---- */

typedef struct _SSLC_Entry { int sock; } SSLC_Entry;

int sslc_init(SSLC_Entry *e) {
    e->sock = -1;
    return 0;
}
/* an open TCP socket made TLS: not with the module (TLS is chosen when it opens) */
int sslc_wrap(SSLC_Entry *e, int fd, char *host) {
    (void)e, (void)fd, (void)host;
    return -1;
}
int sslc_connect(SSLC_Entry *e, char *host, char *port) {
    e->sock = fk_sock_open(FK_TLS, host, atoi(port));
    return e->sock < 0 ? -1 : 0;
}
int sslc_close(SSLC_Entry *e) {
    if (e->sock >= 0) fk_sock_close(e->sock);
    e->sock = -1;
    return 0;
}
int sslc_read(SSLC_Entry *e, char *b, int n) {
    if (e->sock < 0) return -1;
    return recv_ms(e->sock, (unsigned char *)b, (size_t)n, 0, 30000);
}
int sslc_write(SSLC_Entry *e, char *b, int n) {
    if (e->sock < 0) return -1;
    return fk_sock_send(e->sock, b, n);
}

/* ---- the BSD calls: not here ---- */

struct addrinfo;
struct sockaddr;
int getaddrinfo(const char *node, const char *svc, const void *h, struct addrinfo **r) {
    (void)node, (void)svc, (void)h;
    *r = NULL;
    return 4;   /* EAI_FAIL */
}
void freeaddrinfo(struct addrinfo *a) { (void)a; }
const char *gai_strerror(int e) {
    (void)e;
    return "no name lookup here (the board's: fk_dns)";
}
int getsockopt(int s, int l, int o, void *v, unsigned *n) {
    (void)s, (void)l, (void)o, (void)v, (void)n;
    return -1;
}
int setsockopt(int s, int l, int o, const void *v, unsigned n) {
    (void)s, (void)l, (void)o, (void)v, (void)n;
    return 0;
}
int getsockname(int s, struct sockaddr *a, unsigned *n) {
    (void)s, (void)a, (void)n;
    return -1;
}
int getpeername(int s, struct sockaddr *a, unsigned *n) {
    (void)s, (void)a, (void)n;
    return -1;
}
const char *inet_ntop(int af, const void *src, char *d, unsigned n) {
    (void)af;
    const uint8_t *b = src;
    if (n < 16) return NULL;
    char *p = d;
    for (int i = 0; i < 4; i++) {
        int v = b[i], k = 0;
        char t[4];
        do t[k++] = (char)('0' + v % 10), v /= 10;
        while (v);
        while (k) *p++ = t[--k];
        if (i < 3) *p++ = '.';
    }
    *p = 0;
    return d;
}
