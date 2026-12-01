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
volatile uint32_t pm32_mpu_fault_epoch;
int main(void)
{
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
