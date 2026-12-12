#ifndef SB16_TIMELINE_H
#define SB16_TIMELINE_H

#include <stdbool.h>
#include <stdint.h>

/* The producer runs in core0 thread mode; the mixer can preempt it.
 * All positions are absolute frame numbers, modulo 2^32. The producer
 * publishes a contiguous valid interval [first, head); the consumer
 * advances its time even when a frame is missing. No guest DMA decision
 * may use these positions. */
#define SB16_TL_RATE 44100u
#define SB16_TL_CAP 1024u
#define SB16_TL_DELAY 706u /* 16.009 ms */

typedef struct SB16Timeline {
    uint32_t pcm[SB16_TL_CAP];
    uint32_t head, first, read;
    uint32_t next_us;
    uint32_t dac, last_out;
    uint16_t frac, warmup;
    bool started;
#if defined(PICO_RP2350) && PICO_RP2350
    uint32_t frank_lease;
#endif
} SB16Timeline;

#if defined(PICO_RP2350) && PICO_RP2350
/* Core0 owns REQUEST/RELEASE, the sole physical mixer acknowledges them.
 * Until FREE is published again the guest DSP may change dac, but cannot
 * write timeline storage. Frank uses independent FIFO positions. */
enum { SB16_TL_FREE, SB16_TL_REQUEST, SB16_TL_OWNED, SB16_TL_RELEASE };

static inline __attribute__((always_inline)) uint32_t
sb16_tl_lease(const SB16Timeline *t)
{
    return __atomic_load_n(&t->frank_lease, __ATOMIC_ACQUIRE);
}

/* Caller is the core0 producer and has observed FREE. */
static inline void sb16_tl_request(SB16Timeline *t)
{
    __atomic_store_n(&t->frank_lease, SB16_TL_REQUEST, __ATOMIC_RELEASE);
}

static inline void sb16_tl_release(SB16Timeline *t)
{
    __atomic_store_n(&t->frank_lease, SB16_TL_RELEASE, __ATOMIC_RELEASE);
}

/* Called once per mixer tick, before the normal SB16 sample. Neither
 * transition waits in the IRQ. CAS prevents acknowledging a request
 * which core0 cancelled (e.g. the mixer stalled during open). */
static inline __attribute__((always_inline)) uint32_t *
sb16_tl_frank_poll(SB16Timeline *t)
{
    uint32_t state = sb16_tl_lease(t);
    if (state == SB16_TL_OWNED)
        return t->pcm;
    if (state == SB16_TL_REQUEST) {
        if (__atomic_compare_exchange_n(&t->frank_lease, &state,
                SB16_TL_OWNED, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return t->pcm;
        return 0;
    }
    if (state == SB16_TL_RELEASE) {
        /* The core0 writer is quiescent until the FREE acknowledgement.
         * Preserve dac: guest port writes/DMA may have updated it. Drop
         * old audio and re-prime from the current mixer time next tick. */
        t->head = t->first = t->read = 0;
        t->next_us = t->last_out = 0;
        t->frac = t->warmup = 0;
        __atomic_store_n(&t->started, false, __ATOMIC_RELEASE);
        __atomic_store_n(&t->frank_lease, SB16_TL_FREE, __ATOMIC_RELEASE);
    }
    return 0;
}
#endif

static inline bool sb16_tl_started(const SB16Timeline *t)
{
    return __atomic_load_n(&t->started, __ATOMIC_ACQUIRE);
}

/* Called once by the physical mixer, not by a guest command. The DAC
 * value may already have been changed by the guest before this point. */
static inline void sb16_tl_start(SB16Timeline *t, uint32_t now)
{
    t->next_us = now;
    t->frac = 0;
    t->warmup = SB16_TL_DELAY;
    __atomic_store_n(&t->started, true, __ATOMIC_RELEASE);
}

static inline bool sb16_tl_before(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) < 0;
}

/* Publish all output frames strictly before the supplied time. The grid
 * is exact: next_us + frac / 44100, incremented by 1000000 / 44100 us.
 * Typical spans are a few microseconds; the 64-bit path is for long
 * service gaps only. No per-output-sample division is needed. */
static inline void sb16_tl_render_before(SB16Timeline *t, uint32_t until)
{
#if defined(PICO_RP2350) && PICO_RP2350
    if (sb16_tl_lease(t) != SB16_TL_FREE)
        return;
#endif
    if (!sb16_tl_started(t))
        return;
    const int32_t delta = (int32_t)(until - t->next_us);
    if (delta <= 0)
        return;
    uint32_t count;
    if ((uint32_t)delta <= UINT32_MAX / SB16_TL_RATE) {
        const uint32_t span = (uint32_t)delta * SB16_TL_RATE - t->frac;
        count = (span - 1u) / 1000000u + 1u;
    } else {
        const uint64_t span = (uint64_t)(uint32_t)delta * SB16_TL_RATE - t->frac;
        count = (uint32_t)((span - 1u) / 1000000u + 1u);
    }
    const uint32_t head = t->head;
    const uint32_t end = head + count;
    const uint32_t read = __atomic_load_n(&t->read, __ATOMIC_ACQUIRE);
    uint32_t first = head;
    if (count > SB16_TL_CAP)
        first = end - SB16_TL_CAP;
    if (sb16_tl_before(first, read))
        first = sb16_tl_before(read, end) ? read : end;

    /* Invalidate old slots BEFORE reusing them. An interrupt between
     * invalidation and publication can only see a missing frame, never
     * a frame from another position in time. Never replay stale frames. */
    uint32_t oldest = t->first;
    if (end - oldest > SB16_TL_CAP)
        oldest = end - SB16_TL_CAP;
    if (sb16_tl_before(head, first))
        oldest = first;
    __atomic_store_n(&t->first, oldest, __ATOMIC_RELEASE);
    for (uint32_t i = first; i != end; ++i)
        t->pcm[i & (SB16_TL_CAP - 1u)] = t->dac;

    if (count <= 65535u) {
        const uint32_t fraction = t->frac + count * (1000000u % SB16_TL_RATE);
        t->next_us += count * (1000000u / SB16_TL_RATE) + fraction / SB16_TL_RATE;
        t->frac = (uint16_t)(fraction % SB16_TL_RATE);
    } else {
        const uint64_t fraction = t->frac + (uint64_t)count * 1000000u;
        t->next_us += (uint32_t)(fraction / SB16_TL_RATE);
        t->frac = (uint16_t)(fraction % SB16_TL_RATE);
    }
    __atomic_store_n(&t->head, end, __ATOMIC_RELEASE);
}

static inline void sb16_tl_event(SB16Timeline *t, uint32_t at, uint32_t pcm)
{
    sb16_tl_render_before(t, at);
    t->dac = pcm;
}

/* Return false for a missing frame (hold the last physical sample). The
 * initial, deliberate fixed delay is not an underrun. */
static inline bool sb16_tl_pop(SB16Timeline *t, uint32_t *pcm)
{
    if (t->warmup) {
        --t->warmup;
        *pcm = 0;
        return true;
    }
    const uint32_t read = t->read;
    const uint32_t head = __atomic_load_n(&t->head, __ATOMIC_ACQUIRE);
    const uint32_t first = __atomic_load_n(&t->first, __ATOMIC_ACQUIRE);
    const bool valid = !sb16_tl_before(read, first) && sb16_tl_before(read, head);
    if (valid)
        t->last_out = t->pcm[read & (SB16_TL_CAP - 1u)];
    *pcm = t->last_out;
    __atomic_store_n(&t->read, read + 1u, __ATOMIC_RELEASE);
    return valid;
}

#endif
