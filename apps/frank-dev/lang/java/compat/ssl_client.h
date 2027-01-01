/* frank-dev — miniJVM's HTTPS client (sslc_*) over the board's TLS sockets (fk_sock_open
 * type 1, the ESP module's TLS): net_frank.c */
#ifndef FRANK_SSL_CLIENT_H
#define FRANK_SSL_CLIENT_H
#include "mbedtls_net_frank.h"
typedef struct _SSLC_Entry { int sock; } SSLC_Entry;
int sslc_init(SSLC_Entry *e);
int sslc_wrap(SSLC_Entry *e, int fd, char *host);
int sslc_connect(SSLC_Entry *e, char *host, char *port);
int sslc_close(SSLC_Entry *e);
int sslc_read(SSLC_Entry *e, char *b, int n);
int sslc_write(SSLC_Entry *e, char *b, int n);
#endif
