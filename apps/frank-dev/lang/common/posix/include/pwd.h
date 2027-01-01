/* frank-dev — no users on the board: the struct, for Perl's getpw* (which die "unimplemented") */
#ifndef FRANK_PERL_PWD_H
#define FRANK_PERL_PWD_H
#include <sys/types.h>
struct passwd {
    char *pw_name, *pw_passwd;
    uid_t pw_uid;
    gid_t pw_gid;
    char *pw_gecos, *pw_dir, *pw_shell;
};
struct passwd *getpwnam(const char *name);   /* NULL: no users (posix_frank.c) */
struct passwd *getpwuid(uid_t uid);
#endif
