/* Owner of the independent PM32 arena. Only core0, no guest execution
 * between begin and end except the native chain itself. */
#ifndef FDOS_PM32_CACHE_H
#define FDOS_PM32_CACHE_H
#include "pm32_native.h"
#ifndef XLAT_PM32
#define XLAT_PM32 0
#endif
#if XLAT_PM32
#if XLAT_PM32_PAGED
extern bool pm32_paged_enabled;
/* Reserve the bottom of unused RAM_4_EXT before extending the core0 stack.
 * Returns the new stack floor. The cache is initialized on first PM32 use. */
uintptr_t pm32_cache_reserve_sram(uintptr_t base, uintptr_t limit);
#endif
/* Reserve metadata + a ring of at least minimum bytes, not exceeding
 * *arena_size. On success report the actual ring size in *arena_size. */
void *xlat_pm32_alloc(size_t metadata, uint32_t minimum, uint32_t *arena_size);
/* RM16 mirror loan, valid until PM32 is released; zero size if unavailable. */
uint8_t *xlat_pm32_sram(uint32_t *size);
/* Credit actual guest execution time; do not charge host idle time. */
void pm32_cache_credit(uint32_t us);
void xlat_sync_code(void *start, uint32_t len);
/* Returns a live Thumb entry (zero on miss/refusal). If nonzero, end() is
 * mandatory, even when the deadline/IRQ prevents actual execution. */
uint32_t pm32_cache_begin(pm32_runtime_t *rt, bool *compile_allowed);
/* Only immediately after end(), within the same native CPU context: no
 * interpreter, device, DOS, or other external writer may have executed. */
uint32_t pm32_cache_continue(pm32_runtime_t *rt, bool *compile_allowed);
/* Cheap admission before marshalling CPU state. False consumes a cold
 * sample; true still requires begin() and full source validation. */
bool pm32_cache_probe(const uint8_t *mem,uint32_t low_end,uint32_t ext_end,
                      uint32_t ip,bool can_compile);
/* Published target hints for XRIP. Keep the common negative branch probe
 * inline: one tag load, with a live-index call only on a matching EIP. */
#if XLAT_PM32_PAGED
#define PM32_RESUME_SLOTS 128u
#else
#define PM32_RESUME_SLOTS 1024u
#endif
extern const uint32_t *pm32_resume_tags;
bool pm32_cache_resume_live(uint32_t ip);
static inline bool pm32_cache_resume_hint(uint32_t ip)
{
    const uint32_t *tags=pm32_resume_tags;
    return tags && tags[(ip^(ip>>10)^(ip>>20))&(PM32_RESUME_SLOTS-1u)]==ip+1u &&
           pm32_cache_resume_live(ip);
}
bool pm32_cache_has_entry(uint32_t ip);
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
    uint32_t sram_promotions, sram_hits, sram_copy_us;
    uint32_t ctx_calls, ctx_runs, ctx_us, gate_skips, resume_cuts, side_misses, pass_reuses;
    uint32_t short_runs;
#if XLAT_LOG || XLAT_PAGING_LOG
    uint32_t exit_count[4];
#endif
#if XLAT_LOG
    uint32_t side_memory, side_code, reject_decode, reject_native;
    uint32_t mode_skip, moment_skip, stack_skip, xrip_steps, profile_lost;
#endif
} pm32_stats_t;
/* Same direct-QSPI VGA256/HSTX placement as the PC sampler. These
 * objects have static zero initialization: use the crt0-copied scratch_y
 * section, not scratch_y_noinit. Other builds retain ordinary BSS. */
#if defined(NO_PAGING) && defined(VGA256) && defined(M2P2_HSTX_AUDIO) && !defined(XLAT_HOST_TEST)
#define PM32_SRAM_DATA(name) __attribute__((section(".scratch_y.pm32_" #name)))
#else
#define PM32_SRAM_DATA(name)
#endif
extern pm32_stats_t pm32_stats;
#if XLAT_LOG
/* Bounded full-EIP samples: exact counts for retained keys; collisions
 * discard previous keys, counted in profile_lost. Bytes are little-endian. */
enum { PM32_PROF_SIDE=1, PM32_PROF_MEMORY, PM32_PROF_CODE,
       PM32_PROF_DECODE, PM32_PROF_BACKEND, PM32_PROF_XRIP };
#define PM32_PROF_SLOTS 32u
typedef struct { uint32_t ip, address, bytes, count, kind; } pm32_prof_t;
extern pm32_prof_t pm32_prof[PM32_PROF_SLOTS];
void pm32_profile_note(unsigned kind,uint32_t ip,uint32_t address,
                       const uint8_t *mem,uint32_t low_end,uint32_t ext_end);
#endif
#endif
#endif
