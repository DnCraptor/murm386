/* frank-dev — the board's <unistd.h> and what miniJVM wants besides (posix_frank.c) */
#ifndef FRANK_COMPAT_UNISTD_H
#define FRANK_COMPAT_UNISTD_H
#include_next <unistd.h>
#include <sys/types.h>
long read(int fd, void *b, size_t n);
long write(int fd, const void *b, size_t n);
int close(int fd);
void _exit(int code) __attribute__((noreturn));
char *realpath(const char *path, char *resolved);
int fsync(int fd);
int ftruncate(int fd, long n);
int gethostname(char *name, size_t n);
long sysconf(int name);
/* no processes: they fail */
int pipe(int fd[2]);
int fork(void);
int execvp(const char *file, char *const argv[]);
int execv(const char *path, char *const argv[]);
int dup2(int a, int b);
int getpid(void);
int kill(int pid, int sig);
#define _SC_NPROCESSORS_ONLN 84
#define _SC_PAGESIZE 30
#endif
