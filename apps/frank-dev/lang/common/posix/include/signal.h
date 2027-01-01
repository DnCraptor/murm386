/* frank-dev — signals: the names and numbers (Perl's lang/perl/config.sh
 * lists the same), signal() keeps a handler that nothing calls, raise() of
 * one with no handler ends the run (posix_frank.c) */
#ifndef FRANK_PERL_SIGNAL_H
#define FRANK_PERL_SIGNAL_H
typedef int sig_atomic_t;
typedef void (*sighandler_t)(int);
typedef unsigned long sigset_t;
#define SIG_DFL ((sighandler_t)0)
#define SIG_IGN ((sighandler_t)1)
#define SIG_ERR ((sighandler_t)-1)
#define SIGHUP 1
#define SIGINT 2
#define SIGQUIT 3
#define SIGILL 4
#define SIGTRAP 5
#define SIGABRT 6
#define SIGBUS 7
#define SIGFPE 8
#define SIGKILL 9
#define SIGUSR1 10
#define SIGSEGV 11
#define SIGUSR2 12
#define SIGPIPE 13
#define SIGALRM 14
#define SIGTERM 15
#define NSIG 16
sighandler_t signal(int sig, sighandler_t handler);
int raise(int sig);
#endif
