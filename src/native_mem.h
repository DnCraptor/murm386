#pragma once
#include <stddef.h>
#include <stdint.h>

/* Native-address primitives shared by the DOS API and EXT SVGA.
 * Callers own any guest/JIT invalidation and address-range checks.
 * Copy requires non-overlapping ranges, just like memcpy.
 * The caller must disable GCC loop-to-libc recognition when running in SRAM.
 */
typedef uint32_t murm_alias_u32 __attribute__((may_alias));

static inline __attribute__((always_inline))
void *murm_native_memset(void *ptr, int value, size_t len)
{
    uint8_t *p = (uint8_t *)ptr;
    uint8_t v8 = (uint8_t)value;

    while (len && ((uintptr_t)p & 3u)) {
        *p++ = v8;
        --len;
    }

    if (len >= 4u) {
        uint32_t v32 = v8;
        v32 |= v32 << 8;
        v32 |= v32 << 16;

        murm_alias_u32 *p32 = (murm_alias_u32 *)p;
        size_t n32 = len >> 2;
        while (n32--)
            *p32++ = v32;

        p = (uint8_t *)p32;
        len &= 3u;
    }

    while (len--)
        *p++ = v8;

    return ptr;
}

static inline __attribute__((always_inline))
void *murm_native_memcpy(void *dst, const void *src, size_t len)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    if ((((uintptr_t)d ^ (uintptr_t)s) & 3u) == 0u) {
        while (len && ((uintptr_t)d & 3u)) {
            *d++ = *s++;
            --len;
        }

        if (len >= 4u) {
            murm_alias_u32 *d32 = (murm_alias_u32 *)d;
            const murm_alias_u32 *s32 = (const murm_alias_u32 *)s;
            size_t n32 = len >> 2;

            while (n32--)
                *d32++ = *s32++;

            d = (uint8_t *)d32;
            s = (const uint8_t *)s32;
            len &= 3u;
        }
    }

    while (len--)
        *d++ = *s++;

    return dst;
}
