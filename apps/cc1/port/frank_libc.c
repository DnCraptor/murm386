/* the few C library pieces cc1 needs that frank-dev's library does not have */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#undef perror   /* (a macro of frank-dev's stdio.h) */

char *strerror(int e);

static char *no_env[] = {0};
char **environ = no_env;

void perror(const char *s) {
    if (s && *s) fprintf(stderr, "%s: %s\n", s, strerror(errno));
    else fprintf(stderr, "%s\n", strerror(errno));
}

/* toplev.c's memory report: not measured */
void *sbrk(int n) { (void)n; return (void *)0; }

char *strerror(int e) {
    switch (e) {
    case 0: return "no error";
    case ENOENT: return "no such file or directory";
    case ENOMEM: return "out of memory";
    case EACCES: return "permission denied";
    case EEXIST: return "file exists";
    case EINVAL: return "invalid argument";
    case ENOSPC: return "no space left on device";
    default: return "error";
    }
}
