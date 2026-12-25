#pragma once
#include <stdint.h>
#include <stddef.h>

/* API v25: physical backing access with no requirement for a local
 * pointer. Valid only in normal application context, not timer/IRQ.
 * Writes may be queued; reads synchronize. The optional remote tail
 * retains FF-read/discard-write semantics. Offsets are physical bytes.
 * Read/write return 1 on acceptance, 0 on invalid arguments.
 *
 * On a single board with the VGA512 profile size() is 512 KiB, more than
 * dos_video_get_buffer() has: VBE 101h keeps part of its picture elsewhere,
 * so in that mode only this interface reaches it. Offsets from 256 KiB up
 * are accepted only while 101h is set. */
typedef struct dos_video_raw_api {
    uint32_t (*size)(void);
    int (*read)(uint32_t offset, void *dst, size_t len);
    int (*write)(uint32_t offset, const void *src, size_t len);
} dos_video_raw_api;
