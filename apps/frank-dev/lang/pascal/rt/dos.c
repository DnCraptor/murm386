/*
 * frank-dev — Turbo Pascal's Dos for p2c's C: the date and time from the
 * board's clock, FSplit; Exec does nothing (no DOS here).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <p2c/p2c.h>
#include <fk.h>
#include <sys/time.h>
#include <time.h>

#include "dos.h"

Void GetTime(unsigned short *hour, unsigned short *minute, unsigned short *second, unsigned short *csec) {
    /* the clock's seconds and the hundredths since they last changed (gettimeofday keeps them together) */
    struct timeval tv;
    gettimeofday(&tv, NULL);
    const long long s = tv.tv_sec;
    *hour = (unsigned short)(s / 3600 % 24), *minute = (unsigned short)(s / 60 % 60), *second = (unsigned short)(s % 60);
    *csec = (unsigned short)(tv.tv_usec / 10000);
}

Void GetDate(unsigned short *year, unsigned short *month, unsigned short *day, unsigned short *dow) {
    fk_time_t t;
    if (fk_rtc_get(&t)) t.year = 2026, t.mon = 1, t.day = 1;
    *year = (unsigned short)t.year, *month = (unsigned short)t.mon, *day = (unsigned short)t.day;
    /* Zeller's: 0 Sunday */
    int y = t.year, m = t.mon;
    if (m < 3) m += 12, y--;
    *dow = (unsigned short)((t.day + 13 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400 + 6) % 7);
}

Void FSplit(Char *fn, Char *dir, Char *name, Char *ext) {
    const char *sl = strrchr(fn, '/');
    if (!sl) sl = strrchr(fn, '\\');
    const char *base = sl ? sl + 1 : fn;
    const size_t dl = (size_t)(base - fn);
    memcpy(dir, fn, dl);
    dir[dl] = 0;
    const char *dot = strrchr(base, '.');
    const size_t nl = dot ? (size_t)(dot - base) : strlen(base);
    memcpy(name, base, nl);
    name[nl] = 0;
    strcpy(ext, dot ? dot : "");
}

Void Exec(Char *path, Char *cmdline) {
    (void)path, (void)cmdline;
}
