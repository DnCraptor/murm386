/*
 * frank-dev — the POSIX that ported programs take for granted (Perl, Tcl,
 * Berry, Scheme: with include/ first on their path), over what the board
 * has: file descriptors over the board's FILE * (0..2 the console), stat, an
 * environment of the program's own, mkstemp, the libgcc helpers programs do
 * not get; and no processes (system fails too), signals, users, groups or
 * locales (they fail, or answer as a lone user would). (Perl's files cannot
 * include this side: Perl hides stdio from them.)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <locale.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fk.h>

#ifndef EEXIST
#define EEXIST 17
#endif
#ifndef EIO
#define EIO 5
#endif
#ifndef EINVAL
#define EINVAL 22
#endif
#ifndef ENOENT
#define ENOENT 2
#endif
#ifndef ENOMEM
#define ENOMEM 12
#endif
typedef sighandler_t Sighandler_t;

/* ---- the environment: a few names (%ENV changes go here too) ---- */

#define NENV 32
static char *env_v[NENV + 1] = {"HOME=/", "TMPDIR=/frankdev/tmp", "PERL5LIB=/frankdev/lang/perl/lib:/frankdev/lang/perl/site", NULL};
char **environ = env_v;

static int env_find(const char *name) {
    const size_t n = strlen(name);
    for (int i = 0; environ[i]; i++)
        if (!strncmp(environ[i], name, n) && environ[i][n] == '=') return i;
    return -1;
}
/* (miniperl's @INC is $ENV{PERL5LIB} and ".": this one, not the firmware's few names) */
char *getenv(const char *name) {
    const int i = env_find(name);
    return i < 0 ? NULL : environ[i] + strlen(name) + 1;
}
int setenv(const char *name, const char *value, int overwrite) {
    int i = env_find(name);
    if (i >= 0 && !overwrite) return 0;
    char *s = malloc(strlen(name) + strlen(value) + 2);
    if (!s) return -1;
    sprintf(s, "%s=%s", name, value);
    if (i < 0) {
        for (i = 0; environ[i]; i++) {}
        if (i == NENV) {
            free(s);
            errno = ENOMEM;
            return -1;
        }
        environ[i + 1] = NULL;
    }
    environ[i] = s;   /* (the old one, if ours, is let go: a few bytes) */
    return 0;
}
int unsetenv(const char *name) {
    int i = env_find(name);
    if (i < 0) return 0;
    for (; environ[i]; i++) environ[i] = environ[i + 1];
    return 0;
}

/* ---- file descriptors: the board's FILE * by number ---- */

#define NFD 32
static struct {
    FILE *f;
    int flags, refs;
    char path[128];
} fds[NFD];

/* /dev/null (perl -e opens it as its script): nothing to read, writes go */
static int devnull_cell;
#define DEVNULL ((FILE *) &devnull_cell)

static int fd_new(FILE *f, int flags, const char *path) {
    for (int i = 3; i < NFD; i++)
        if (!fds[i].f) {
            fds[i].f = f, fds[i].flags = flags, fds[i].refs = 1;
            snprintf(fds[i].path, sizeof fds[i].path, "%s", path ? path : "");
            return i;
        }
    errno = EMFILE;
    return -1;
}

static FILE *fd_file(int fd) {
    if (fd == 0) return stdin;
    if (fd == 1) return stdout;
    if (fd == 2) return stderr;
    return fd > 0 && fd < NFD ? fds[fd].f : NULL;
}

