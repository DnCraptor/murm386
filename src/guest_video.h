#ifndef GUEST_VIDEO_H
#define GUEST_VIDEO_H

#include "../apps/api/dos_guest_video.h"

#ifndef NO_PAGING
extern dos_guest_video_copy_t xrip_guest_video_copy;
#endif

/* Copy whole dwords up to len bytes in one contiguous guest RAM span. */
uint32_t pc_guest_video_copy(uint32_t src, uint32_t dst, uint32_t len);
/* The same; data: where the host has it, all of it */
uint32_t pc_guest_video_write(uint32_t src, const uint8_t *data, uint32_t dst, uint32_t len);

bool fdos_set_guest_video_copy(dos_guest_video_copy_t copy);

#endif
