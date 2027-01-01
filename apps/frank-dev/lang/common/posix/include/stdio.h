/* frank-dev — the board's <stdio.h> and the descriptors' (lang/common/posix/posix_frank.c) */
#ifndef FRANK_PERL_STDIO_H
#define FRANK_PERL_STDIO_H
#include_next <stdio.h>
FILE *fdopen(int fd, const char *mode);
int fileno(FILE *f);
void clearerr(FILE *f);
#endif
