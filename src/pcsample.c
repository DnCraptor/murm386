/**
 * Statistical core0 ARM-PC profiler (SysTick).
 * SPDX-License-Identifier: MIT
 * No per-region/burst instrumentation, no PSRAM access or I/O in the IRQ.
 * Arena addresses are classified immediately, never accumulated as fixed
 * code addresses: the same address can hold another region after eviction.
 */
#include "pcsample.h"

#if PC_SAMPLE
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "hardware/structs/scb.h"
#include "hardware/structs/systick.h"

/* On direct-QSPI VGA256 HSTX builds, SRAM9 is not a core stack. Keep the
 * histogram there rather than consuming the main SRAM heap. ps_restart()
 * clears it before enabling SysTick, so no flash load image is needed.
 * XLAT_LOG builds keep OPL in flash and have the heap to spare, while SRAM9
 * holds the hot HLE string path (XLAT_SRAM9_FN): main SRAM there. */
#if defined(NO_PAGING) && defined(VGA256) && defined(M2P2_HSTX_AUDIO) && !XLAT_LOG
ps_bucket_t ps_hist[PS_BUCKETS] __attribute__((section(".scratch_y_noinit.ps_hist")));
#else
ps_bucket_t ps_hist[PS_BUCKETS];
#endif
volatile uint32_t ps_total __attribute__((used));
uint32_t ps_classes[PS_CLASSES];
uint32_t ps_thread_psp;
static ps_arena_t ps_l1, ps_l2;
static uint32_t ps_period, ps_hz, ps_rng = 0x6d2b79f5u;
static uint64_t ps_start_us;
static uint32_t ps_elapsed_ms;
static bool ps_initialized, ps_dwt;
static uint32_t ps_sys_hz, ps_start_csr, ps_end_csr, ps_end_rvr;
static uint64_t ps_body_cycles;
static uint32_t ps_body_max;

/* Same Cortex-M33 registers as profile_subsys.h; do not reset CYCCNT,
 * since another diagnostic subsystem may also be using it. */
#define PS_DEMCR      (*(volatile uint32_t *)0xe000edfcu)
#define PS_DWT_CTRL   (*(volatile uint32_t *)0xe0001000u)
#define PS_DWT_CYCCNT (*(volatile uint32_t *)0xe0001004u)

/* Both arenas and this IRQ belong to core0. Do not expose a partially
 * published range to the sampler. No invocation from a hot JIT edge. */
void ps_set_arenas(uint32_t l1, uint32_t l1_size, uint32_t l1_tramp,
                   uint32_t l2, uint32_t l2_size, uint32_t l2_tramp)
{
    const uint32_t mask = save_and_disable_interrupts();
    ps_l1 = (ps_arena_t){l1, l1_size, l1_tramp};
    ps_l2 = (ps_arena_t){l2, l2_size, l2_tramp};
    restore_interrupts(mask);
}

/* Called from the naked wrapper. All operations and storage are in SRAM.
 * xPSR.IPSR identifies interrupted Handler mode; EXC_RETURN.SPSEL also
 * distinguishes Thread PSP (e.g. the hardware-preemptible compiler). */
void __attribute__((used,noinline)) __not_in_flash_func(ps_record)(
    uint32_t pc, uint32_t xpsr, uint32_t exc_return)
{
    const uint32_t t0 = ps_dwt ? PS_DWT_CYCCNT : 0;
    ++ps_total;
    const unsigned where = ps_address_class(pc, &ps_l1, &ps_l2);
    const bool handler = (xpsr & 0x1ffu) != 0;
    ++ps_classes[handler ? PS_IRQ : where];
    if (!handler && (exc_return & 4u))
        ++ps_thread_psp;
    if (where != PS_L1 && where != PS_L1_TRAMP &&
        where != PS_L2 && where != PS_L2_TRAMP)
        ps_hist_add(ps_hist, pc);

    /* Dither the next reload by approximately +/-12.5% to avoid phase
     * locking to periodic CPU slices and the 44.1 kHz host timer. The
     * change applies on a subsequent wrap, not to the active countdown. */
    uint32_t r = ps_rng;
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    ps_rng = r;
    const uint32_t amplitude = ps_period >> 3;
    systick_hw->rvr = ps_period - amplitude + (((r >> 24) * amplitude) >> 7) - 1u;
    if (ps_dwt) {
        /* Body only: excludes exception entry/return, wrapper and the
         * accounting below. May include higher-priority nested IRQs. */
        const uint32_t cycles = PS_DWT_CYCCNT - t0;
        ps_body_cycles += cycles;
        if (cycles > ps_body_max)
            ps_body_max = cycles;
    }
}

/* The basic integer frame starts at SP, even with an FP extension.
 * The firmware's MSP and compiler PSP run in the same security state.
 * No FP instructions in this handler. Capture before pushing anything. */
