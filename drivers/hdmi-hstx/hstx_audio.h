#pragma once
// HDMI audio for the HSTX output: 44.1 kHz 16-bit stereo.

#include <stdbool.h>
#include <stdint.h>
#include "hstx_packet.h"

enum { HSTX_AUDIO_SAMPLE_RATE = 44100 };

// Boot-only selection, before multicore_launch_core1(). Default: video only.
void hstx_audio_set_enabled(bool enabled);
bool hstx_audio_is_enabled(void);
// The 720x480 of Hercules has the sync polarity of 640x480, but no CEA VIC.
// Call on core 1, which has the line IRQ.
void hstx_audio_no_vic(void);
// Single producer. Write a sample only when the queue has room.
bool hstx_audio_has_room(void);
void hstx_audio_write(int16_t left, int16_t right);
#if AUDIO_TRACE
/* Cumulative, per-writer counters. Never reset from the other core. */
void hstx_audio_trace_drop(void);
void hstx_audio_trace_snapshot(uint32_t *missing, uint32_t *edges, uint32_t *dropped);
#endif

// For hstx_video.c.
void hstx_audio_init(void);
const uint32_t *hstx_audio_island(unsigned line, const hstx_timing_t *timing);
