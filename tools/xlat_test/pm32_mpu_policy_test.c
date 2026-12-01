/* Standalone host test of token lifetime and hit ranking. No MMIO emulation.
 * cc -std=c11 -O2 -Wall -Wextra -Werror pm32_mpu_policy_test.c -o /tmp/mpu-test
 * /tmp/mpu-test
 */
#include <assert.h>
#include <stdio.h>
#define PM32_MPU_POLICY_TEST 1
#include "../../src/fdos/xlat/pm32_mpu.h"
pm32_mpu_slot_t pm32_mpu_slots[PM32_MPU_SLOTS];
pm32_mpu_stats_t pm32_mpu_stats;
uint32_t pm32_mpu_clock;
volatile uint32_t pm32_mpu_written[PM32_MPU_WRITE_HISTORY], pm32_mpu_written_next;
volatile uint32_t pm32_mpu_fault_epoch;

/* Coalescing planner (pm32_mpu_plan): no MMIO, pure decision. */
static void plan_test(void)
{
    pm32_mpu_slot_t sl[4]={{0}};
    volatile uint32_t w[PM32_MPU_WRITE_HISTORY]={0};
    const uint32_t rlo[1]={0x11800000u}, rhi[1]={0x11800100u};
    const uint32_t B=0x11000000u;
    pm32_mpu_plan_t p;
    /* Empty: a new region. */
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x1000,B+0x1100,0,100);
    assert(p.kind==PM32_MPU_NEW && p.slot==0 && p.lo==B+0x1000 && p.hi==B+0x1100);
    sl[0]=(pm32_mpu_slot_t){.token=7,.lo=B+0x1000,.hi=B+0x1100,.score=500};
    /* Inside: share. */
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x1020,B+0x1040,0,100);
    assert(p.kind==PM32_MPU_SHARE && p.slot==0);
    /* A neighbour 12 KiB above, over never-translated bytes: grow. */
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x4100,B+0x4200,0,100);
    assert(p.kind==PM32_MPU_EXTEND && p.slot==0 && p.lo==B+0x1000 && p.hi==B+0x4200);
    /* Below, and partially overlapping: grow downwards / union. */
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x0fc0,B+0x1020,0,100);
    assert(p.kind==PM32_MPU_EXTEND && p.lo==B+0x0fc0 && p.hi==B+0x1100);
    /* Too far (gap > 16 KiB): a separate region. */
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x6000,B+0x6100,0,100);
    assert(p.kind==PM32_MPU_NEW && p.slot==1);
    /* Span limit 64 KiB. */
    sl[0].hi=B+0xf000;
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x11000,B+0x11100,0,100);
    assert(p.kind==PM32_MPU_NEW);
    sl[0].hi=B+0x1100;
    /* A written granule in the gap blocks the growth... */
    w[3]=B+0x2000;
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x4100,B+0x4200,0,100);
    assert(p.kind==PM32_MPU_NEW);
    /* ...but not a write inside the candidate itself (its own SMC). */
    w[3]=B+0x4100;
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x4100,B+0x4200,0,100);
    assert(p.kind==PM32_MPU_EXTEND);
    w[3]=0;
    /* Never over another live region or a reserved one. */
    sl[1]=(pm32_mpu_slot_t){.token=8,.lo=B+0x2000,.hi=B+0x2100,.score=500};
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x4100,B+0x4200,0,100);
    assert(p.kind==PM32_MPU_EXTEND && p.slot==1 && p.lo==B+0x2000);
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x7ff000,B+0x7ff100,0,100);
    assert(p.kind==PM32_MPU_NEW && p.slot==2);
    sl[2]=(pm32_mpu_slot_t){.token=9,.lo=B+0x7ff000,.hi=B+0x7ff100,.score=500};
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x800180,B+0x800200,0,100);
    assert(p.kind==PM32_MPU_NEW && p.slot==3); /* reserved region between */
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x800080,B+0x800090,0,100);
    assert(p.kind==PM32_MPU_NONE); /* overlaps the reserved region */
    /* Full: evict only a lower-ranked region; a partial overlap that cannot
     * grow is refused (Armv8-M regions must not overlap). */
    sl[3]=(pm32_mpu_slot_t){.token=10,.lo=B+0x900000,.hi=B+0x900100,.score=50};
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0xa00000,B+0xa00100,0,100);
    assert(p.kind==PM32_MPU_EVICT && p.slot==3);
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0xa00000,B+0xa00100,0,40);
    assert(p.kind==PM32_MPU_NONE);
    p=pm32_mpu_plan(sl,4,rlo,rhi,1,w,PM32_MPU_WRITE_HISTORY,B+0x20f0,B+0x30000,0,100);
    assert(p.kind==PM32_MPU_NONE);
    puts("PM32 MPU coalescing plan: OK");
}

int main(void)
{
    plan_test();
    pm32_mpu_slot_t *s=&pm32_mpu_slots[0];
    assert(!pm32_mpu_trusted(0,1));
    assert(!pm32_mpu_trusted(9,1));
    assert(!pm32_mpu_trusted(1,0));
    s->token=1; s->score=1024; s->last_pass=100;
    assert(pm32_mpu_trusted(1,1));
    assert(!pm32_mpu_trusted(2,1));
    assert(pm32_mpu_rank(s,131)==1024);
    assert(pm32_mpu_rank(s,132)==512);
    assert(pm32_mpu_rank(s,164)==256);
    assert(pm32_mpu_rank(s,868)==0);
    pm32_mpu_hit(1,128,132);
    assert(s->score==640 && s->last_pass==132);
    assert(pm32_mpu_stats.hits==1 && pm32_mpu_stats.saved_bytes==128);
    s->score=0xffffffu;
    pm32_mpu_hit(1,8192,133);
    assert(s->score==0xffffffu);
    /* Compare the optimized hit update with the former exact policy,
     * including a wrapping pass counter, idle gaps and saturation. */
    uint32_t rng=0x87654321u, pass=0xffff0000u;
    s->last_pass=pass; s->score=0;
    for(unsigned i=0;i<1000000u;i++) {
        rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
        pass+=(rng&255u)?(rng&3u):((rng>>8)&1023u);
        const uint32_t bytes=1u+((rng>>10)&8191u);
        const uint32_t sum=pm32_mpu_rank(s,pass)+bytes;
        const uint32_t expected=sum>0xffffffu?0xffffffu:sum;
        pm32_mpu_hit(1,bytes,pass);
        assert(s->score==expected && s->last_pass==pass);
    }
    s->token=0; /* fault / eviction */
    assert(!pm32_mpu_trusted(1,1));
    s->token=2; /* same physical slot, different source lifetime */
    assert(!pm32_mpu_trusted(1,1) && pm32_mpu_trusted(1,2));
    puts("PM32 MPU token/rank policy: OK");
    return 0;
}