int open(const char *path, int flags, ...) {
    if (!strcmp(path, "/dev/null")) return fd_new(DEVNULL, flags, NULL);
    FILE *t = fopen(path, "rb");
    const int exists = t != NULL;
    if (t) fclose(t);
    if ((flags & O_CREAT) && (flags & O_EXCL) && exists) {
        errno = EEXIST;
        return -1;
    }
    const char *mode;
    switch (flags & O_ACCMODE) {
        case O_RDONLY: mode = "rb"; break;
        case O_WRONLY: mode = flags & O_APPEND ? "ab" : (flags & O_TRUNC) || !exists ? "wb" : "r+b"; break;
        default: mode = flags & O_APPEND ? "a+b" : (flags & O_TRUNC) || !exists ? "w+b" : "r+b"; break;
    }
    if (!exists && !(flags & O_CREAT) && (flags & O_ACCMODE) != O_RDONLY) {
        errno = ENOENT;
        return -1;
    }
    FILE *f = fopen(path, mode);
    if (!f) {
        if (!errno) errno = ENOENT;
        return -1;
    }
    const int fd = fd_new(f, flags, path);
    if (fd < 0) fclose(f);
    return fd;
}

/* the console's input: a line at a time, as a terminal gives it */
long read(int fd, void *b, size_t n) {
    if (fd == 0) {
        fflush(stdout);
        if (!n) return 0;
        if (!fgets(b, (int) n, stdin)) return 0;
        return (long) strlen(b);
    }
    FILE *f = fd_file(fd);
    if (!f) {
        errno = EBADF;
        return -1;
    }
    if (f == DEVNULL) return 0;
    const size_t r = fread(b, 1, n, f);
    if (!r && ferror(f)) {
        errno = EIO;
        return -1;
    }
    return (long) r;
}

/* the first "... at FILE line N" written to stderr (Perl's compilation errors: lang/perl/perl_frank.c) */
static char first_err[256];
const char *frank_first_error(void) { return first_err; }

long write(int fd, const void *b, size_t n) {
    if (fd == 2 && !first_err[0] && n) {
        const size_t k = n < sizeof first_err - 1 ? n : sizeof first_err - 1;
        char t[sizeof first_err];
        memcpy(t, b, k);
        t[k] = 0;
        if (strstr(t, " at ") && strstr(t, " line ")) {
            char *nl = strchr(t, '\n');
            if (nl) *nl = 0;
            memcpy(first_err, t, sizeof first_err);
        }
    }
    FILE *f = fd_file(fd);
    if (!f) {
        errno = EBADF;
        return -1;
    }
    if (f == DEVNULL) return (long) n;
    const size_t r = fwrite(b, 1, n, f);
    if (fd <= 2) fflush(f);
    return (long) r;
}

int close(int fd) {
    if (fd >= 0 && fd <= 2) return 0;
    if (fd < 0 || fd >= NFD || !fds[fd].f) {
        errno = EBADF;
        return -1;
    }
    FILE *f = fds[fd].f;
    int others = 0;   /* (a dup shares the FILE) */
    for (int i = 3; i < NFD; i++)
        if (i != fd && fds[i].f == f) others = 1;
    fds[fd].f = NULL;
    if (!others && f != DEVNULL) fclose(f);
    return 0;
}

off_t lseek(int fd, off_t off, int whence) {
    FILE *f = fd_file(fd);
    if (!f || fd <= 2) {
        errno = ESPIPE;
        return -1;
    }
    if (f == DEVNULL) return 0;
    if (fseek(f, off, whence)) {
        errno = EINVAL;
        return -1;
    }
    return ftell(f);
}

int dup(int fd) {
    FILE *f = fd_file(fd);
    if (!f) {
        errno = EBADF;
        return -1;
    }
    if (fd <= 2) {   /* the console again, under another number */
        const int n = fd_new(f, fd ? O_WRONLY : O_RDONLY, NULL);
        return n;
    }
    return fd_new(f, fds[fd].flags, fds[fd].path);
}
int dup2(int a, int b) {
    if (a == b) return b;
    FILE *f = fd_file(a);
    if (!f || b < 3 || b >= NFD) {
        errno = EBADF;
        return -1;
    }
    if (fds[b].f) close(b);
    fds[b].f = f, fds[b].flags = a <= 2 ? 0 : fds[a].flags, fds[b].refs = 1;
    snprintf(fds[b].path, sizeof fds[b].path, "%s", a <= 2 ? "" : fds[a].path);
    return b;
}

