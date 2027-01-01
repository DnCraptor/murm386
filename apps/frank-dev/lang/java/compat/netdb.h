/* frank-dev — name lookup for miniJVM: declared, fails (socket_frank.c) */
#ifndef FRANK_NETDB_H
#define FRANK_NETDB_H
#include <netinet/in.h>
struct hostent { char *h_name; char **h_aliases; int h_addrtype, h_length; char **h_addr_list; };
#define h_addr h_addr_list[0]
struct addrinfo { int ai_flags, ai_family, ai_socktype, ai_protocol; socklen_t ai_addrlen;
                  struct sockaddr *ai_addr; char *ai_canonname; struct addrinfo *ai_next; };
#define AI_PASSIVE 1
#define AI_CANONNAME 2
#define AI_NUMERICHOST 4
#define EAI_FAIL 4
struct hostent *gethostbyname(const char *name);
int getaddrinfo(const char *node, const char *svc, const struct addrinfo *h, struct addrinfo **r);
void freeaddrinfo(struct addrinfo *a);
const char *gai_strerror(int e);
#endif
