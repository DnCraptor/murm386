/* frank-dev — the board's <errno.h> and the POSIX numbers Perl names besides */
#ifndef FRANK_PERL_ERRNO_H
#define FRANK_PERL_ERRNO_H
#include_next <errno.h>
#ifndef ECHILD
#define ECHILD 10
#endif
#ifndef ENOEXEC
#define ENOEXEC 8
#endif
#ifndef EINTR
#define EINTR 4
#endif
#ifndef EAGAIN
#define EAGAIN 11
#endif
#ifndef ENOSYS
#define ENOSYS 38
#endif
#ifndef ESPIPE
#define ESPIPE 29
#endif
#ifndef EBADF
#define EBADF 9
#endif
#ifndef EMFILE
#define EMFILE 24
#endif
#endif