int fcntl(int fd, int cmd, ...) {
    if (!fd_file(fd)) {
        errno = EBADF;
        return -1;
    }
    if (cmd == F_GETFL) return fd <= 2 ? (fd ? O_WRONLY : O_RDONLY) : fds[fd].flags;
    return 0;
}

FILE *fdopen(int fd, const char *mode) {
    (void) mode;
    return fd_file(fd);
}
int fileno(FILE *f) {
    if (f == stdin) return 0;
    if (f == stdout) return 1;
    if (f == stderr) return 2;
    for (int i = 3; i < NFD; i++)
        if (fds[i].f == f) return i;
    return -1;
}
void clearerr(FILE *f) { (void) f; }

int fsync(int fd) {
    FILE *f = fd_file(fd);
    return !f ? -1 : f == DEVNULL ? 0 : fflush(f);
}
int ftruncate(int fd, off_t n) {
    (void) fd, (void) n;
    errno = ENOSYS;
    return -1;
}
int truncate(const char *path, off_t n) {
    (void) path, (void) n;
    errno = ENOSYS;
    return -1;
}

/* ---- stat as POSIX has it ---- */

#undef stat
#undef fstat
int frank_stat(const char *path, struct frank_stat *out) {
    struct stat st;
    if (stat(path, &st)) {
        errno = ENOENT;
        return -1;
    }
    memset(out, 0, sizeof *out);
    out->st_mode = (mode_t) st.st_mode | (S_ISDIR(st.st_mode) ? 0755 : 0644);
    out->st_size = st.st_size;
    out->st_nlink = 1;
    out->st_blksize = 512;
    out->st_blocks = (st.st_size + 511) / 512;
    out->st_atime = out->st_mtime = out->st_ctime = st.st_mtime;
    out->st_ino = 1;
    return 0;
}
int frank_fstat(int fd, struct frank_stat *out) {
    if (fd >= 0 && fd <= 2) {
        memset(out, 0, sizeof *out);
        out->st_mode = S_IFCHR | 0666;   /* the console */
        return 0;
    }
    if (!fd_file(fd)) {
        errno = EBADF;
        return -1;
    }
    if (fds[fd].f != DEVNULL) fflush(fds[fd].f);
    if (fds[fd].path[0] && !frank_stat(fds[fd].path, out)) return 0;
    memset(out, 0, sizeof *out);
    out->st_mode = S_IFREG | 0644;
    return 0;
}
int chmod(const char *path, mode_t mode) {
    (void) path, (void) mode;
    return 0;
}
mode_t umask(mode_t m) {
    (void) m;
    return 022;
}
int utime(const char *path, const void *times) {
    (void) path, (void) times;
    return 0;
}
int link(const char *a, const char *b) {
    (void) a, (void) b;
    errno = ENOSYS;
    return -1;
}

/* ---- no processes, signals, users, groups, locales ---- */

int pipe(int fd[2]) {
    (void) fd;
    errno = ENOSYS;
    return -1;
}
int fork(void) {
    errno = ENOSYS;
    return -1;
}
int execvp(const char *file, char *const argv[]) {
    (void) file, (void) argv;
    errno = ENOSYS;
    return -1;
}
int execv(const char *path, char *const argv[]) {
    (void) path, (void) argv;
    errno = ENOSYS;
    return -1;
}
int execl(const char *path, const char *arg, ...) {
    (void) path, (void) arg;
    errno = ENOSYS;
    return -1;
}
int wait(int *status) {
    (void) status;
    errno = ECHILD;
    return -1;
}
int waitpid(int pid, int *status, int options) {
    (void) pid, (void) status, (void) options;
    errno = ECHILD;
    return -1;
}
int kill(int pid, int sig) {
    (void) pid, (void) sig;
    errno = ENOSYS;
    return -1;
}
int ioctl(int fd, unsigned long req, ...) {
    (void) fd, (void) req;
    errno = ENOSYS;
    return -1;
}
int getpid(void) { return 1; }
int getppid(void) { return 0; }
uid_t getuid(void) { return 0; }
uid_t geteuid(void) { return 0; }
gid_t getgid(void) { return 0; }
gid_t getegid(void) { return 0; }
int setuid(uid_t u) { return u ? -1 : 0; }
int setgid(gid_t g) { return g ? -1 : 0; }
unsigned alarm(unsigned s) {
    (void) s;
    return 0;
}
int pause(void) {
    errno = EINTR;
    return -1;
}
char *getlogin(void) { return "frank"; }
void _exit(int code) { exit(code); }
struct passwd *getpwnam(const char *name) {
    (void) name;
    return NULL;
}
struct passwd *getpwuid(uid_t uid) {
    (void) uid;
    return NULL;
}
struct group *getgrnam(const char *name) {
    (void) name;
    return NULL;
}
struct group *getgrgid(gid_t gid) {
    (void) gid;
    return NULL;
}

