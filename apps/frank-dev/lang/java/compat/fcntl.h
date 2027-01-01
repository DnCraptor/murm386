/* frank-dev — the board's <fcntl.h> and fcntl() for miniJVM (posix_frank.c: does nothing) */
#ifndef FRANK_COMPAT_FCNTL_H
#define FRANK_COMPAT_FCNTL_H
#include_next <fcntl.h>
#ifndef F_GETFD
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4
#define FD_CLOEXEC 1
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 04000
#endif
int fcntl(int fd, int cmd, ...);
#endif
