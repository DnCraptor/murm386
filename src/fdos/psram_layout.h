#ifndef FDOS_PSRAM_LAYOUT_H
#define FDOS_PSRAM_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/* Physical guest-memory offset immediately above the HMA.  Both XMS EMBs and
 * the native application PSRAM heap start here in direct-QSPI builds. */
#define FDOS_XMS_EMB_BASE_PHYS          0x00110000ul

/* Fixed top-of-QSPI native stack reserve.  The reclaimable FatFs L2 cache must
 * stay below this arena even while no native application is running.  Without
 * one it is what the traces have in PSRAM (TRACES_BLOCK in xlat_cache.c). */
#define ARM_ELF_NATIVE_STACK_ARENA_SIZE (256u * 1024u)

/* The guest's addresses of display memory have PSRAM too, which the guest
 * never comes to: its display memory is a device (VGA_WINDOW in mem.h). The
 * traces have it (jit_facts() in xlat_cache.c), but for its end, if there is a
 * modem: that is the modem's and the network driver's. */
#define FDOS_UNDER_VIDEO_PHYS           0x000A0000ul
#define FDOS_UNDER_VIDEO_SIZE           0x00020000ul
#ifdef __cplusplus
extern "C"
#else
extern
#endif
uint32_t fdos_under_video_size;         /* so much of it is the traces'; 0: the guest's memory is not in PSRAM */

/* Bottom of the native stack arena, outside the XMS and FatFs pools. */
#define FDOS_NATIVE_SPANS 64u
#define FDOS_NATIVE_SPAN_TABLE_SIZE 1024u

/* The guest RAM limit excludes any Lo-tech EMS backing store. */
static inline size_t fdos_native_stack_top(size_t usable, size_t guest)
{
    return usable < guest ? usable : guest;
}

#endif
