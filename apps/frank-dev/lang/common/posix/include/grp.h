/* frank-dev — no groups on the board: the struct, for Perl's getgr* (which die "unimplemented") */
#ifndef FRANK_PERL_GRP_H
#define FRANK_PERL_GRP_H
#include <sys/types.h>
struct group {
    char *gr_name, *gr_passwd;
    gid_t gr_gid;
    char **gr_mem;
};
struct group *getgrnam(const char *name);    /* NULL: no groups (posix_frank.c) */
struct group *getgrgid(gid_t gid);
#endif
