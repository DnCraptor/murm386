/* frank-dev: <errno.h>: the C library's calls set errno where POSIX says so,
 * roughly (the card's errors are all EIO) */
#ifndef _ERRNO_H
#define _ERRNO_H
#ifdef __cplusplus
extern "C" {
#endif
extern int errno;
#define EPERM 1
#define ENOENT 2
#define EIO 5
#define EBADF 9
#define ENOMEM 12
#define EACCES 13
#define EEXIST 17
#define ENOTDIR 20
#define EISDIR 21
#define EINVAL 22
#define EMFILE 24
#define ENOSPC 28
#define ERANGE 34
#ifdef __cplusplus
}
#endif
#define EINTR 4
#define EAGAIN 11
#define EWOULDBLOCK EAGAIN
#define EBUSY 16
#define EXDEV 18
#define ENOTEMPTY 39
#define ENOSYS 38
#define ENOTSUP 95
#define EOPNOTSUPP ENOTSUP
#define EADDRINUSE 98
#define ECONNRESET 104
#define ENOTCONN 107
#define ETIMEDOUT 110
#define ECONNREFUSED 111
#define EINPROGRESS 115
#define EPIPE 32
#define EDOM 33
#define ENAMETOOLONG 36
#endif
