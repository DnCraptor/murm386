/*
 * frank-dev — MicroPython's HAL for the port "frank": time and the console
 * from <fk.h> (mphal.c).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <fk.h>

static inline mp_uint_t mp_hal_ticks_ms(void) { return (mp_uint_t)(fk_time_us() / 1000); }
static inline mp_uint_t mp_hal_ticks_us(void) { return (mp_uint_t)fk_time_us(); }
static inline mp_uint_t mp_hal_ticks_cpu(void) { return (mp_uint_t)fk_time_us(); }
static inline void mp_hal_delay_ms(mp_uint_t ms) { fk_sleep_ms((unsigned)ms); }
static inline void mp_hal_delay_us(mp_uint_t us) {
    const unsigned long long end = fk_time_us() + us;
    while (fk_time_us() < end) {}
}
static inline void mp_hal_set_interrupt_char(int c) { (void)c; }
uint64_t mp_hal_time_ns(void);
