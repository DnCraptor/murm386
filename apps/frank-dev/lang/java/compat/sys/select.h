/* frank-dev — select for miniJVM: declared, fails (socket_frank.c) */
#ifndef FRANK_SYS_SELECT_H
#define FRANK_SYS_SELECT_H
#include <sys/time.h>
#define FD_SETSIZE 32
typedef struct { unsigned long bits; } fd_set;
#define FD_ZERO(s) ((s)->bits = 0)
#define FD_SET(f, s) ((s)->bits |= 1ul << (f))
#define FD_CLR(f, s) ((s)->bits &= ~(1ul << (f)))
#define FD_ISSET(f, s) (((s)->bits >> (f)) & 1)
int select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t);
#endif
