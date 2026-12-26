/* Blocks to PSRAM past the XIP cache. A store that misses the cache reads its
 * line first, and mostly pushes out one that has to be written: some 240
 * clocks for 8 bytes. Past the cache 4 bytes are 72, and 31 behind the last
 * ones. Whole lines only: the cache may have the bytes next to the block.
 * Nothing else may touch those lines meanwhile.
 * src/mem_cost.c checks these on the board (JITMODE /M: WRONG words). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifndef PAST_LINE       /* (a test has its own) */
#define PAST_PSRAM(p) ((uintptr_t)(p) >> 24 == 0x11u)
#define PAST_AT(p) ((uint32_t *)((uintptr_t)(p) + 0x04000000u))         /* XIP_NOCACHE_NOALLOC_BASE */
/* The cache drops a line (XIP_MAINTENANCE_BASE; the low bits of the address
 * are the operation) */
#define PAST_LINE(at) (*(volatile uint8_t *)((at) + 0x08000002u) = 0)
#define PAST_FENCE() __asm volatile("dmb" ::: "memory")
#endif

/* The lines of these bytes at d leave the cache. s: NULL, or what is copied.
 * False: not possible. */
static inline bool past_drop(const uint8_t *d, const uint8_t *s, uint32_t bytes)
{
    if (!PAST_PSRAM(d) || ((uintptr_t)d & 7u) || !bytes) return false;
    /* A line with both: it would be in the cache again when d is written */
    if (s && ((uintptr_t)s - (uintptr_t)d < bytes + 8u || (uintptr_t)d - (uintptr_t)s < bytes + 8u)) return false;
    for (uintptr_t at = (uintptr_t)d, end = at + bytes; at != end; at += 8u) PAST_LINE(at);
    PAST_FENCE();
    return true;
}

/* How many bytes were filled with v, or copied: whole lines, or 0. */
static inline uint32_t past_fill(uint8_t *d, uint32_t v, uint32_t bytes)
{
    bytes &= ~7u;
    if (!past_drop(d, 0, bytes)) return 0;
    for (volatile uint32_t *p = PAST_AT(d), *const end = p + bytes / 4u; p != end; p += 2) { p[0] = v; p[1] = v; }
    PAST_FENCE();
    return bytes;
}
static inline uint32_t past_copy(uint8_t *d, const uint8_t *s, uint32_t bytes)
{
    uint32_t v[16], k = 0;
    bytes &= ~7u;
    if (!past_drop(d, s, bytes)) return 0;
    volatile uint32_t *const to = PAST_AT(d);
    for (uint32_t n; (n = (bytes - k) / 4u); k += 4u * n) {
        if (n > 16u) n = 16u;
        for (uint32_t i = 0; i < n; ++i) __builtin_memcpy(&v[i], s + k + 4u * i, 4);
        for (uint32_t i = 0; i < n; ++i) to[k / 4u + i] = v[i];
    }
    PAST_FENCE();
    return k;
}
