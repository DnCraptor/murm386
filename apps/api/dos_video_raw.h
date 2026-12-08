#pragma once
#include <stdint.h>
#include <stddef.h>

/* API v25: physical backing access with no requirement for a local
 * pointer. Valid only in normal application context, not timer/IRQ.
 * Writes may be queued; reads synchronize. The optional remote tail
 * retains FF-read/discard-write semantics. Offsets are physical bytes.
 * Read/write return 1 on acceptance, 0 on invalid arguments. */
typedef struct dos_video_raw_api {
    uint32_t (*size)(void);
    int (*read)(uint32_t offset, void *dst, size_t len);
    int (*write)(uint32_t offset, const void *src, size_t len);
} dos_video_raw_api;
