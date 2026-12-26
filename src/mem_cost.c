/* What an access to PSRAM and to flash costs on this board, in clocks of the
 * CPU: through the XIP cache, and past it. INT 2Fh AX=E30Eh, JITMODE /M
 * (FAST16_STATS builds). The loops run in SRAM, on the stack. */
#include <string.h>
#include "mem_cost.h"
#include "hardware/clocks.h"
#include "hardware/regs/addressmap.h"
#include "hardware/structs/busctrl.h"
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
#define LOOP_BYTES 168u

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
/* Three lines of one set, which has room for two: is the first still there? */
LOOP(crowd, "ldr.w r7, [r0, ip]\n ldr.w r7, [r4, ip]\n ldr.w r7, [r0, ip]\n ldr.w r7, [r5, ip]\n")

/* What instructions cost that run from SRAM, as the traces do: r0 is PSRAM in
 * the cache, r2 SRAM (a zero, and the place of a jump), r1 how many turns. */
#define CPU_LOOP(name, before, what) \
static void __attribute__((naked, noinline, aligned(4))) name(const loop_t *l) \
{ \
    (void)l; \
    __asm volatile("push {r4-r8, lr}\n ldmia.w r0, {r0-r2}\n movs r4, #0\n movs r6, #0\n" before \
                   ".balign 4\n nop.w\n 1:\n" what "subs r1, #1\n bne.w 1b\n" \
                   "dsb\n pop {r4-r8, pc}\n"); \
}
#define TIMES(n, what) ".rept " #n "\n" what ".endr\n"
CPU_LOOP(cpu_nothing, "", "")
CPU_LOOP(cpu_alu16, "", TIMES(8, "adds r4, #1\n adds r5, #1\n"))
CPU_LOOP(cpu_alu32, "", TIMES(8, "add.w r4, r5, #1\n add.w r6, r7, #1\n"))
CPU_LOOP(cpu_alu_odd, "", "nop\n" TIMES(8, "add.w r4, r5, #1\n add.w r6, r7, #1\n") "nop\n")
CPU_LOOP(cpu_nops, "", "nop\n nop\n")
CPU_LOOP(cpu_sram_read, "", TIMES(8, "ldr.w r4, [r2]\n add.w r6, r7, #1\n"))
CPU_LOOP(cpu_sram_read16, "", TIMES(16, "ldr r4, [r2]\n adds r6, #1\n"))
CPU_LOOP(cpu_sram_write, "", TIMES(8, "str.w r4, [r2]\n add.w r6, r7, #1\n"))
CPU_LOOP(cpu_psram_read, "", TIMES(8, "ldr.w r4, [r0]\n add.w r6, r7, #1\n"))
CPU_LOOP(cpu_psram_used, "", TIMES(8, "ldr.w r4, [r0]\n add.w r6, r4, #1\n"))
CPU_LOOP(cpu_psram_write, "", TIMES(8, "str.w r4, [r0]\n add.w r6, r7, #1\n"))
CPU_LOOP(cpu_branch, "", TIMES(16, "b.w 2f\n nop.w\n 2:\n"))
CPU_LOOP(cpu_branch_odd, "", "nop\n" TIMES(16, "b.w 2f\n nop.w\n 2:\n") "nop\n")
CPU_LOOP(cpu_not_taken, "", TIMES(16, "beq.n 3f\n") "3:\n")
CPU_LOOP(cpu_dispatch, "adr.w r8, 2f\n add.w r8, r8, #1\n str.w r8, [r2]\n",
         "ldrb.w r4, [r0]\n ldr.w pc, [r2, r4, lsl #2]\n .balign 4\n 2:\n")
CPU_LOOP(cpu_flags, "", TIMES(8, "mrs r4, apsr\n msr apsr_nzcvq, r4\n"))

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

