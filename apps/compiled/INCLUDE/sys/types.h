/* frank-dev: <sys/types.h> */
#ifndef _SYS_TYPES_H
#define _SYS_TYPES_H
#include <stddef.h>
/* ssize_t: <stddef.h>'s */
#ifdef __cplusplus
extern "C" {
#endif
typedef long off_t;
typedef int pid_t;
typedef unsigned int mode_t;
typedef int timer_t;
typedef unsigned int uid_t, gid_t;
#ifdef __cplusplus
}
#endif
#endif
