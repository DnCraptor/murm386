/* frank-dev — the board's <unistd.h> and what ported programs want besides (posix_frank.c):
 * descriptors over the board's FILE * (0..2 the console), and no processes */
#ifndef FRANK_PERL_UNISTD_H
#define FRANK_PERL_UNISTD_H
#include_next <unistd.h>
#include <sys/types.h>
long read(int fd, void *b, size_t n);
long write(int fd, const void *b, size_t n);
int close(int fd);
off_t lseek(int fd, off_t off, int whence);
int dup(int fd);
int dup2(int a, int b);
int fsync(int fd);
int ftruncate(int fd, off_t n);
int truncate(const char *path, off_t n);
void _exit(int code) __attribute__((noreturn));
int link(const char *a, const char *b);
/* no processes, users or groups: they fail, or say 0 */
int pipe(int fd[2]);
int fork(void);
int execvp(const char *file, char *const argv[]);
int execv(const char *path, char *const argv[]);
int execl(const char *path, const char *arg, ...);
int getpid(void);
int getppid(void);
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
gid_t getegid(void);
int setuid(uid_t u);
int setgid(gid_t g);
int kill(int pid, int sig);
unsigned alarm(unsigned s);
int pause(void);
char *getlogin(void);
int wait(int *status);
int waitpid(int pid, int *status, int options);
int ioctl(int fd, unsigned long req, ...);
int utime(const char *path, const void *times);
extern char **environ;
/* system and exec without fork (posix_frank.c; Perl's do_aspawn: lang/perl/perl_frank.c) */
int do_aspawn(void *really, void **mark, void **sp);
int do_spawn(char *cmd);
#endif
