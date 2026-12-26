/* What an access to PSRAM and to flash costs on this board, in clocks of the
 * CPU: through the XIP cache, and past it. INT 2Fh AX=E30Eh, JITMODE /M
 * (FAST16_STATS builds). The loops run in SRAM, on the stack. */
#include <string.h>
#include "mem_cost.h"
#include "hardware/clocks.h"
#include "hardware/regs/addressmap.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "hardware/xip_cache.h"
#include "fdos/xlat/xlat.h"
#include "xrip386/past_cache.h"

#define PAST (XIP_NOCACHE_NOALLOC_BASE - XIP_BASE)
#define CARE (XIP_MAINTENANCE_BASE - XIP_BASE)
#define COUNT 8192u                     /* lines: 64 KB, four times the cache, or the next run finds them there */
#define LOOP_BYTES 64u

typedef struct {
    uint32_t base, count, step, mask, clean, drop, wait;
} loop_t;

/* r0 base, r1 how many, r2 step, r3 mask, r4 and r5 the maintenance
 * addresses of base, r6 turns of 3 clocks between two accesses, ip offset.
 * The low bits of a maintenance address are the operation: 7 pins the line,
 * so only offsets of whole lines may be added there. */
#define LOOP(name, what) \
static void __attribute__((naked, noinline, aligned(4))) name(const loop_t *l) \
{ \
    (void)l; \
    __asm volatile("push {r4-r7, lr}\n ldmia r0, {r0-r6}\n mov.w ip, #0\n" \
                   "1: add.w ip, ip, r2\n and.w ip, ip, r3\n" what \
                   "cbz r6, 3f\n mov r7, r6\n" \
                   "2: subs r7, #1\n bne 2b\n" \
                   "3: subs r1, #1\n bne 1b\n" \
                   "dsb\n pop {r4-r7, pc}\n"); \
}
LOOP(nothing, "")
LOOP(read32, "ldr.w r7, [r0, ip]\n")
LOOP(write32, "str.w r1, [r0, ip]\n")
LOOP(write8, "strb.w r1, [r0, ip]\n")
LOOP(write64, "add.w r7, r0, ip\n strd r1, r1, [r7]\n")
#define DROP "bic r7, ip, #7\n strb.w r1, [r4, r7]\n strb.w r1, [r5, r7]\n"
LOOP(drop, DROP)
LOOP(drop_write32, DROP "str.w r1, [r0, ip]\n")

enum { CACHED, UNCACHED, FLASH, LET_GO };
#define RANDOM 0x5A48u                  /* 8 * odd: each line once, none after the one before */
#define ALL 0xFFFFu
static const struct { void (*loop)(const loop_t *); int32_t step; uint16_t mask; uint8_t wait, where; } test[] = {
    { read32, 8, 0x3F8, 0, CACHED },    /* 0: in the cache */
    { read32, RANDOM, ALL, 0, CACHED },
    { read32, RANDOM, ALL, 32, CACHED },
    { read32, 8, ALL, 0, CACHED },
    { read32, 8, ALL, 32, CACHED },
    { write32, RANDOM, ALL, 0, CACHED },        /* 5 */
    { write32, RANDOM, ALL, 32, CACHED },
    { write32, 4, ALL, 0, CACHED },
    { write32, -4, ALL, 0, CACHED },
    { write64, RANDOM, ALL, 0, CACHED },
    { read32, RANDOM, ALL, 0, UNCACHED },       /* 10 */
    { write32, RANDOM, ALL, 0, UNCACHED },
    { write32, RANDOM, ALL, 32, UNCACHED },
    { write32, 4, ALL, 0, UNCACHED },
    { write32, -4, ALL, 0, UNCACHED },
    { write8, 1, ALL, 0, UNCACHED },            /* 15 */
    { drop, RANDOM, ALL, 0, UNCACHED },
    { drop_write32, RANDOM, ALL, 32, UNCACHED },
    { drop_write32, 4, ALL, 0, UNCACHED },
    { read32, RANDOM, ALL, 0, FLASH },
    { read32, 8, ALL, 0, FLASH },               /* 20 */
    { read32, RANDOM, ALL, 0, LET_GO },
    { read32, 8, ALL, 32, LET_GO },
    { write32, 4, ALL, 8, UNCACHED },
    { write32, 4, ALL, 32, UNCACHED },
};

