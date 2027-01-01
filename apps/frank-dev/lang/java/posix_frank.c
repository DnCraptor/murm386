/*
 * frank-dev — the POSIX that miniJVM (third_party/minijvm) expects, as far as
 * a program on the board has it (the headers: lang/java/compat):
 *
 *  - threads over fk_thread_* (cooperative: they take turns where one waits
 *    or yields, so a mutex is a flag and a condition a counter, waited on by
 *    yielding);
 *  - time: clock_gettime, nanosleep;
 *  - stat with POSIX's fields, from the board's;
 *  - processes, pipes, dup2...: they fail.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <fk.h>

/* (built without lang/java/compat: this is the board's struct stat; frank_stat is the
 * compat one's layout, again) */
#include <sys/stat.h>
struct frank_stat {
    unsigned int st_dev, st_ino;
    unsigned int st_mode;
    unsigned int st_nlink, st_uid, st_gid, st_rdev;
    long st_size;
    long st_blksize, st_blocks;
    long long st_atime, st_mtime, st_ctime;
};

#define EOK 0

/* java -trace: what the threads do, to the console */
int frank_jvm_trace;
#define TR(...) do { if (frank_jvm_trace) { fprintf(stderr, __VA_ARGS__); fflush(stderr); } } while (0)

/* ---- threads ---- */

typedef int pthread_t;
typedef struct { volatile int locked, owner, count, type; } pthread_mutex_t;
typedef struct { int type; } pthread_mutexattr_t;
typedef struct { volatile unsigned seq; } pthread_cond_t;
typedef volatile int pthread_once_t;

#define MAXT 8
typedef struct {
    void *(*fn)(void *);
    void *arg, *ret;
} thread_rec_t;
static thread_rec_t *threads[MAXT];   /* by the board's thread number (1..7) */
#define KEYS 16
static void *specific[MAXT][KEYS];
static int keys_used;

static int self(void) {
    const int t = fk_thread_self();
    return t >= 0 && t < MAXT ? t : 0;
}

static void thread_main(void *p) {
    thread_rec_t *r = p;
    r->ret = r->fn(r->arg);
}

int pthread_create(pthread_t *t, const void *attr, void *(*fn)(void *), void *arg) {
    (void)attr;
    thread_rec_t *r = malloc(sizeof *r);
    if (!r) return EAGAIN;
    r->fn = fn, r->arg = arg, r->ret = NULL;
    /* (the new thread runs at this one's next wait: the record is in place by then) */
    const int id = fk_thread_start(thread_main, r, 64 * 1024);
    TR("[pthread_create %d by %d]\n", id, self());
    if (id < 0 || id >= MAXT) {
        free(r);
        return EAGAIN;
    }
    free(threads[id]);
    threads[id] = r;
    *t = id;
    return 0;
}

int pthread_join(pthread_t t, void **ret) {
    fk_thread_join(t);
    if (ret) *ret = t > 0 && t < MAXT && threads[t] ? threads[t]->ret : NULL;
    return 0;
}
int pthread_detach(pthread_t t) {
    (void)t;
    return 0;
}
pthread_t pthread_self(void) { return self(); }
int pthread_equal(pthread_t a, pthread_t b) { return a == b; }
void pthread_exit(void *ret) {
    if (threads[self()]) threads[self()]->ret = ret;
    fk_thread_exit();
    for (;;) {}
}
int pthread_attr_init(void *a) {
    (void)a;
    return 0;
}
int pthread_attr_destroy(void *a) {
    (void)a;
    return 0;
}
int pthread_attr_setdetachstate(void *a, int s) {
    (void)a, (void)s;
    return 0;
}
int pthread_attr_setstacksize(void *a, size_t n) {
    (void)a, (void)n;
    return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *a) {
    a->type = 0;
    return 0;
}
int pthread_mutexattr_destroy(pthread_mutexattr_t *a) {
    (void)a;
    return 0;
}
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int type) {
    a->type = type;
    return 0;
}
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a) {
    m->locked = 0, m->owner = -1, m->count = 0, m->type = a ? a->type : 0;
    return 0;
}
int pthread_mutex_destroy(pthread_mutex_t *m) {
    (void)m;
    return 0;
}
int pthread_mutex_trylock(pthread_mutex_t *m) {
    const int me = self();
    if (m->locked && m->owner == me && m->type == 1) {
        m->count++;
        return 0;
    }
    if (m->locked) return EBUSY;
    m->locked = 1, m->owner = me, m->count = 1;
    return 0;
}
int pthread_mutex_lock(pthread_mutex_t *m) {
    unsigned n = 0;
    while (pthread_mutex_trylock(m) == EBUSY) {
        if (++n == 100000) TR("[mutex %p: %d waits for %d]\n", (void *)m, self(), m->owner);
        fk_thread_yield();
    }
    return 0;
}
int pthread_mutex_unlock(pthread_mutex_t *m) {
    if (m->count > 1) {
        m->count--;
        return 0;
    }
    m->locked = 0, m->owner = -1, m->count = 0;
    return 0;
}

