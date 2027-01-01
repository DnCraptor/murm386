/* frank-dev — the part of mbedtls's net_sockets.h miniJVM's sockets use, over the board's
 * network (fk_sock_*: TCP, TLS, UDP through the ESP module): net_frank.c */
#ifndef FRANK_MBEDTLS_NET_H
#define FRANK_MBEDTLS_NET_H
#include <stddef.h>
#include <stdint.h>
typedef struct { int fd; int nonblock; } mbedtls_net_context;
#define MBEDTLS_NET_PROTO_TCP 0
#define MBEDTLS_NET_PROTO_UDP 1
#define MBEDTLS_ERR_NET_SOCKET_FAILED -0x0042
#define MBEDTLS_ERR_NET_CONNECT_FAILED -0x0044
#define MBEDTLS_ERR_NET_BIND_FAILED -0x0046
#define MBEDTLS_ERR_NET_ACCEPT_FAILED -0x0049
#define MBEDTLS_ERR_NET_RECV_FAILED -0x004C
#define MBEDTLS_ERR_NET_SEND_FAILED -0x004E
#define MBEDTLS_ERR_NET_CONN_RESET -0x0050
#define MBEDTLS_ERR_NET_UNKNOWN_HOST -0x0052
#define MBEDTLS_ERR_SSL_WANT_READ -0x6900
#define MBEDTLS_ERR_SSL_WANT_WRITE -0x6880
#define MBEDTLS_ERR_SSL_TIMEOUT -0x6800
void mbedtls_net_init(mbedtls_net_context *c);
int mbedtls_net_connect(mbedtls_net_context *c, const char *host, const char *port, int proto);
int mbedtls_net_bind(mbedtls_net_context *c, const char *ip, const char *port, int proto);
int mbedtls_net_accept(mbedtls_net_context *b, mbedtls_net_context *c, void *ip, size_t n, size_t *len);
int mbedtls_net_set_block(mbedtls_net_context *c);
int mbedtls_net_set_nonblock(mbedtls_net_context *c);
void mbedtls_net_usleep(unsigned long us);
int mbedtls_net_recv(void *c, unsigned char *b, size_t n);
int mbedtls_net_recv_timeout(void *c, unsigned char *b, size_t n, uint32_t ms);
int mbedtls_net_send(void *c, const unsigned char *b, size_t n);
void mbedtls_net_free(mbedtls_net_context *c);
#endif
