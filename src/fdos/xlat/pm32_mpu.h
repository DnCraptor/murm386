/* RP2350, core0, direct PSRAM. Only source bytes, never native code.
 * Clients: PM32 translations (pm32_cache.c) and RM16 HLE bindings
 * (xlat_cache.c). One region may cover several sources and the
 * never-translated bytes between them (see pm32_mpu_plan). */
#ifndef FDOS_PM32_MPU_H
#define FDOS_PM32_MPU_H
#include <stdbool.h>
#include <stdint.h>

#define PM32_MPU_SLOTS 8u
#define PM32_MPU_WARM_CHECKS 8u
#define PM32_MPU_BASE 0x11000000u
#define PM32_MPU_END  0x12000000u
/* Coalescing: a region may grow over a gap of at most MERGE_GAP bytes to
 * cover another source, up to MAX_SPAN in total, but never over a granule
 * written (faulted) recently. Assumptions, to be tuned by PMBENCH. */
#define PM32_MPU_MERGE_GAP (16u*1024u)
#define PM32_MPU_MAX_SPAN  (64u*1024u)
#define PM32_MPU_WRITE_GRAIN 256u
#define PM32_MPU_WRITE_HISTORY 16u

/* Same direct-QSPI HSTX placement as the PM32 statistics. */
#if defined(NO_PAGING) && defined(M2P2_HSTX_AUDIO) && \
    !defined(XLAT_HOST_TEST) && !defined(PM32_MPU_POLICY_TEST)
#define PM32_MPU_SRAM_DATA(name) __attribute__((section(".scratch_y.pm32_mpu_" #name)))
#else
#define PM32_MPU_SRAM_DATA(name)
#endif

typedef struct {
    volatile uint32_t token; /* zero = no guarantee, including after a fault */
    uint32_t lo, hi;          /* host addresses, half-open, 32-byte aligned */
    uint32_t score, last_pass;
    uint8_t hw;
} pm32_mpu_slot_t;
typedef struct {
    uint32_t hits, saved_bytes, installs, evictions, faults, unavailable;
} pm32_mpu_stats_t;
/* Coalescing and HLE counters (LOG). */
typedef struct {
    uint32_t extends, extend_bytes, shares, hle_hits, hle_saved_bytes, hle_installs;
} pm32_mpu_stats2_t;
extern pm32_mpu_slot_t pm32_mpu_slots[PM32_MPU_SLOTS];
extern pm32_mpu_stats_t pm32_mpu_stats;
extern pm32_mpu_stats2_t pm32_mpu_stats2;
extern volatile uint32_t pm32_mpu_fault_epoch;
/* Every token revocation (fault, eviction, clear) advances it by one. */
extern volatile uint32_t pm32_mpu_revocations;
/* Shared time base of all clients for score decay: PM32 fresh passes and
 * HLE calls each advance it by one. */
extern uint32_t pm32_mpu_clock;
/* Granules (host address & ~(GRAIN-1)) of the latest owned faults, written
 * only by the fault handler. Zero = empty. */
extern volatile uint32_t pm32_mpu_written[PM32_MPU_WRITE_HISTORY];
extern volatile uint32_t pm32_mpu_written_next;

/* Called only after the native write guard has been established. A slot
 * number is one-based; tokens never repeat, even across cache flushes. */
static inline bool pm32_mpu_trusted(unsigned slot,uint32_t token)
{
    const unsigned i=slot-1u;
    return i<PM32_MPU_SLOTS && token && pm32_mpu_slots[i].token==token;
}
static inline uint32_t pm32_mpu_rank(const pm32_mpu_slot_t *s,uint32_t pass)
{
    /* One halving per 32 passes without a validation hit. */
    const uint32_t age=(pass-s->last_pass)>>5;
    return age>=24u?0:s->score>>age;
}
static inline void pm32_mpu_hit(unsigned slot,uint32_t bytes,uint32_t pass)
{
    pm32_mpu_slot_t *s=&pm32_mpu_slots[slot-1u];
    /* The common case has no decay at all. Compute the rank only after
     * an idle interval; a saturated hot score needs no SRAM store. */
    if(pass-s->last_pass>=32u) {
        const uint32_t score=pm32_mpu_rank(s,pass)+bytes;
        s->score=score>0xffffffu?0xffffffu:score;
    } else if(s->score<0xffffffu) {
        const uint32_t score=s->score+bytes;
        s->score=score>0xffffffu?0xffffffu:score;
    }
    s->last_pass=pass;
#if XLAT_LOG || defined(PM32_MPU_POLICY_TEST)
    ++pm32_mpu_stats.hits;
    pm32_mpu_stats.saved_bytes+=bytes;
#endif
}

