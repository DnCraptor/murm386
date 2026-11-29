#include "pcsample_hist.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static ps_bucket_t hist[PS_BUCKETS];
static uint32_t exact[2048];
static uint32_t rng = 0xb5ec764du;
static uint32_t next_rand(void)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}

int main(void)
{
    const ps_arena_t l1 = {0x2003a000u, 8192u, 1600u};
    const ps_arena_t l2 = {0x11100000u, 512u*1024u, 1600u};
    const ps_arena_t empty = {0,0,0};
    assert(ps_address_class(l1.base-1, &l1, &l2) == PS_SRAM);
    assert(ps_address_class(l1.base, &l1, &l2) == PS_L1_TRAMP);
    assert(ps_address_class(l1.base+l1.tramp-1, &l1, &l2) == PS_L1_TRAMP);
    assert(ps_address_class(l1.base+l1.tramp, &l1, &l2) == PS_L1);
    assert(ps_address_class(l1.base+l1.size-1, &l1, &l2) == PS_L1);
    assert(ps_address_class(l1.base+l1.size, &l1, &l2) == PS_SRAM);
    assert(ps_address_class(l2.base-1, &l1, &l2) == PS_OTHER);
    assert(ps_address_class(l2.base, &l1, &l2) == PS_L2_TRAMP);
    assert(ps_address_class(l2.base+l2.tramp-1, &l1, &l2) == PS_L2_TRAMP);
    assert(ps_address_class(l2.base+l2.tramp, &l1, &l2) == PS_L2);
    assert(ps_address_class(l2.base+l2.size-1, &l1, &l2) == PS_L2);
    assert(ps_address_class(l2.base+l2.size, &l1, &l2) == PS_OTHER);
    assert(ps_address_class(0, &empty, &empty) == PS_OTHER);
    assert(ps_address_class(0x10000000u, &empty, &empty) == PS_FLASH);
    assert(ps_address_class(0x103fffffu, &empty, &empty) == PS_FLASH);
    assert(ps_address_class(0x10400000u, &empty, &empty) == PS_OTHER);
    assert(ps_address_class(0x20000000u, &empty, &empty) == PS_SRAM);
    assert(ps_address_class(0x20081fffu, &empty, &empty) == PS_SRAM);
    assert(ps_address_class(0x20082000u, &empty, &empty) == PS_OTHER);
    /* Verify both represented and omitted keys against exact counters.
     * In a full row, any omitted key can have at most the minimum count. */
    for (unsigned step = 1; step <= 200000u; ++step) {
        const uint32_t r = next_rand();
        const unsigned id = (r & 3u) == 0 ? 17u : (r >> 2) & 2047u;
        const uint32_t pc = 0x10000000u + (id << PS_SHIFT);
        ++exact[id];
        ps_hist_add(hist, pc + ((r >> 16) & ((1u<<PS_SHIFT)-1u)));
        if (step % 1000u) continue;
        uint32_t total = 0;
        for (unsigned i = 0; i < PS_BUCKETS; ++i) {
            const ps_bucket_t *p = &hist[i];
            total += p->n;
            if (!p->n) continue;
            assert(ps_set(p->pc) == i / PS_WAYS);
            assert(p->error <= p->n);
            const unsigned k = (p->pc - 0x10000000u) >> PS_SHIFT;
            assert(k < 2048);
            assert(p->n - p->error <= exact[k] && exact[k] <= p->n);
            for (unsigned j = i+1; j < PS_BUCKETS; ++j)
                assert(!hist[j].n || hist[j].pc != p->pc);
        }
        assert(total == step);
        for (unsigned k = 0; k < 2048; ++k) {
            const uint32_t addr = 0x10000000u + (k << PS_SHIFT);
            const ps_bucket_t *row = hist + ps_set(addr) * PS_WAYS;
            uint32_t min = row[0].n;
            bool found = false;
            for (unsigned j = 0; j < PS_WAYS; ++j) {
                if (row[j].n < min) min = row[j].n;
                if (row[j].n && row[j].pc == addr) found = true;
            }
            if (!found) assert(exact[k] <= min);
        }
    }
    const uint32_t hot = 0x10000000u + (17u << PS_SHIFT);
    const ps_bucket_t *row = hist + ps_set(hot) * PS_WAYS;
    bool found = false;
    for (unsigned i = 0; i < PS_WAYS; ++i)
        if (row[i].pc == hot && row[i].n - row[i].error >= 49000u)
            found = true;
    assert(found);
    printf("ARM PC sampler: arena boundaries, 200000 updates, exact bounds and conservation OK\n");
    return 0;
}
