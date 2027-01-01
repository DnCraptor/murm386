/* frank-dev — the board's <stdio.h> and what miniJVM wants besides (posix_frank.c) */
#ifndef FRANK_COMPAT_STDIO_H
#define FRANK_COMPAT_STDIO_H
#include_next <stdio.h>
FILE *fdopen(int fd, const char *mode);
int fileno(FILE *f);
FILE *popen(const char *cmd, const char *mode);
int pclose(FILE *f);
#endif
