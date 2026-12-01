/* RP2350, core0, direct PSRAM. Only source bytes, never native code. */
#ifndef FDOS_PM32_MPU_H
#define FDOS_PM32_MPU_H
#include <stdbool.h>
#include <stdint.h>

#define PM32_MPU_SLOTS 8u
#define PM32_MPU_WARM_CHECKS 8u
#define PM32_MPU_BASE 0x11000000u
#define PM32_MPU_END  0x12000000u

typedef struct {
    volatile uint32_t token; /* zero = no guarantee, including after a fault */
    uint32_t lo, hi;          /* host addresses, half-open, 32-byte aligned */
    uint32_t score, last_pass;
    uint8_t hw;
} pm32_mpu_slot_t;
typedef struct {
    uint32_t hits, saved_bytes, installs, evictions, faults, unavailable;
} pm32_mpu_stats_t;
extern pm32_mpu_slot_t pm32_mpu_slots[PM32_MPU_SLOTS];
extern pm32_mpu_stats_t pm32_mpu_stats;
extern volatile uint32_t pm32_mpu_fault_epoch;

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

/* Reserve protection BEFORE comparing source. A new user of an existing
 * containing region still has to compare its own immutable snapshot once.
 * The caller must verify the returned token again after the comparison. */
unsigned pm32_mpu_prepare(uint32_t lo,uint32_t hi,uint32_t pass,
                           uint32_t weight,uint32_t *token);
void pm32_mpu_clear(void);
/* Cache owner: a native writer may only fault on an as-yet unvalidated
 * page. Return false rather than resume stale published native links. */
bool pm32_mpu_fault_safe(uint32_t lo,uint32_t hi);
#endif
