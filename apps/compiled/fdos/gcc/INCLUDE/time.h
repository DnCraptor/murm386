/* frank-dev: <time.h>. time() is the board's clock as seconds since 1970 in
 * its own (local) time, or -1 when it is not set; clock() counts milliseconds. */
#ifndef _TIME_H
#define _TIME_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef long long time_t;
typedef unsigned long clock_t;
#define CLOCKS_PER_SEC 1000
time_t time(time_t *t);
clock_t clock(void);
struct timespec {
    time_t tv_sec;
    long tv_nsec;
};
/* not in the firmware (a program that uses them has its own) */
int clock_gettime(int clock, struct timespec *t);
int nanosleep(const struct timespec *t, struct timespec *rem);
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
struct tm {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
};
struct tm *gmtime(const time_t *t);
struct tm *localtime(const time_t *t);    /* the same: the clock is local time already */
struct tm *gmtime_r(const time_t *t, struct tm *r);
struct tm *localtime_r(const time_t *t, struct tm *r);
time_t mktime(struct tm *tm);
size_t strftime(char *s, size_t n, const char *fmt, const struct tm *tm);
double difftime(time_t a, time_t b);
char *asctime(const struct tm *tm);
char *ctime(const time_t *t);
#ifdef __cplusplus
}
#endif
#endif