__attribute__((naked)) void __not_in_flash_func(isr_systick)(void)
{
    __asm volatile(
        "mov   r2, lr        \n"
        "tst   r2, #4        \n"
        "ite   eq            \n"
        "mrseq r0, msp       \n"
        "mrsne r0, psp       \n"
        "ldr   r1, [r0,#28]  \n"
        "ldr   r0, [r0,#24]  \n"
        "push  {r4,lr}       \n"
        "bl    ps_record     \n"
        "pop   {r4,lr}       \n"
        "bx    lr            \n");
}

bool ps_pause(void)
{
    /* Software owns the interval even if the timer was stopped elsewhere.
     * In the control build (marker present) leave SysTick untouched. */
    if (!ps_initialized)
        return false;
    if (ps_period) {
        const uint32_t mask = save_and_disable_interrupts();
        ps_end_csr = systick_hw->csr;
        ps_end_rvr = systick_hw->rvr;
        systick_hw->csr = 0;
        scb_hw->icsr = 1u << 25;
        restore_interrupts(mask);
    }
    ps_elapsed_ms = (uint32_t)((time_us_64() - ps_start_us) / 1000u);
    return true;
}

void ps_restart(void)
{
    if (!ps_initialized)
        return;
    memset(ps_hist, 0, sizeof(ps_hist));
    memset(ps_classes, 0, sizeof(ps_classes));
    ps_total = ps_thread_psp = ps_elapsed_ms = 0;
    ps_body_cycles = ps_body_max = 0;
    ps_start_csr = ps_end_csr = ps_end_rvr = 0;
    ps_start_us = time_us_64();
    if (!ps_period)
        return;
    systick_hw->rvr = ps_period - 1u;
    systick_hw->cvr = 0;
    scb_hw->icsr = 1u << 25;
    systick_hw->csr = 7u;
    ps_start_csr = systick_hw->csr;
}

void ps_init(uint32_t sys_hz, uint32_t sample_hz)
{
    (void)ps_pause();
    ps_initialized = true;
    ps_sys_hz = sys_hz;
    ps_period = ps_hz = 0;
    ps_dwt = false;
    if (sample_hz) {
        ps_period = sys_hz / sample_hz;
        if (ps_period > 0x00e00000u) ps_period = 0x00e00000u;
        if (ps_period < 2u) ps_period = 2u;
        ps_hz = sys_hz / ps_period;
        PS_DEMCR |= 1u << 24; /* TRCENA */
        if (!(PS_DWT_CTRL & (1u << 25))) { /* NOCYCCNT */
            PS_DWT_CTRL |= 1u;
            ps_dwt = (PS_DWT_CTRL & 1u) != 0;
        }
    }
    ps_restart();
}

void ps_stop(void) { (void)ps_pause(); }

/* Called with sampling paused, outside the IRQ. Dump the entire bounded
 * histogram, not only the largest estimated counters. Errors are per-bin
 * upper bounds, so n-error is the guaranteed minimum. */
void ps_dump(void (*emit)(const char *, ...))
{
    emit("AP status init=%u enabled=%u start_csr=%08lX end_csr=%08lX end_rvr=%lu "
         "sys_hz=%lu dwt=%u body_cycles=0x%08lX%08lX body_max=%lu\r\n",
         (unsigned)ps_initialized, (unsigned)(ps_period != 0),
         (unsigned long)ps_start_csr, (unsigned long)ps_end_csr,
         (unsigned long)ps_end_rvr, (unsigned long)ps_sys_hz, (unsigned)ps_dwt,
         (unsigned long)(ps_body_cycles >> 32),
         (unsigned long)(uint32_t)ps_body_cycles, (unsigned long)ps_body_max);
    uint32_t represented = 0;
    for (unsigned i = 0; i < PS_BUCKETS; ++i)
        represented += ps_hist[i].n;
    emit("AP total=%lu elapsed_ms=%lu nominal_hz=%lu hist=%lu thread_psp=%lu shift=%u\r\n",
         (unsigned long)ps_total, (unsigned long)ps_elapsed_ms,
         (unsigned long)ps_hz, (unsigned long)represented,
         (unsigned long)ps_thread_psp, (unsigned)PS_SHIFT);
    emit("AP classes flash=%lu sram=%lu l1=%lu l1_tramp=%lu l2=%lu l2_tramp=%lu irq=%lu other=%lu\r\n",
         (unsigned long)ps_classes[PS_FLASH], (unsigned long)ps_classes[PS_SRAM],
         (unsigned long)ps_classes[PS_L1], (unsigned long)ps_classes[PS_L1_TRAMP],
         (unsigned long)ps_classes[PS_L2], (unsigned long)ps_classes[PS_L2_TRAMP],
         (unsigned long)ps_classes[PS_IRQ], (unsigned long)ps_classes[PS_OTHER]);
    for (unsigned i = 0; i < PS_BUCKETS; ++i) {
        const ps_bucket_t *p = &ps_hist[i];
        if (p->n)
            emit("AP pc=%08lX n=%lu err=%lu\r\n", (unsigned long)p->pc,
                 (unsigned long)p->n, (unsigned long)p->error);
    }
}
#endif /* PC_SAMPLE */
