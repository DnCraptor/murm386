/* frank-dev — the board's <sys/types.h> and the POSIX types miniJVM wants */
#ifndef FRANK_COMPAT_SYS_TYPES_H
#define FRANK_COMPAT_SYS_TYPES_H
#include_next <sys/types.h>
typedef unsigned int dev_t, ino_t, nlink_t;
typedef long ssize_t_compat;
#endif