/* Diagnostic builds only. Sample fresh-pass validation at jittered
 * intervals (mean 64), without masking IRQs or resetting CYCCNT. */
#if XLAT_LOG && XLAT_MPU_TIMING && !defined(XLAT_HOST_TEST) && !defined(PM32_MPU_POLICY_TEST)
#define PM32_MPU_TIMING 1
enum { PM32_TIME_HIT, PM32_TIME_FALLBACK, PM32_TIME_CMP_SRAM,
       PM32_TIME_CMP_PSRAM, PM32_TIME_COUNT };
typedef struct {
    uint32_t n, bytes, min, max;
    uint64_t cycles;
} pm32_mpu_timing_t;
extern pm32_mpu_timing_t pm32_mpu_timing[PM32_TIME_COUNT];
extern uint32_t pm32_mpu_sample_due, pm32_mpu_dwt_status, pm32_mpu_dwt_overhead;
bool pm32_mpu_sample_arm(void);
void pm32_mpu_record(unsigned kind,uint32_t cycles,uint32_t bytes);
static inline bool pm32_mpu_sample(void)
{
    return pm32_mpu_dwt_status!=2u && !--pm32_mpu_sample_due && pm32_mpu_sample_arm();
}
static inline uint32_t pm32_mpu_cycles(void)
{
    __asm volatile("" ::: "memory");
    const uint32_t n=*(volatile uint32_t *)(uintptr_t)0xe0001004u;
    __asm volatile("" ::: "memory");
    return n;
}
#else
#define PM32_MPU_TIMING 0
#endif

/* Pure placement decision, host-testable. Slots with a zero token are
 * free. reserved[] are pre-existing MPU regions (half-open). written[]
 * holds granule bases of recent faults (zero = empty).
 * - SHARE: [lo,hi) lies inside a live region: use its token;
 * - EXTEND: grow a live region to [lo,hi) of the plan, a superset of both,
 *   over a gap <= MERGE_GAP, total <= MAX_SPAN, without touching another
 *   region, a reserved one, or a written granule outside both ranges;
 * - NEW: a free hardware slot; EVICT: replace the lowest-ranked region
 *   when weight exceeds its rank; NONE: no protection. */
