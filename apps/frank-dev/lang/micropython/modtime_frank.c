/*
 * frank-dev — the time module's port part (extmod/modtime.c includes it):
 * the board's clock, local time, as seconds since 1970.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <time.h>

#include "py/obj.h"
#include "shared/timeutils/timeutils.h"

static mp_obj_t mp_time_time_get(void) {
    const time_t t = time(NULL);
    return mp_obj_new_int_from_ll(t > 0 ? t : 0);
}

static void mp_time_localtime_get(timeutils_struct_time_t *tm) {
    const time_t t = time(NULL);
    timeutils_seconds_since_epoch_to_struct_time((mp_timestamp_t)(t > 0 ? t : 0), tm);
}
