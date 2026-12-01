/* Experimental ARMv8-M source write monitor. All ownership/metadata is in
 * ordinary SRAM. The fault handler never allocates, logs, or walks JIT
 * descriptors. Existing MPU regions, MAIR users and other faults are kept. */
#include "pm32_mpu.h"
#if !defined(__ARM_ARCH_8M_MAIN__)
#error XLAT_MPU requires Cortex-M33 (ARMv8-M Mainline)
#endif

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define REG8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define CPUID      REG32(0xd0000000u)
#define VTOR       REG32(0xe000ed08u)
#define SHPR_MEM   REG8 (0xe000ed18u)
#define SHCSR      REG32(0xe000ed24u)
#define CFSR       REG32(0xe000ed28u)
#define HFSR       REG32(0xe000ed2cu)
#define MMFAR      REG32(0xe000ed34u)
#define MPU_TYPE   REG32(0xe000ed90u)
#define MPU_CTRL   REG32(0xe000ed94u)
#define MPU_RNR    REG32(0xe000ed98u)
#define MPU_RBAR   REG32(0xe000ed9cu)
#define MPU_RLAR   REG32(0xe000eda0u)
#define MPU_MAIR(i) REG32(0xe000edc0u+4u*((i)>>2))
#define MEM_FAULT 0x82u /* DACCVIOL + MMARVALID, no stacking/fetch fault */
#define HF_FORCED (1u<<30)
#define ATTR_CODE 0xaau  /* Normal, inner/outer WT, read allocate */
#define HW_UNUSED 0xffu

pm32_mpu_slot_t pm32_mpu_slots[PM32_MPU_SLOTS];
pm32_mpu_stats_t pm32_mpu_stats;
volatile uint32_t pm32_mpu_fault_epoch;
#if PM32_MPU_TIMING
pm32_mpu_timing_t pm32_mpu_timing[PM32_TIME_COUNT];
uint32_t pm32_mpu_sample_due=1u, pm32_mpu_dwt_status, pm32_mpu_dwt_overhead;
static uint32_t sample_rng=0x12345678u;

bool pm32_mpu_sample_arm(void)
{
    /* Jitter the sampling period so repeated benchmark windows do not
     * deterministically select the same block or instruction phase. */
    sample_rng^=sample_rng<<13;
    sample_rng^=sample_rng>>17;
    sample_rng^=sample_rng<<5;
    pm32_mpu_sample_due=32u+(sample_rng&63u);
    if(pm32_mpu_dwt_status) return pm32_mpu_dwt_status==1u;
    if(CPUID!=0u) { pm32_mpu_dwt_status=2u; return false; }
    REG32(0xe000edfcu)|=1u<<24; /* DEMCR.TRCENA */
    __asm volatile("dsb sy\n isb sy" ::: "memory");
    if(REG32(0xe0001000u)&(1u<<25)) { /* DWT_CTRL.NOCYCCNT */
        pm32_mpu_dwt_status=2u; return false;
    }
    REG32(0xe0001000u)|=1u; /* CYCCNTENA; preserve other users */
    __asm volatile("dsb sy\n isb sy" ::: "memory");
    const uint32_t a=pm32_mpu_cycles();
    __asm volatile("nop\n nop\n nop\n nop" ::: "memory");
    if(pm32_mpu_cycles()==a) { pm32_mpu_dwt_status=2u; return false; }
    pm32_mpu_dwt_overhead=UINT32_MAX;
    for(unsigned i=0;i<16u;i++) {
        const uint32_t start=pm32_mpu_cycles();
        const uint32_t delta=pm32_mpu_cycles()-start;
        if(delta<pm32_mpu_dwt_overhead) pm32_mpu_dwt_overhead=delta;
    }
    pm32_mpu_dwt_status=1u;
    return true;
}
void pm32_mpu_record(unsigned kind,uint32_t cycles,uint32_t bytes)
{
    pm32_mpu_timing_t *t=&pm32_mpu_timing[kind];
    if(!t->n||cycles<t->min) t->min=cycles;
    if(cycles>t->max) t->max=cycles;
    ++t->n;
    t->bytes+=bytes;
    t->cycles+=cycles;
}
#endif
static uint32_t next_token, previous_mem, previous_hard;
static uint8_t attr, available, initialized; /* 0 new, 1 usable, 2 refused */
static uint32_t reserved_lo[PM32_MPU_SLOTS],reserved_hi[PM32_MPU_SLOTS];
static unsigned reserved_count;

