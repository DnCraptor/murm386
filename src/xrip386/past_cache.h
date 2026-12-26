/* Blocks to PSRAM past the XIP cache. A store that misses the cache reads its
 * line first, and mostly pushes out one that has to be written: some 240
 * clocks for 8 bytes. Past the cache 4 bytes are 72, and 31 behind the last
 * ones. Nothing else may touch the lines of a block meanwhile.
 * src/mem_cost.c checks these on the board (JITMODE /M); fast32.inl has them
 * with F32_PAST_CACHE only. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifndef PAST_LINE       /* (a test has its own) */
#define PAST_PSRAM(p) ((uintptr_t)(p) >> 24 == 0x11u)
#define PAST_AT(p) ((uint32_t *)((uintptr_t)(p) + 0x04000000u))         /* XIP_NOCACHE_NOALLOC_BASE */
/* The cache drops a line, or writes it back and keeps it. The low bits of the
 * address are the operation (XIP_MAINTENANCE_BASE; 7 would pin the line). */
#define PAST_LINE(at, clean) (*(volatile uint8_t *)((at) + 0x08000000u + ((clean) ? 3u : 2u)) = 0)
#define PAST_BARRIER() __asm volatile("dmb" ::: "memory")
#endif

/* bytes at d, both whole words, leave the cache. The first and the last line
 * are written back before, for what else is in them. s: NULL, or what is
 * copied. False: not possible. */
static inline bool past_drop(const uint8_t *d, const uint8_t *s, uint32_t bytes)
{
    if (!PAST_PSRAM(d) || (((uintptr_t)d | bytes) & 3u) || !bytes) return false;
    /* A line with both: it would be in the cache again when d is written */
    if (s && ((uintptr_t)s - (uintptr_t)d < bytes + 8u || (uintptr_t)d - (uintptr_t)s < bytes + 8u)) return false;
    const uintptr_t first = (uintptr_t)d & ~(uintptr_t)7u, end = (uintptr_t)d + bytes;
    PAST_LINE(first, true);
    PAST_LINE((end - 1u) & ~(uintptr_t)7u, true);
    for (uintptr_t at = first; at < end; at += 8u) PAST_LINE(at, false);
    PAST_BARRIER();
    return true;
}

/* How many bytes were filled with v, or copied: all whole words, or 0. */
static inline uint32_t past_fill(uint8_t *d, uint32_t v, uint32_t bytes)
{
    bytes &= ~3u;
    if (!past_drop(d, 0, bytes)) return 0;
    for (volatile uint32_t *p = PAST_AT(d), *const end = p + bytes / 4u; p != end; ++p) *p = v;
    PAST_BARRIER();
    return bytes;
}
static inline uint32_t past_copy(uint8_t *d, const uint8_t *s, uint32_t bytes)
{
    uint32_t v[16], k = 0;
    bytes &= ~3u;
    if (!past_drop(d, s, bytes)) return 0;
    volatile uint32_t *const to = PAST_AT(d);
    for (uint32_t n; (n = (bytes - k) / 4u); k += 4u * n) {
        if (n > 16u) n = 16u;
        for (uint32_t i = 0; i < n; ++i) __builtin_memcpy(&v[i], s + k + 4u * i, 4);
        for (uint32_t i = 0; i < n; ++i) to[k / 4u + i] = v[i];
    }
    PAST_BARRIER();
    return k;
}