/* After those of test[]: clocks of one of the `units` that a turn has. Two more
 * follow: how much of the time the interrupts of core 0 take, in %, and a read
 * after crowd(): 1 clock if the cache drops the line that was not used for the
 * longest time, about 67 if any of the two. */
static const struct { void (*loop)(const loop_t *), (*base)(const loop_t *); uint8_t units; } cpu_test[] = {
    { cpu_alu16, cpu_nothing, 16 },             /* 26 */
    { cpu_alu32, cpu_nothing, 16 },
    { cpu_alu_odd, cpu_nops, 16 },
    { cpu_sram_read, cpu_nothing, 8 },
    { cpu_sram_read16, cpu_nothing, 16 },       /* 30 */
    { cpu_sram_write, cpu_nothing, 8 },
    { cpu_psram_read, cpu_nothing, 8 },
    { cpu_psram_used, cpu_nothing, 8 },
    { cpu_psram_write, cpu_nothing, 8 },
    { cpu_branch, cpu_nothing, 16 },            /* 35 */
    { cpu_branch_odd, cpu_nops, 16 },
    { cpu_not_taken, cpu_nothing, 16 },
    { cpu_dispatch, cpu_nothing, 1 },
    { cpu_flags, cpu_nothing, 8 },
};
#define CPU_TESTS (sizeof(cpu_test) / sizeof(cpu_test[0]))

typedef struct { uint64_t code[LOOP_BYTES / 8u]; } place_t;
typedef void loop_fn(const loop_t *);
static loop_fn *put(place_t *to, loop_fn *loop)
{
    memcpy(to, (const void *)((uintptr_t)loop & ~1u), sizeof(*to));
    __dsb();
    __isb();
    return (loop_fn *)((uintptr_t)to | 1u);
}