enum { PM32_MPU_NONE, PM32_MPU_SHARE, PM32_MPU_EXTEND, PM32_MPU_NEW, PM32_MPU_EVICT };
typedef struct { uint8_t kind, slot; uint32_t lo, hi; } pm32_mpu_plan_t;
static inline bool pm32_mpu_overlap(uint32_t lo,uint32_t hi,uint32_t a,uint32_t b)
{
    return lo<b && a<hi;
}
static inline pm32_mpu_plan_t pm32_mpu_plan(const pm32_mpu_slot_t *slots,unsigned n,
    const uint32_t *res_lo,const uint32_t *res_hi,unsigned n_res,
    const volatile uint32_t *written,unsigned n_written,
    uint32_t lo,uint32_t hi,uint32_t pass,uint32_t weight)
{
    pm32_mpu_plan_t p={PM32_MPU_NONE,0,lo,hi};
    for(unsigned i=0;i<n_res;i++)
        if(pm32_mpu_overlap(lo,hi,res_lo[i],res_hi[i])) return p;
    unsigned free_slot=n, victim=n, grow=n, overlapping=0;
    uint32_t lowest=UINT32_MAX, best_growth=UINT32_MAX, glo=0, ghi=0;
    for(unsigned i=0;i<n;i++) {
        const pm32_mpu_slot_t *s=&slots[i];
        if(!s->token) { if(free_slot==n) free_slot=i; continue; }
        if(lo>=s->lo&&hi<=s->hi) { p.kind=PM32_MPU_SHARE; p.slot=(uint8_t)i; return p; }
        if(pm32_mpu_overlap(lo,hi,s->lo,s->hi)) ++overlapping;
        const uint32_t rank=pm32_mpu_rank(s,pass);
        if(rank<lowest) { lowest=rank; victim=i; }
        /* Union and the gap between the two ranges (zero if they meet). */
        const uint32_t ulo=lo<s->lo?lo:s->lo, uhi=hi>s->hi?hi:s->hi;
        const uint32_t gap=lo>=s->hi?lo-s->hi:s->lo>=hi?s->lo-hi:0u;
        if(gap>PM32_MPU_MERGE_GAP || uhi-ulo>PM32_MPU_MAX_SPAN) continue;
        bool ok=true;
        for(unsigned j=0;ok&&j<n;j++)
            if(j!=i&&slots[j].token&&pm32_mpu_overlap(ulo,uhi,slots[j].lo,slots[j].hi)) ok=false;
        for(unsigned j=0;ok&&j<n_res;j++)
            if(pm32_mpu_overlap(ulo,uhi,res_lo[j],res_hi[j])) ok=false;
        for(unsigned j=0;ok&&j<n_written;j++) {
            const uint32_t w=written[j];
            if(!w) continue;
            const uint32_t we=w+PM32_MPU_WRITE_GRAIN;
            /* Only bytes added by the merge matter: a write inside either
             * source is the source's own business (self-modifying code). */
            if(pm32_mpu_overlap(ulo,uhi,w,we) && !pm32_mpu_overlap(lo,hi,w,we) &&
               !pm32_mpu_overlap(s->lo,s->hi,w,we)) ok=false;
        }
        const uint32_t growth=(uhi-ulo)-(s->hi-s->lo);
        if(ok && growth<best_growth) { best_growth=growth; grow=i; glo=ulo; ghi=uhi; }
    }
    if(grow<n) {
        p.kind=PM32_MPU_EXTEND; p.slot=(uint8_t)grow; p.lo=glo; p.hi=ghi;
        return p;
    }
    /* Armv8-M forbids overlapping enabled regions. */
    if(overlapping) return p;
    if(free_slot<n) { p.kind=PM32_MPU_NEW; p.slot=(uint8_t)free_slot; return p; }
    if(victim<n && weight>lowest) { p.kind=PM32_MPU_EVICT; p.slot=(uint8_t)victim; }
    return p;
}

/* Reserve protection BEFORE comparing source. A new user of an existing
 * containing region still has to compare its own immutable snapshot once.
 * The caller must verify the returned token again after the comparison. */
unsigned pm32_mpu_prepare(uint32_t lo,uint32_t hi,uint32_t pass,
                           uint32_t weight,uint32_t *token);
/* Only an existing region that already contains [lo,hi): no install, no
 * admission threshold. The caller still compares its source once. */
unsigned pm32_mpu_share(uint32_t lo,uint32_t hi,uint32_t *token);
static inline uint32_t pm32_mpu_tick(void) { return ++pm32_mpu_clock; }
void pm32_mpu_clear(void);
/* No access at all to n ranges of host addresses in the PSRAM: whoever does it
 * comes to past_fault(), in the exception, before the access; that is done
 * again behind it. It has to move the hole, or to open them all. False: no
 * room. While there are holes nobody else gets a region. */
#define PM32_MPU_HOLES 7u
bool pm32_mpu_shut(const uint32_t (*range)[2],unsigned n);
void pm32_mpu_open(void);
void pm32_mpu_move(unsigned hole,uint32_t lo,uint32_t hi);
void past_fault(uint32_t host,unsigned hole);
/* Cache owner: a native writer may only fault on an as-yet unvalidated
 * page. Return false rather than resume stale published native links. */
bool pm32_mpu_fault_safe(uint32_t lo,uint32_t hi);
#endif
