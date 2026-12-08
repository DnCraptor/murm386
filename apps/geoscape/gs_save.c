/*
 * Native GEOSCAPE: the game's clock and the saved game's files.
 *
 * IGLOB.DAT (int32 each): month (0..11), weekday (0 = Sunday), day, hour,
 * minute, second, ...; the year is in SAVEINFO.DAT at 0x1C (uint16).
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

static int month_days(int month, int year)
{
    static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 1 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))
        return 29;
    return days[month];
}

void gs_time_step(gs_time *t, int seconds)
{
    t->second += seconds;
    while (t->second >= 60) {
        t->second -= 60;
        if (++t->minute < 60)
            continue;
        t->minute = 0;
        if (++t->hour < 24)
            continue;
        t->hour = 0;
        t->weekday = (t->weekday + 1) % 7;
        if (++t->day <= month_days(t->month, t->year))
            continue;
        t->day = 1;
        if (++t->month < 12)
            continue;
        t->month = 0;
        ++t->year;
    }
}

static int32_t le32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
                     (uint32_t)p[3] << 24);
}

bool gs_load_time(const char *dir, gs_time *t)
{
    char path[64];
    uint8_t iglob[24], year[2];

    snprintf(path, sizeof(path), "%s/IGLOB.DAT", dir);
    if (!gs_read_file(path, 0, iglob, sizeof(iglob)))
        return false;
    snprintf(path, sizeof(path), "%s/SAVEINFO.DAT", dir);
    if (!gs_read_file(path, 0x1c, year, sizeof(year)))
        return false;
    *t = (gs_time){
        .year = year[0] | year[1] << 8,
        .month = le32(iglob + 0x00),
        .weekday = le32(iglob + 0x04),
        .day = le32(iglob + 0x08),
        .hour = le32(iglob + 0x0c),
        .minute = le32(iglob + 0x10),
        .second = le32(iglob + 0x14),
    };
    return t->month >= 0 && t->month < 12 && t->weekday >= 0 && t->weekday < 7 &&
           t->day >= 1 && t->day <= 31 && t->hour >= 0 && t->hour < 24 &&
           t->minute >= 0 && t->minute < 60 && t->second >= 0 && t->second < 60;
}