static long long now_ns(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000000000ll + tv.tv_usec * 1000ll;
}

int pthread_mutex_timedlock(pthread_mutex_t *m, const struct timespec *t) {
    const long long until = t->tv_sec * 1000000000ll + t->tv_nsec;
    while (pthread_mutex_trylock(m) == EBUSY) {
        if (now_ns() >= until) return ETIMEDOUT;
        fk_thread_yield();
    }
    return 0;
}

int pthread_cond_init(pthread_cond_t *c, const void *a) {
    (void)a;
    c->seq = 0;
    return 0;
}
int pthread_cond_destroy(pthread_cond_t *c) {
    (void)c;
    return 0;
}
int pthread_cond_signal(pthread_cond_t *c) {
    c->seq++;
    return 0;
}
int pthread_cond_broadcast(pthread_cond_t *c) {
    c->seq++;
    return 0;
}
/* the mutex let go while it waits: the others run (it yields) and take it */
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
    TR("[cond_wait %p by %d]\n", (void *)c, self());
    const unsigned s = c->seq;
    const int count = m->count;
    m->count = 1;
    pthread_mutex_unlock(m);
    while (c->seq == s) fk_thread_yield();
    pthread_mutex_lock(m);
    m->count = count;
    return 0;
}
int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t) {
    const long long until = t->tv_sec * 1000000000ll + t->tv_nsec;
    const unsigned s = c->seq;
    const int count = m->count;
    int r = 0;
    m->count = 1;
    pthread_mutex_unlock(m);
    while (c->seq == s) {
        if (now_ns() >= until) {
            r = ETIMEDOUT;
            break;
        }
        fk_thread_yield();
        fk_sleep_ms(0);
    }
    pthread_mutex_lock(m);
    m->count = count;
    return r;
}

int pthread_key_create(int *k, void (*dtor)(void *)) {
    (void)dtor;
    if (keys_used >= KEYS) return EAGAIN;
    *k = keys_used++;
    return 0;
}
int pthread_key_delete(int k) {
    (void)k;
    return 0;
}
void *pthread_getspecific(int k) { return k >= 0 && k < KEYS ? specific[self()][k] : NULL; }
int pthread_setspecific(int k, const void *v) {
    if (k < 0 || k >= KEYS) return EINVAL;
    specific[self()][k] = (void *)v;
    return 0;
}
int pthread_once(pthread_once_t *o, void (*fn)(void)) {
    if (!*o) {
        *o = 1;
        fn();
    }
    return 0;
}
int sched_yield(void) {
    fk_thread_yield();
    return 0;
}

/* 64-bit atomics: no 64-bit exclusives on the M33, and the threads switch only at waits */
uint64_t __sync_add_and_fetch_8(volatile void *p, uint64_t v) { return *(volatile uint64_t *)p += v; }
_Bool __sync_bool_compare_and_swap_8(volatile void *p, uint64_t o, uint64_t n) {
    volatile uint64_t *q = p;
    if (*q != o) return 0;
    *q = n;
    return 1;
}

/* ---- time ---- */

int clock_gettime(int clock, struct timespec *t) {
    if (clock == CLOCK_MONOTONIC) {
        const unsigned long long us = fk_time_us();
        t->tv_sec = (time_t)(us / 1000000), t->tv_nsec = (long)(us % 1000000) * 1000;
    } else {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        t->tv_sec = tv.tv_sec, t->tv_nsec = tv.tv_usec * 1000;
    }
    return 0;
}
int nanosleep(const struct timespec *t, struct timespec *rem) {
    TR("[sleep %ld ms by %d]\n", (long)(t->tv_sec * 1000 + t->tv_nsec / 1000000), self());
    fk_sleep_ms((unsigned)(t->tv_sec * 1000 + t->tv_nsec / 1000000));
    if (rem) rem->tv_sec = 0, rem->tv_nsec = 0;
    return 0;
}