static inline uint32_t lock(void)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask) :: "memory");
    return primask;
}
static inline void unlock(uint32_t primask)
{
    __asm volatile("msr primask, %0" :: "r"(primask) : "memory");
}
static inline void sync_mpu(void)
{
    __asm volatile("dsb sy\n isb sy" ::: "memory");
}
static inline void drain(void)
{
    __asm volatile("dsb sy" ::: "memory");
}

/* RNR is shared by the MPU register aliases. Preserve the caller's RNR,
 * and revoke the software token before allowing any further stores. */
static void disable_slot(pm32_mpu_slot_t *s)
{
    s->token=0;
    drain();
    const uint32_t old=MPU_RNR;
    MPU_RNR=s->hw;
    MPU_RLAR=0;
    MPU_RNR=old;
    sync_mpu();
}

/* Called by the naked vector wrappers. Zero means resume the faulting
 * instruction; anything else is the original exception handler address.
 * HardFault is needed for a precise MPU data fault under PRIMASK or from
 * a handler with priority that prevents MemManage preemption. Never
 * swallow other fault classes or an unknown address. */
__attribute__((used,noinline)) static uint32_t mpu_fault_dispatch(unsigned hard)
{
    const uint32_t previous=hard?previous_hard:previous_mem;
    if(CPUID!=0u || initialized!=1u || CFSR!=MEM_FAULT ||
       (hard && HFSR!=HF_FORCED)) return previous;
    const uint32_t address=MMFAR;
    for(unsigned i=0;i<available;i++) {
        pm32_mpu_slot_t *s=&pm32_mpu_slots[i];
        if(!s->token || address<s->lo || address>=s->hi) continue;
        if(!pm32_mpu_fault_safe(s->lo,s->hi)) return previous;
        const uint32_t irq=lock();
        disable_slot(s);
        ++pm32_mpu_fault_epoch;
        ++pm32_mpu_stats.faults;
        CFSR=MEM_FAULT;
        if(hard) HFSR=HF_FORCED;
        sync_mpu();
        unlock(irq);
        return 0;
    }
    return previous;
}

/* Preserve the original exception-return LR, stack frame and volatile
 * registers when delegating. Eight extra bytes keep AAPCS alignment. */
#define FAULT_WRAPPER(name,hard) \
__attribute__((naked,used)) static void name(void) \
{ \
    __asm volatile( \
        "sub sp, #8\n" \
        "stmdb sp!, {r0-r3,r12,lr}\n" \
        "movs r0, #" #hard "\n" \
        "bl mpu_fault_dispatch\n" \
        "cmp r0, #0\n" \
        "beq 1f\n" \
        "str r0, [sp, #24]\n" \
        "ldmia sp!, {r0-r3,r12,lr}\n" \
        "ldr.w pc, [sp], #8\n" \
        "1: ldmia sp!, {r0-r3,r12,lr}\n" \
        "add sp, #8\n" \
        "bx lr\n"); \
}
FAULT_WRAPPER(mpu_memmanage,0)
FAULT_WRAPPER(mpu_hardfault,1)

static bool overlap(uint32_t lo,uint32_t hi,uint32_t a,uint32_t b)
{
    return lo<b && a<hi;
}

/* Do not replace pre-existing MPU regions, including a possible stack
 * guard. Armv8-M does not permit overlapping enabled regions. Preserve
 * the privileged background map, all active MAIR attributes and RNR. */
