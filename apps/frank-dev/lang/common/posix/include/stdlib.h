/* frank-dev — the board's <stdlib.h> and an environment of the program's own (lang/common/posix/posix_frank.c) */
#ifndef FRANK_PERL_STDLIB_H
#define FRANK_PERL_STDLIB_H
#include_next <stdlib.h>
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
char *mktemp(char *tmpl);
int mkstemp(char *tmpl);
#endif
