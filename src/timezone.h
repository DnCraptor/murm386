/*
 * The time zone of the TZ variable, as POSIX writes it: EET-2EEST.
 */
#ifndef TIMEZONE_H
#define TIMEZONE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Seconds to add to UTC (a Unix time) for the local time at that moment.
 * False when the text is not a time zone. */
bool timezone_offset(const char *tz, uint32_t utc, int32_t *offset);

#ifdef __cplusplus
}
#endif

#endif /* TIMEZONE_H */
