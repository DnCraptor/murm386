/*
 * SRAM9_FN: hot code that would otherwise run from flash. Flash shares the
 * 16 KiB XIP cache with guest PSRAM and the PSRAM JIT arena, so per-call
 * code there is refetched again and again (docs/FDOS-JIT-architecture.md,
 * section 72). On NO_PAGING VGA256 HSTX builds SCRATCH_Y (SRAM9) is not a
 * stack; ordinary builds put the code there and keep the main heap. XLAT_LOG
 * builds keep OPL in flash and have heap to spare: main SRAM, SRAM9 stays
 * for the diagnostics. Other builds leave the code in flash.
 */
#ifndef SRAM9_H
#define SRAM9_H

#if !defined(XLAT_HOST_TEST) && defined(NO_PAGING) && defined(VGA256) && \
    defined(M2P2_HSTX_AUDIO)
#include "pico.h"
#if XLAT_LOG
#define SRAM9_FN(name) __attribute__((noinline)) __not_in_flash_func(name)
#else
#define SRAM9_FN(name) __attribute__((section(".scratch_y.fn_" #name), noinline)) name
#endif
#else
#define SRAM9_FN(name) __attribute__((noinline)) name
#endif

#endif
