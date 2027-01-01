/* frank-dev — address conversion for miniJVM (socket_frank.c) */
#ifndef FRANK_ARPA_INET_H
#define FRANK_ARPA_INET_H
#include <netinet/in.h>
in_addr_t inet_addr(const char *s);
char *inet_ntoa(struct in_addr a);
int inet_pton(int af, const char *s, void *d);
const char *inet_ntop(int af, const void *s, char *d, socklen_t n);
#endif
