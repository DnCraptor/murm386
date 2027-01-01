/* frank-dev — BSD sockets for miniJVM: declared, not there (every call fails: socket_frank.c);
 * the board's network is fk_sock_* (docs/api.md). SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FRANK_SYS_SOCKET_H
#define FRANK_SYS_SOCKET_H
#include <stddef.h>
#include <stdint.h>
typedef unsigned int socklen_t;
typedef unsigned short sa_family_t;
struct sockaddr { sa_family_t sa_family; char sa_data[14]; };
struct sockaddr_storage { sa_family_t ss_family; char pad[126]; };
#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 10
#define PF_INET AF_INET
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOL_SOCKET 1
#define SO_REUSEADDR 2
#define SO_KEEPALIVE 9
#define SO_LINGER 13
#define SO_RCVBUF 8
#define SO_SNDBUF 7
#define SO_RCVTIMEO 20
#define SO_SNDTIMEO 21
#define SO_ERROR 4
#define SHUT_RD 0
#define SHUT_WR 1
#define SHUT_RDWR 2
#define MSG_NOSIGNAL 0x4000
#define MSG_PEEK 2
#define MSG_DONTWAIT 0x40
struct linger { int l_onoff, l_linger; };
int socket(int domain, int type, int proto);
int connect(int s, const struct sockaddr *a, socklen_t n);
int bind(int s, const struct sockaddr *a, socklen_t n);
int listen(int s, int backlog);
int accept(int s, struct sockaddr *a, socklen_t *n);
long send(int s, const void *b, size_t n, int f);
long recv(int s, void *b, size_t n, int f);
long sendto(int s, const void *b, size_t n, int f, const struct sockaddr *a, socklen_t al);
long recvfrom(int s, void *b, size_t n, int f, struct sockaddr *a, socklen_t *al);
int shutdown(int s, int how);
int setsockopt(int s, int l, int o, const void *v, socklen_t n);
int getsockopt(int s, int l, int o, void *v, socklen_t *n);
int getsockname(int s, struct sockaddr *a, socklen_t *n);
int getpeername(int s, struct sockaddr *a, socklen_t *n);
int closesocket(int s);
#endif
