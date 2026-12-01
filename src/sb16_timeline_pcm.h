#ifndef SB16_TIMELINE_PCM_H
#define SB16_TIMELINE_PCM_H

#include "sb16_timeline.h"

/* DMA byte requests have already been clocked and granted by the DSP.
 * The conversion below never reads guest memory or affects that clock.
 * Format values are the existing AudioFormat order in sb16.c. */
typedef struct {
    uint32_t partial;
    uint8_t count;
} SB16TimelinePCM;

static inline int16_t sb16_tl_decode(uint32_t raw, unsigned format)
{
    switch (format) {
    case 0: return (int16_t)(((int)(raw & 255u) - 128) * 256);
    case 1: return (int16_t)((int8_t)raw * 256);
    case 2: return (int16_t)((int)(raw & 65535u) - 32768);
    default: return (int16_t)raw;
    }
}

static inline uint32_t sb16_tl_pack(int16_t l, int16_t r)
{
    return (uint16_t)l | ((uint32_t)(uint16_t)r << 16);
}

/* credit_after is the clock credit remaining immediately after this
 * byte, in byte-microseconds. The integer division gives the ceiling
 * of the byte's request timestamp. A complete frame changes the DAC;
 * partial frames remain private to the producer. */
static inline void sb16_tl_dma_byte(SB16Timeline *t, SB16TimelinePCM *p,
                                   uint8_t byte, unsigned format, bool stereo,
                                   uint32_t clock_us, uint32_t credit_after,
                                   uint32_t bytes_per_second)
{
    const unsigned sample_size = format >= 2u ? 2u : 1u;
    const unsigned frame_size = sample_size << stereo;
    p->partial |= (uint32_t)byte << (8u * p->count++);
    if (p->count == frame_size) {
        const int16_t l = sb16_tl_decode(p->partial, format);
        const int16_t r = stereo ? sb16_tl_decode(p->partial >> (sample_size * 8u), format) : l;
        const uint32_t due = clock_us - credit_after / bytes_per_second;
        sb16_tl_event(t, due, sb16_tl_pack(l, r));
        p->partial = 0;
        p->count = 0;
    }
}
#endif
