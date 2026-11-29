/* Bounded, set-associative Space-Saving histogram for the core0 sampler.
 * No allocation, PSRAM access or unbounded search in the IRQ. */
#ifndef PCSAMPLE_HIST_H
#define PCSAMPLE_HIST_H
#include <stdint.h>

#define PS_SHIFT 5u
#define PS_WAYS 4u
#define PS_SETS 32u
#define PS_BUCKETS (PS_WAYS * PS_SETS)

typedef struct {
    uint32_t pc;              /* aligned ARM address */
    uint32_t n, error;        /* true count in [n-error,n] */
} ps_bucket_t;

typedef struct {
    uint32_t base, size, tramp;
} ps_arena_t;

enum {
    PS_FLASH, PS_SRAM, PS_L1, PS_L1_TRAMP, PS_L2, PS_L2_TRAMP,
    PS_IRQ, PS_OTHER, PS_CLASSES
};

/* These are executable firmware windows in memmap.ld.in. Unknown/other
 * includes ROM and native code outside them. Arenas take precedence. */
static inline __attribute__((always_inline)) unsigned
ps_address_class(uint32_t pc, const ps_arena_t *l1, const ps_arena_t *l2)
{
    const uint32_t a = pc - l1->base, b = pc - l2->base;
    if (a < l1->size)
        return a < l1->tramp ? PS_L1_TRAMP : PS_L1;
    if (b < l2->size)
        return b < l2->tramp ? PS_L2_TRAMP : PS_L2;
    if (pc - 0x10000000u < 0x00400000u)
        return PS_FLASH;
    if (pc - 0x20000000u < 0x00082000u)
        return PS_SRAM;
    return PS_OTHER;
}

static inline __attribute__((always_inline)) unsigned ps_set(uint32_t pc)
{
    return ((pc >> PS_SHIFT) * 0x9e3779b1u) >> 27;
}

static inline __attribute__((always_inline)) void
ps_hist_add(ps_bucket_t *hist, uint32_t pc)
{
    pc &= ~((1u << PS_SHIFT) - 1u);
    ps_bucket_t *row = hist + ps_set(pc) * PS_WAYS;
    ps_bucket_t *victim = row;
    for (unsigned i = 0; i < PS_WAYS; ++i) {
        ps_bucket_t *p = row + i;
        if (p->n && p->pc == pc) {
            ++p->n;
            return;
        }
        if (p->n < victim->n)
            victim = p;
    }
    /* An empty slot has n=0. For a replacement, the previous minimum
     * is the maximum possible number of earlier observations of pc. */
    victim->pc = pc;
    victim->error = victim->n;
    ++victim->n;
}
#endif