static uint32_t best_us(loop_fn *loop, const loop_t *l, bool let_go)
{
    place_t place;
    loop_fn *const run = put(&place, loop);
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

static bool cpu_cost(unsigned idx, uint8_t *at, uint32_t *tenths)
{
    uint32_t sram[2] = { 0, 0 };
    loop_t l = { .base = (uint32_t)(uintptr_t)at & ~7u, .count = COUNT, .step = (uint32_t)(uintptr_t)sram };
    *(volatile uint32_t *)(uintptr_t)l.base = 0;
    if (idx < CPU_TESTS) {
        const uint32_t us = best_us(cpu_test[idx].loop, &l, false);
        const uint32_t of_loop = best_us(cpu_test[idx].base, &l, false);
        *tenths = us > of_loop ? (uint32_t)((uint64_t)(us - of_loop) * (clock_get_hz(clk_sys) / 100000u) /
                                            (COUNT * cpu_test[idx].units)) : 0;
        return true;
    }
    uint32_t took[2];
    place_t place;
    if (idx == CPU_TESTS + 1u) {
        place_t other;
        loop_fn *const first = put(&other, crowd), *const read = put(&place, read32);
        l.count = 1024u;
        l.step = RANDOM;
        l.mask = 0x1FF8u;
        l.clean = l.base + 0x2000u;
        l.drop = l.base + 0x4000u;
        const uint32_t irq = save_and_disable_interrupts();
        first(&l);
        const uint32_t t0 = timer_hw->timerawl;
        read(&l);
        took[0] = timer_hw->timerawl - t0;
        restore_interrupts(irq);
        took[1] = best_us(nothing, &l, false);
        *tenths = took[0] > took[1] ? (took[0] - took[1]) * (clock_get_hz(clk_sys) / 100000u) / l.count : 0;
        return true;
    }
    if (idx > CPU_TESTS) return false;
    /* 6 ms with the interrupts off, and with them */
    loop_fn *const run = put(&place, cpu_alu16);
    l.count = 20u * COUNT;
    for (unsigned k = 0; k < 2u; ++k) {
        const uint32_t irq = k ? 0 : save_and_disable_interrupts();
        const uint32_t t0 = timer_hw->timerawl;
        run(&l);
        took[k] = timer_hw->timerawl - t0;
        if (!k) restore_interrupts(irq);
    }
    *tenths = took[1] > took[0] ? (uint32_t)((uint64_t)(took[1] - took[0]) * 1000u / took[1]) : 0;
    return true;
}

/* 64 KB at `at` are overwritten. */
bool mem_cost(unsigned idx, uint8_t *at, uint32_t *tenths)
{
    if (idx == sizeof(test) / sizeof(test[0])) {
        *tenths = 10u * past_cache_check((uint32_t)(uintptr_t)at & ~7u);
        return true;
    }
    if (idx > sizeof(test) / sizeof(test[0])) {
        idx -= sizeof(test) / sizeof(test[0]) + 1u;
        return cpu_cost(idx, at, tenths);
    }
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

/* What the bus did while fast32 ran, in clocks: how long somebody waited for
 * PSRAM and flash, and for the SRAM that another one was using (core 1, DMA),
 * and how many accesses there were. There are four counters, so every other
 * run counts the waits and the others the accesses. A counter stops when it is
 * full, after 33 ms; a run ends before. The striped SRAM is counted by one bank
 * of four, below 256 KB and above. */
static const uint8_t bus_event[2][4] = {
    { arbiter_xip_main0_perf_event_stall_downstream, arbiter_xip_main1_perf_event_stall_downstream,
      arbiter_sram0_perf_event_stall_upstream, arbiter_sram4_perf_event_stall_upstream },
    { arbiter_xip_main0_perf_event_access, arbiter_xip_main1_perf_event_access,
      arbiter_sram0_perf_event_access, arbiter_sram4_perf_event_access }
};
static struct {
    uint64_t sum[2][3], us[2];
    uint32_t set;
} bus;

void __not_in_flash_func(fast16_bus_begin)(void)
{
    busctrl_hw->perfctr_en = 1u;
    for (unsigned k = 0; k < 4u; ++k)
        busctrl_hw->counter[k].value = 0;       /* (any value clears it) */
}

void __not_in_flash_func(fast16_bus_end)(uint32_t us)
{
    const uint32_t set = bus.set;
    uint32_t value[4];
    busctrl_hw->perfctr_en = 0;
    for (unsigned k = 0; k < 4u; ++k)
        value[k] = busctrl_hw->counter[k].value;
    bus.sum[set][0] += value[0] + value[1];
    bus.sum[set][1] += value[2];
    bus.sum[set][2] += value[3];
    bus.us[set] += us;
    bus.set = set ^ 1u;
    for (unsigned k = 0; k < 4u; ++k)
        busctrl_hw->counter[k].sel = bus_event[set ^ 1u][k];
}

void fast16_bus_reset(void)
{
    memset(&bus, 0, sizeof(bus));
    fast16_bus_end(0);          /* selects the events */
    memset(&bus.sum, 0, sizeof(bus.sum));
}

/* 0 to 2: ms of waiting for PSRAM and flash, for SRAM below 256 KB, above.
 * 3 to 5: millions of accesses to the same. Of all the time of fast32. */
uint32_t fast16_bus_number(unsigned idx, uint64_t all_us)
{
    const uint32_t set = idx / 3u;
    if (!bus.us[set]) return 0;
    const float all = (float)bus.sum[set][idx % 3u] * (idx % 3u ? 4.0f : 1.0f) * ((float)all_us / (float)bus.us[set]);
    return (uint32_t)(all / (set ? 1e6f : (float)(clock_get_hz(clk_sys) / 1000u)));
}

void fast16_stats_cache(void)
{
    const uint32_t hits = xip_ctrl_hw->ctr_hit, all = xip_ctrl_hw->ctr_acc;
    xip_ctrl_hw->ctr_hit = xip_ctrl_hw->ctr_acc = 0;            /* (any value clears it) */
    fast16_stats.cached += all;
    fast16_stats.hits += hits;
}