static bool init(void)
{
    if(initialized) return initialized==1u;
    const uint32_t irq=lock();
    initialized=2;
    const uint32_t ctrl=MPU_CTRL, vtor=VTOR, old_rnr=MPU_RNR;
    volatile uint32_t *vectors=(volatile uint32_t *)(uintptr_t)vtor;
    if(CPUID!=0u || ((MPU_TYPE>>8)&255u)!=PM32_MPU_SLOTS ||
       ((ctrl&1u)&&!(ctrl&4u)) || vtor<0x20000000u ||
       vtor>0x20082000u-5u*4u || (vtor&127u) ||
       !(vectors[3]&1u) || !(vectors[4]&1u)) goto refuse;
    unsigned used=0;
    for(unsigned i=0;i<PM32_MPU_SLOTS;i++) {
        MPU_RNR=i;
        const uint32_t limit=MPU_RLAR;
        if(limit&1u) {
            if(!(ctrl&1u)) goto refuse; /* don't enable dormant regions */
            used|=1u<<((limit>>1)&7u);
            reserved_lo[reserved_count]=MPU_RBAR&~31u;
            /* Saturate: end-exclusive 2^32 is outside all candidates. */
            reserved_hi[reserved_count++]=(limit&~31u)==0xffffffe0u?
                UINT32_MAX:(limit&~31u)+32u;
        } else pm32_mpu_slots[available++].hw=(uint8_t)i;
    }
    if(!available) goto refuse;
    unsigned a;
    for(a=0;a<8u;a++)
        if(((MPU_MAIR(a)>>((a&3u)*8u))&255u)==ATTR_CODE) break;
    if(a==8u) {
        for(a=0;a<8u;a++) if(!(used&(1u<<a))) break;
        if(a==8u) goto refuse;
        const unsigned shift=(a&3u)*8u;
        MPU_MAIR(a)=(MPU_MAIR(a)&~(255u<<shift))|(ATTR_CODE<<shift);
    }
    attr=(uint8_t)a;
    previous_hard=vectors[3]; previous_mem=vectors[4];
    vectors[3]=(uint32_t)(uintptr_t)mpu_hardfault;
    vectors[4]=(uint32_t)(uintptr_t)mpu_memmanage;
    SHPR_MEM=0; /* highest configurable priority */
    SHCSR|=1u<<16; /* MEMFAULTENA */
    drain();
    MPU_CTRL=ctrl|5u; /* ENABLE + PRIVDEFENA */
    MPU_RNR=old_rnr;
    sync_mpu();
    initialized=1;
    unlock(irq);
    return true;
refuse:
    MPU_RNR=old_rnr;
    available=0;
    ++pm32_mpu_stats.unavailable;
    unlock(irq);
    return false;
}

void pm32_mpu_clear(void)
{
    if(initialized!=1u || CPUID!=0u) return;
    const uint32_t irq=lock();
    for(unsigned i=0;i<available;i++)
        if(pm32_mpu_slots[i].token) disable_slot(&pm32_mpu_slots[i]);
    unlock(irq);
    /* Keep wrappers installed: they delegate all non-owned faults. Never
     * reuse a token, even when all slots have just been invalidated. */
}

unsigned pm32_mpu_prepare(uint32_t lo,uint32_t hi,uint32_t pass,
                           uint32_t weight,uint32_t *token)
{
    *token=0;
    if(lo<PM32_MPU_BASE || hi>PM32_MPU_END || hi<=lo ||
       ((lo|hi)&31u) || CPUID!=0u || !init()) return 0;
    const uint32_t irq=lock();
    for(unsigned i=0;i<reserved_count;i++)
        if(overlap(lo,hi,reserved_lo[i],reserved_hi[i])) goto none;
    unsigned free_slot=available, victim=available;
    uint32_t lowest=UINT32_MAX;
    for(unsigned i=0;i<available;i++) {
        pm32_mpu_slot_t *s=&pm32_mpu_slots[i];
        if(!s->token) { if(free_slot==available) free_slot=i; continue; }
        if(lo>=s->lo&&hi<=s->hi) {
            *token=s->token;
            unlock(irq);
            return i+1u;
        }
        /* First version: no partial overlaps or speculative range merging.
         * Other translations inside the same region may share its token. */
        if(overlap(lo,hi,s->lo,s->hi)) goto none;
        const uint32_t rank=pm32_mpu_rank(s,pass);
        if(rank<lowest) { lowest=rank; victim=i; }
    }
    if(next_token==UINT32_MAX) goto none; /* no token ABA on wrap */
    unsigned i=free_slot;
    if(i==available) {
        if(victim==available || weight<=lowest) goto none;
        i=victim;
        disable_slot(&pm32_mpu_slots[i]);
        ++pm32_mpu_stats.evictions;
    }
    pm32_mpu_slot_t *s=&pm32_mpu_slots[i];
    s->lo=lo; s->hi=hi; s->score=weight; s->last_pass=pass;
    const uint32_t old=MPU_RNR;
    drain();
    MPU_RNR=s->hw;
    MPU_RBAR=lo|5u; /* AP=10, privileged read only; XN=1 */
    MPU_RLAR=((hi-1u)&~31u)|((uint32_t)attr<<1)|1u;
    MPU_RNR=old;
    sync_mpu();
    s->token=++next_token; *token=s->token;
    ++pm32_mpu_stats.installs;
    unlock(irq);
    return i+1u;
none:
    unlock(irq);
    return 0;
}
