#ifndef VBE8_MOCK_VIDEO_H
#define VBE8_MOCK_VIDEO_H
#include "../../../api/dos_video_raw.h"
uint8_t *dos_video_get_buffer(uint32_t *size);
const dos_video_raw_api *dos_video_raw(void);
#endif
