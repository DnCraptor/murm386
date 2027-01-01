/* frank-dev — the board's <fcntl.h> and open() over its FILE * (lang/common/posix/posix_frank.c) */
#ifndef FRANK_PERL_FCNTL_H
#define FRANK_PERL_FCNTL_H
#include_next <fcntl.h>
#define O_EXCL 0200
#define O_NOCTTY 0400
#define O_NONBLOCK 04000
#define O_BINARY 0
#define O_TEXT 0
#define O_CLOEXEC 02000000
#define O_ACCMODE 3
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4
#define FD_CLOEXEC 1
int open(const char *path, int flags, ...);
int fcntl(int fd, int cmd, ...);
#endif
