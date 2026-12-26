#ifndef CORE0_PERIODIC_H
#define CORE0_PERIODIC_H

#include <stdbool.h>
#include <stdint.h>

/* Modular comparison of raw 32-bit microsecond deadlines. Both deadlines
 * and the current time must be within half a timer wrap of each other. */
static inline bool periodic_due(uint32_t now, uint32_t deadline)
{
    return (now - deadline) < UINT32_C(0x80000000);
}

static inline bool periodic_audio_first(uint32_t tsr, uint32_t audio, bool active)
{
    return active && !periodic_due(audio, tsr);
}

/* Core 0's tick comes when the PIT or the RTC need it (main.c): after a
 * write that may bring that nearer. */
void core0_tick_soon(void);

#endif
