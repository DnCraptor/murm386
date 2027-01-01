/* frank-dev: no processes */
#ifndef FRANK_SYS_WAIT_H
#define FRANK_SYS_WAIT_H
#define waitpid(p, s, o) ((void)(p), (void)(s), (void)(o), -1)
#define WIFEXITED(s) 1
#define WEXITSTATUS(s) 0
#define WIFSIGNALED(s) 0
#define WTERMSIG(s) 0
#define WNOHANG 1
#endif
