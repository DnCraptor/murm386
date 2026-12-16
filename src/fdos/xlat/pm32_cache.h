/* Owner of the independent PM32 arena. Only core0, no guest execution
 * between begin and end except the native chain itself. */
#ifndef FDOS_PM32_CACHE_H
#define FDOS_PM32_CACHE_H
#include "pm32_native.h"
#ifndef XLAT_PM32
#define XLAT_PM32 0
#endif
#if XLAT_PM32
#if XLAT_MPU
#include "pm32_mpu.h"
#endif
/* Cold observations of a root before it is compiled (including again after
 * eviction or invalidation). 1 compiles on the first eligible sample. */
#ifndef PM32_HOT_THRESHOLD
#define PM32_HOT_THRESHOLD 1u
#endif
/* Reserve metadata + a ring of at least minimum bytes, not exceeding
 * *arena_size. On success report the actual ring size in *arena_size. */
void *xlat_pm32_alloc(size_t metadata, uint32_t minimum, uint32_t *arena_size);
/* RM16 mirror loan, valid until PM32 is released; zero size if unavailable. */
uint8_t *xlat_pm32_sram(uint32_t *size);
/* Credit actual guest execution time; do not charge host idle time. */
void pm32_cache_credit(uint32_t us);
#if XLAT_PM32_POLL_AB
bool pm32_cache_preset(pm32_runtime_t *rt,uint32_t ip);
uint32_t pm32_cache_preset_count(void);
bool pm32_preset_low(uint32_t ip);
#endif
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
bool pm32_cache_probe_mode(const uint8_t *mem,uint32_t low_end,uint32_t ext_end,
                           uint32_t ip,bool can_compile,bool segmented);
/* Published target hints for XRIP. Keep the common negative branch probe
 * inline: one tag load, with a live-index call only on a matching EIP. */
#define PM32_RESUME_SLOTS 1024u
#define PM32_HINT_FLAT 0x40000000u
#define PM32_HINT_SEGMENTED 0x80000000u
#define PM32_HINT_IP_MASK 0x3fffffffu
extern const uint32_t *pm32_resume_tags;
bool pm32_cache_resume_live(uint32_t ip);
bool pm32_cache_resume_live_mode(uint32_t ip,bool segmented);
/* One raw tag load on the common negative branch path. Only a matching
 * EIP needs the caller to inspect the segment bases. */
static inline uint32_t pm32_cache_resume_candidate(uint32_t ip)
{
    const uint32_t *tags=pm32_resume_tags;
    if(!tags||ip>=0x1000000u) return 0;
    const uint32_t tag=tags[(ip^(ip>>10)^(ip>>20))&(PM32_RESUME_SLOTS-1u)];
    return (tag&PM32_HINT_IP_MASK)==ip+1u?tag:0u;
}
static inline bool pm32_cache_resume_hint_mode(uint32_t ip,bool segmented)
{
    const uint32_t tag=pm32_cache_resume_candidate(ip);
    return (tag&(segmented?PM32_HINT_SEGMENTED:PM32_HINT_FLAT)) &&
           pm32_cache_resume_live_mode(ip,segmented);
}
static inline bool pm32_cache_resume_hint(uint32_t ip)
{
    return pm32_cache_resume_hint_mode(ip,false);
}
/* A translated caller with an untranslated callee can re-enter on
 * every RET. Count branch exits of up to one block's worth of guest
 * instructions towards the cut limit. Periodic probes remain enabled.
 * Keep the old threshold for side exits and all other exit kinds. */
static inline bool pm32_rearm_cuts(uint32_t used,uint32_t exit_kind)
{
    return used>=8u && (used>PM32_BLOCK_INSNS || exit_kind!=XLAT_EXIT_BRANCH);
}
bool pm32_cache_has_entry(uint32_t ip);
uint32_t pm32_cache_entry(void);
uint32_t pm32_cache_arena_size(void);
void pm32_cache_end(void);
void pm32_cache_flush(void);
#if defined(XLAT_HOST_TEST) && !XLAT_MPU
/* Test stand-in for the MPU: a protected source range, a revocation. */
extern bool (*pm32_test_protected)(uint32_t lo,uint32_t len);
extern uint32_t pm32_test_revocations;
#endif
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
#if XLAT_LOG
    uint32_t arena_evicted, slot_evicted, free_placements, placement_us;
    uint32_t space_full, space_fragmented, space_slots, index_replaced;
    uint32_t space_need_bytes, space_victim_bytes;
    uint32_t compact_count, compact_refused, compact_moves, compact_bytes, compact_us;
    uint32_t compact_max_us; /* longest single attempt: a guest stall */
    uint32_t exit_count[4], side_memory, side_code, reject_decode, reject_native;
    uint32_t mode_skip, moment_skip, stack_skip, xrip_steps, profile_lost;
    uint32_t covered_skips; /* roots left to XRIP inside a live region */
    uint32_t links_kept;    /* links carried into a fresh pass */
    /* compile(): window snapshot, discovery, emission, source recheck,
     * publication (copy, index); placement is placement_us. */
    uint32_t compile_phase_us[5];
    /* Placement victims by LRU-2 class (cold: one validated pass), and
     * compilations of a root whose region was evicted in that class. */
    uint32_t evict_cold, evict_hot, recompile_cold, recompile_hot;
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