static uint32_t best_us(void (*loop)(const loop_t *), const loop_t *l, bool let_go)
{
    uint32_t code[LOOP_BYTES / 4u];
    memcpy(code, (const void *)((uintptr_t)loop & ~1u), sizeof(code));
    __dsb();
    __isb();
    void (*const run)(const loop_t *) = (void (*)(const loop_t *))((uintptr_t)code | 1u);
    uint32_t best = UINT32_MAX;
    for (unsigned k = 0; k < 4u; ++k) {
        const uint32_t irq = save_and_disable_interrupts();
        const uint32_t timing = qmi_hw->m[1].timing;
        if (let_go) qmi_hw->m[1].timing = timing & ~QMI_M1_TIMING_COOLDOWN_BITS;
        const uint32_t t0 = timer_hw->timerawl;
        run(l);
        const uint32_t us = timer_hw->timerawl - t0;
        if (let_go) qmi_hw->m[1].timing = timing;
        restore_interrupts(irq);
        if (k && us < best) best = us;          /* (the first finds the cache as it was) */
    }
    return best;
}

/* past_cache.h against the same done through the cache, on the board: blocks
 * in the first 32 KB, some lines of them dirty before; how it should be is in
 * the other 32 KB. How many words differ, by the cache or in the PSRAM. */
#define CHECKED 0x2000u         /* words */
static uint32_t past_cache_check(uint32_t base)
{
    uint32_t *const is = (uint32_t *)(uintptr_t)base, *const want = is + CHECKED;
    uint32_t seed = timer_hw->timerawl | 1u, wrong = 0;
#define NEXT() (seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5)
    for (uint32_t k = 0; k < CHECKED; ++k) is[k] = want[k] = NEXT();
    for (unsigned turn = 0; turn < 2000u; ++turn) {
        const uint32_t n = 16u + (NEXT() >> 8) % 100u, d = (NEXT() >> 8) % (CHECKED - n), s = (NEXT() >> 8) % (CHECKED - n);
        for (unsigned k = 0; k < 8u; ++k) {             /* lines in and around it are dirty */
            const uint32_t at = (d + (NEXT() >> 8) % (n + 8u)) % CHECKED;
            is[at] = want[at] = NEXT();
        }
        const uint32_t v = NEXT();
        if (turn & 1u) {
            const uint32_t done = past_fill((uint8_t *)&is[d], v, 4u * n) / 4u;
            for (uint32_t k = 0; k < done; ++k) want[d + k] = v;
        } else {
            const uint32_t done = past_copy((uint8_t *)&is[d], (const uint8_t *)&is[s], 4u * n) / 4u;
            for (uint32_t k = 0; k < done; ++k) want[d + k] = want[s + k];
        }
        for (uint32_t k = d > 4u ? d - 4u : 0u; k < d + n + 4u && k < CHECKED; ++k) wrong += is[k] != want[k];
    }
    for (uint32_t k = 0; k < CHECKED; ++k) wrong += is[k] != want[k];
    xip_cache_clean_range(base - XIP_BASE, 0x10000u);
    xip_cache_invalidate_range(base - XIP_BASE, 0x10000u);
    for (uint32_t k = 0; k < CHECKED; ++k) wrong += is[k] != want[k];
    return wrong;
}

/* 64 KB at `at` are overwritten. */
bool mem_cost(unsigned idx, uint8_t *at, uint32_t *tenths)
{
    if (idx == sizeof(test) / sizeof(test[0])) {
        *tenths = 10u * past_cache_check((uint32_t)(uintptr_t)at & ~7u);
        return true;
    }
    if (idx >= sizeof(test) / sizeof(test[0])) return false;
    const uint32_t base = test[idx].where == FLASH ? XIP_BASE : (uint32_t)(uintptr_t)at & ~7u;
    const loop_t l = {
        .base = test[idx].where == UNCACHED ? base + PAST : base,
        .count = COUNT, .step = (uint32_t)test[idx].step, .mask = test[idx].mask,
        .clean = base + CARE + 3u, .drop = base + CARE + 2u, .wait = test[idx].wait
    };
    if (test[idx].where != FLASH) {
        xip_cache_clean_range(base - XIP_BASE, 0x10000u);
        xip_cache_invalidate_range(base - XIP_BASE, 0x10000u);
    }
    const uint32_t us = best_us(test[idx].loop, &l, test[idx].where == LET_GO), of_loop = best_us(nothing, &l, false);
    if (test[idx].where != FLASH) {
        xip_cache_clean_range(base - XIP_BASE, 0x10000u);
        xip_cache_invalidate_range(base - XIP_BASE, 0x10000u);
    }
    *tenths = us > of_loop ? (uint32_t)((uint64_t)(us - of_loop) * (clock_get_hz(clk_sys) / 100000u) / COUNT) : 0;
    return true;
}

void fast16_stats_cache(void)
{
    const uint32_t hits = xip_ctrl_hw->ctr_hit, all = xip_ctrl_hw->ctr_acc;
    xip_ctrl_hw->ctr_hit = xip_ctrl_hw->ctr_acc = 0;            /* (any value clears it) */
    fast16_stats.cached += all;
    fast16_stats.hits += hits;
}
