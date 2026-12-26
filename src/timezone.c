/*
 * The time zone of the TZ variable, as POSIX writes it:
 *
 *   EET-2                                  no summer time
 *   EET-2EEST                              with summer time, see below
 *   CET-1CEST,M3.5.0/2,M10.5.0/3           with the days of the change
 *
 * The number is what makes UTC out of the local time, so it is negative east
 * of Greenwich. Without the days of the change POSIX leaves them open. Here
 * the zones of America have the American ones, all others the European ones.
 */
#include "timezone.h"
#include "misc.h"

/* Day `wday` (0 is Sunday) of week `week` (5 is the last one) of a month, and
 * the local time in seconds, which can be negative or more than a day */
struct change {
    uint32_t month, week, wday;
    int32_t time;
};

/* SET keeps the blanks at the end of its line */
static bool at_end(const char *p)
{
    while (*p == ' ')
        ++p;
    return !*p;
}

/* A name of three letters or more, or any text in <> */
static bool skip_name(const char **p)
{
    const char *s = *p;
    if (*s == '<') {
        while (*s && *s != '>')
            ++s;
        if (!*s)
            return false;
        *p = s + 1;
        return true;
    }
    while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))
        ++s;
    const bool valid = s - *p >= 3;
    *p = s;
    return valid;
}

static bool number(const char **p, uint32_t min, uint32_t max, uint32_t *value)
{
    const char *start = *p;
    uint32_t v = 0;
    while (**p >= '0' && **p <= '9' && v <= max)
        v = v * 10u + (uint32_t)(*(*p)++ - '0');
    *value = v;
    return *p != start && v >= min && v <= max;
}

/* [+-]hours[:minutes[:seconds]] */
static bool time_value(const char **p, uint32_t max_hours, int32_t *seconds)
{
    const bool negative = **p == '-';
    uint32_t hours, minutes = 0, rest = 0;
    if (negative || **p == '+')
        ++*p;
    if (!number(p, 0, max_hours, &hours))
        return false;
    if (**p == ':') {
        ++*p;
        if (!number(p, 0, 59, &minutes))
            return false;
        if (**p == ':') {
            ++*p;
            if (!number(p, 0, 59, &rest))
                return false;
        }
    }
    *seconds = (int32_t)(hours * 3600u + minutes * 60u + rest);
    if (negative)
        *seconds = -*seconds;
    return true;
}

/* ,Mmonth.week.day[/time] */
static bool change_rule(const char **p, struct change *c)
{
    if (*(*p)++ != ',' || *(*p)++ != 'M' || !number(p, 1, 12, &c->month) ||
        *(*p)++ != '.' || !number(p, 1, 5, &c->week) ||
        *(*p)++ != '.' || !number(p, 0, 6, &c->wday))
        return false;
    c->time = 7200;
    if (**p != '/')
        return true;
    ++*p;
    return time_value(p, 167, &c->time);
}

/* The moment of the change; `offset` is the one that is valid before it */
static int64_t change_utc(const struct change *c, int32_t year, int32_t offset)
{
    int32_t day = rtc_days_from_civil(year, c->month, 1);
    const int32_t next = c->month == 12 ? rtc_days_from_civil(year + 1, 1, 1)
                                        : rtc_days_from_civil(year, c->month + 1, 1);
    /* 1970-01-01 was a Thursday */
    day += (int32_t)((c->wday + 7u - (uint32_t)(day + 4) % 7u) % 7u + (c->week - 1u) * 7u);
    if (day >= next)
        day -= 7;
    return (int64_t)day * 86400 + c->time - offset;
}

bool timezone_offset(const char *tz, uint32_t utc, int32_t *offset)
{
    int32_t standard, summer;
    if (!skip_name(&tz) || !time_value(&tz, 24, &standard))
        return false;
    standard = -standard;
    *offset = standard;
    if (at_end(tz))
        return true;

    if (!skip_name(&tz))
        return false;
    summer = standard + 3600;
    if (!at_end(tz) && *tz != ',') {
        if (!time_value(&tz, 24, &summer))
            return false;
        summer = -summer;
    }

    struct change begin = { 3, 2, 0, 7200 }, end = { 11, 1, 0, 7200 };
    if (!at_end(tz)) {
        if (!change_rule(&tz, &begin) || !change_rule(&tz, &end) || !at_end(tz))
            return false;
    } else if (standard > -3 * 3600 || standard < -10 * 3600) {
        /* All of Europe at 1:00 UTC */
        begin = (struct change){ 3, 5, 0, 3600 + standard };
        end = (struct change){ 10, 5, 0, 3600 + summer };
    }

    int32_t year;
    uint32_t month, day;
    rtc_civil_from_days((int32_t)(((int64_t)utc + standard + 86400) / 86400) - 1,
                        &year, &month, &day);
    const int64_t from = change_utc(&begin, year, standard);
    const int64_t to = change_utc(&end, year, summer);
    /* South of the equator the summer goes over the end of the year */
    const bool is_summer = from < to ? utc >= from && utc < to : utc >= from || utc < to;
    if (is_summer)
        *offset = summer;
    return true;
}
