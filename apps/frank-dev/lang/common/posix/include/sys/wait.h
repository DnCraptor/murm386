/* frank-dev — no child processes on the board: the status macros, wait() and waitpid() fail (posix_frank.c) */
#ifndef FRANK_COMPAT_SYS_WAIT_H
#define FRANK_COMPAT_SYS_WAIT_H
#include <unistd.h>
#define WNOHANG 1
#define WUNTRACED 2
#define WEXITSTATUS(s) (((s) >> 8) & 0xFF)
#define WTERMSIG(s) ((s) & 0x7F)
#define WSTOPSIG(s) WEXITSTATUS(s)
#define WIFEXITED(s) (WTERMSIG(s) == 0)
#define WIFSIGNALED(s) (WTERMSIG(s) != 0 && WTERMSIG(s) != 0x7F)
#define WIFSTOPPED(s) (((s) & 0xFF) == 0x7F)
#endif
