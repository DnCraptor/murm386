/* Owner of the independent PM32 arena. Only core0, no guest execution
 * between begin and end except the native chain itself. */
#ifndef FDOS_PM32_CACHE_H
#define FDOS_PM32_CACHE_H
#include "pm32_native.h"
#ifndef XLAT_PM32
#define XLAT_PM32 0
#endif
#if XLAT_PM32
/* Allocator/synchronization supplied by the existing XLAT owner. */
void *xlat_pm32_alloc(size_t size);
void xlat_sync_code(void *start, uint32_t len);
/* Returns a live Thumb entry (zero on miss/refusal). If nonzero, end() is
 * mandatory, even when the deadline/IRQ prevents actual execution. */
uint32_t pm32_cache_begin(pm32_runtime_t *rt, bool *compile_allowed);
uint32_t pm32_cache_entry(void);
void pm32_cache_end(void);
void pm32_cache_flush(void);
void pm32_cache_release(void);
typedef struct {
    uint32_t translations, rejected, evicted, invalid, checks, checked_bytes;
    uint32_t entries, refills, misses, insns, us, compile_us, alloc_failed;
} pm32_stats_t;
extern pm32_stats_t pm32_stats;
#endif
#endif
