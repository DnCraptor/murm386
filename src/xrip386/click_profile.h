#ifndef XRIP_CLICK_PROFILE_H
#define XRIP_CLICK_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

#if XRIP_CLICK_PROFILE
/* Event hooks and the log writer all run on core 0. */
extern bool click_profile_recording;
void click_profile_start(unsigned queued, bool enabled);
void click_profile_mouse(bool callback);
void click_profile_vram(uint32_t pc, uint32_t bulk_bytes);
void click_profile_vga_status(void);
void click_profile_step(uint32_t before, uint32_t elapsed, uint32_t steps,
                        bool pm32, uint32_t pc);
bool click_profile_pending(void);
void click_profile_dump(void (*emit)(const char *, ...));
void click_profile_clear(void);
#endif

#endif