static Sighandler_t handlers[NSIG];
Sighandler_t signal(int sig, Sighandler_t h) {
    if (sig <= 0 || sig >= NSIG) {
        errno = EINVAL;
        return SIG_ERR;
    }
    Sighandler_t old = handlers[sig];
    handlers[sig] = h;
    return old;
}
int raise(int sig) {
    if (sig <= 0 || sig >= NSIG) return -1;
    Sighandler_t h = handlers[sig];
    if (h == SIG_IGN) return 0;
    if (h == SIG_DFL) exit(128 + sig);
    h(sig);
    return 0;
}

char *setlocale(int category, const char *locale) {
    (void) category;
    return !locale || !*locale || !strcmp(locale, "C") || !strcmp(locale, "POSIX") ? "C" : NULL;
}
struct lconv *localeconv(void) {
    static struct lconv c = {".", "", "", "", "", "", "", "", "", "", 127, 127, 127, 127, 127, 127, 127, 127};
    return &c;
}

/* system and exec: frank-dev runs one program at a time, so the board's
 * system() fails, and system LIST and `cmd` with it: $? is -1, as for a
 * command that could not start */
int do_spawn(char *cmd) {
    fflush(stdout);
    const int r = system(cmd);
    return r < 0 ? -1 : (r & 0xFF) << 8;
}

/* no rebinding the board's FILE */
FILE *freopen(const char *path, const char *mode, FILE *f) {
    (void) path, (void) mode, (void) f;
    errno = ENOSYS;
    return NULL;
}

/* libgcc's, which programs do not get: the trailing zeros of 64 bits */
int __ctzdi2(unsigned long long x) {
    const unsigned lo = (unsigned) x;
    return lo ? __builtin_ctz(lo) : 32 + __builtin_ctz((unsigned) (x >> 32));
}

/* a name not yet on the card, its XXXXXX filled in */
char *mktemp(char *tmpl) {
    static unsigned seq;
    const size_t n = strlen(tmpl);
    if (n < 6 || strcmp(tmpl + n - 6, "XXXXXX")) {
        errno = EINVAL;
        return NULL;
    }
    for (int tries = 0; tries < 1000; tries++) {
        unsigned v = (unsigned) fk_time_us() ^ (++seq * 2654435761u);
        for (int i = 0; i < 6; i++, v /= 36) tmpl[n - 6 + i] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % 36];
        FILE *t = fopen(tmpl, "rb");
        if (!t) return tmpl;
        fclose(t);
    }
    errno = EEXIST;
    return NULL;
}
int mkstemp(char *tmpl) {
    return mktemp(tmpl) ? open(tmpl, O_RDWR | O_CREAT | O_EXCL) : -1;
}

/* libgcc's too: the bits set in 32 */
int __popcountsi2(unsigned x) {
    x = x - ((x >> 1) & 0x55555555u);
    x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
    return (int) ((((x + (x >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24);
}

/* nothing measured: all zero */
#include <sys/resource.h>
int getrusage(int who, struct rusage *u) {
    (void) who;
    memset(u, 0, sizeof *u);
    return 0;
}
