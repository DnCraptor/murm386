/* Owner of the independent PM32 arena. Only core0, no guest execution
 * between begin and end except the native chain itself. */
#ifndef FDOS_PM32_CACHE_H
#define FDOS_PM32_CACHE_H
#include "pm32_native.h"
#ifndef XLAT_PM32
#define XLAT_PM32 0
#endif
#if XLAT_PM32
/* Reserve metadata + a ring of at least minimum bytes, not exceeding
 * *arena_size. On success report the actual ring size in *arena_size. */
void *xlat_pm32_alloc(size_t metadata, uint32_t minimum, uint32_t *arena_size);
void xlat_sync_code(void *start, uint32_t len);
/* Returns a live Thumb entry (zero on miss/refusal). If nonzero, end() is
 * mandatory, even when the deadline/IRQ prevents actual execution. */
uint32_t pm32_cache_begin(pm32_runtime_t *rt, bool *compile_allowed);
uint32_t pm32_cache_entry(void);
uint32_t pm32_cache_arena_size(void);
void pm32_cache_end(void);
void pm32_cache_flush(void);
/* RM16 code/HLE bitmap publication, rebuild or reset (core0 only). */
void pm32_cache_rm16_changed(void);
/* False while a native frame still owns the arena. */
bool pm32_cache_release(void);
typedef struct {
    uint32_t translations, rejected, evicted, invalid, checks, checked_bytes;
    uint32_t entries, refills, misses, insns, us, compile_us, alloc_failed;
    uint32_t init_failed;
} pm32_stats_t;
extern pm32_stats_t pm32_stats;
#endif
#endif
