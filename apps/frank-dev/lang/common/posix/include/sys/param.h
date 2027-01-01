/* frank-dev — <sys/param.h>: the limits programs look for here */
#ifndef FRANK_COMPAT_SYS_PARAM_H
#define FRANK_COMPAT_SYS_PARAM_H
#include <limits.h>
#ifndef MAXPATHLEN
#define MAXPATHLEN 256
#endif
#ifndef PATH_MAX
#define PATH_MAX MAXPATHLEN
#endif
#endif
