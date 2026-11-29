/** Statistical PC sampling profiler for core0. See pcsample.c. */
#ifndef PCSAMPLE_H
#define PCSAMPLE_H
#include <stdint.h>
#include <stdbool.h>

#if PC_SAMPLE
#include "pcsample_hist.h"
extern ps_bucket_t ps_hist[PS_BUCKETS];
extern volatile uint32_t ps_total;
extern uint32_t ps_classes[PS_CLASSES];
extern uint32_t ps_thread_psp;

void ps_init(uint32_t sys_hz, uint32_t sample_hz);
void ps_stop(void);
/* Publish real allocated ranges; size=0 disables a range. */
void ps_set_arenas(uint32_t l1, uint32_t l1_size, uint32_t l1_tramp,
                   uint32_t l2, uint32_t l2_size, uint32_t l2_tramp);
/* Core0 only. Pause at a safe point, dump, then start a fresh interval.
 * Return value means an initialized interval, not the hardware ENABLE bit.
 * The SD write itself is excluded from the next measurement. */
bool ps_pause(void);
void ps_dump(void (*emit)(const char *, ...));
void ps_restart(void);
#else
static inline void ps_init(uint32_t a, uint32_t b) { (void)a; (void)b; }
static inline void ps_stop(void) {}
#endif
#endif