/* ---- files: stat as POSIX has it; descriptors 0..2 are the console ---- */

unsigned frank_stat_calls, frank_stat_us;   /* (java.trace) */
int frank_stat(const char *path, struct frank_stat *out) {
    struct stat st;
    const unsigned long long t0 = fk_time_us();
    const int bad = stat(path, &st);
    frank_stat_calls++, frank_stat_us += (unsigned)(fk_time_us() - t0);
    if (bad) {
        errno = ENOENT;
        return -1;
    }
    memset(out, 0, sizeof *out);
    out->st_mode = (unsigned)st.st_mode | 0644;
    out->st_size = st.st_size;
    out->st_nlink = 1;
    out->st_blksize = 512;
    out->st_blocks = (st.st_size + 511) / 512;
    out->st_atime = out->st_mtime = out->st_ctime = st.st_mtime;
    return 0;
}
int frank_fstat(int fd, struct frank_stat *out) {
    memset(out, 0, sizeof *out);
    out->st_mode = 0020000 | 0666;   /* a character device (the console) */
    (void)fd;
    return 0;
}

long read(int fd, void *b, size_t n) {
    if (fd != 0 || !n) return -1;
    const int c = getchar();
    if (c < 0) return 0;
    *(char *)b = (char)c;
    return 1;
}
long write(int fd, const void *b, size_t n) {
    if (fd == 1 || fd == 2) return (long)fwrite(b, 1, n, fd == 1 ? stdout : stderr);
    return -1;
}
int close(int fd) {
    (void)fd;
    return 0;
}
void _exit(int code) { exit(code); }
int fsync(int fd) {
    (void)fd;
    return 0;
}
int ftruncate(int fd, long n) {
    (void)fd, (void)n;
    errno = ENOSYS;
    return -1;
}
int fileno(FILE *f) { return f == stdin ? 0 : f == stdout ? 1 : f == stderr ? 2 : 3; }
FILE *fdopen(int fd, const char *mode) {
    (void)mode;
    return fd == 0 ? stdin : fd == 1 ? stdout : fd == 2 ? stderr : NULL;
}
FILE *popen(const char *cmd, const char *mode) {
    (void)cmd, (void)mode;
    return NULL;
}
int pclose(FILE *f) {
    (void)f;
    return -1;
}
FILE *freopen(const char *path, const char *mode, FILE *f) {
    if (f && f != stdin && f != stdout && f != stderr) fclose(f);
    return fopen(path, mode);
}
char *realpath(const char *path, char *resolved) {
    char cwd[256];
    static char buf[512];
    char *out = resolved ? resolved : buf;
    if (path[0] == '/') {
        snprintf(out, 256, "%s", path);
    } else {
        if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/");
        snprintf(out, 256, "%s%s%s", cwd, cwd[strlen(cwd) - 1] == '/' ? "" : "/", path);
    }
    return out;
}
long sysconf(int name) {
    return name == 30 ? 4096 : 1;     /* the page, one processor */
}
int gethostname(char *name, size_t n) {
    snprintf(name, n, "frank");
    return 0;
}
int ioctl(int fd, unsigned long req, ...) {
    (void)fd, (void)req;
    errno = ENOSYS;
    return -1;
}
int fcntl(int fd, int cmd, ...) {
    (void)fd, (void)cmd;
    return 0;
}

/* no processes */
int pipe(int fd[2]) {
    (void)fd;
    errno = ENOSYS;
    return -1;
}
int fork(void) {
    errno = ENOSYS;
    return -1;
}
int execvp(const char *f, char *const a[]) {
    (void)f, (void)a;
    return -1;
}
int execv(const char *f, char *const a[]) {
    (void)f, (void)a;
    return -1;
}
int dup2(int a, int b) {
    (void)a, (void)b;
    return -1;
}
int getpid(void) { return 1; }
int kill(int pid, int sig) {
    (void)pid, (void)sig;
    return -1;
}
