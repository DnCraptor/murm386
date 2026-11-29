#ifndef NATIVE_DOS_GUEST_VIDEO_H
#define NATIVE_DOS_GUEST_VIDEO_H

#include <stdbool.h>
#include <stdint.h>

#ifndef DOS_OS_API_SYS_TABLE_BASE
#define DOS_OS_API_SYS_TABLE_BASE ((void *)0x10100000ul)
#endif

/* Called synchronously on core 0 for a contiguous, word-aligned copy from
 * guest RAM to packed video RAM. The pointers are valid only for the call.
 * Copy exactly bytes bytes, then return. Do not call DOS, access guest
 * memory, or store either pointer for later use. */
typedef void (*dos_guest_video_copy_t)(void *vram, const void *ram, uint32_t bytes);

/* API v24. Install a callback for guest programs run synchronously by the
 * current native process. Passing NULL removes it. The kernel releases the
 * registration on process exit. Only one native process can own it at a time. */
static inline bool dos_set_guest_video_copy(dos_guest_video_copy_t copy)
{
    typedef bool (*set_copy_t)(dos_guest_video_copy_t);
    const unsigned long *table = (const unsigned long *)DOS_OS_API_SYS_TABLE_BASE;
    return ((set_copy_t)table[122])(copy);
}

#endif
