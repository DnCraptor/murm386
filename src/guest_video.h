#ifndef GUEST_VIDEO_H
#define GUEST_VIDEO_H

#include "../apps/api/dos_guest_video.h"

#ifndef NO_PAGING
extern dos_guest_video_copy_t xrip_guest_video_copy;
bool pc_guest_video_copy(uint32_t src, uint32_t dst, uint32_t len);
#endif

bool fdos_set_guest_video_copy(dos_guest_video_copy_t copy);

#endif
