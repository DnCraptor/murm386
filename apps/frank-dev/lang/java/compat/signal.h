/* frank-dev: no signals */
#ifndef FRANK_SIGNAL_H
#define FRANK_SIGNAL_H
typedef int sig_atomic_t;
typedef void (*sighandler_t)(int);
#define SIGINT 2
#define SIGILL 4
#define SIGABRT 6
#define SIGBUS 7
#define SIGFPE 8
#define SIGSEGV 11
#define SIGPIPE 13
#define SIGTERM 15
#define SIG_IGN ((sighandler_t)1)
#define SIG_DFL ((sighandler_t)0)
#define signal(s, h) ((void)(s), (void)(h), SIG_DFL)
#define raise(s) ((void)(s), 0)
#endif
