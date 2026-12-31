/* signal.h for cc1 on frank-dev: no signals; handlers are accepted and never called */
#ifndef _SIGNAL_H
#define _SIGNAL_H
typedef void (*__sighandler_t)(int);
#define SIG_DFL ((__sighandler_t)0)
#define SIG_IGN ((__sighandler_t)1)
#define SIGINT 2
#define SIGILL 4
#define SIGABRT 6
#define SIGFPE 8
#define SIGSEGV 11
#define SIGPIPE 13
#define SIGTERM 15
static inline __sighandler_t signal(int s, __sighandler_t h) { (void)s, (void)h; return SIG_DFL; }
#endif
