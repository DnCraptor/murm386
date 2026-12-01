/* Audio click diagnostics (AUDIO_TRACE, requires XLAT_LOG): mixer timing
 * on core 0, the final mix, SB16 playout and SB16 DMA service. Counters
 * and an event ring are appended to xlat.log at every DOS program exit
 * (AU lines), then cleared. No output or allocation in the hooks.
 *
 * Main SRAM (heap) is not used: on direct-QSPI VGA256 HSTX builds the
 * state and the per-sample hooks live in SCRATCH_Y, as the PC sampler and
 * the PM32 statistics do (docs/FDOS-PM32-architecture.md, "Diagnostic
 * build SRAM headroom"). The hot paths only gain the calls. Other builds
 * keep ordinary BSS and RAM code. The rare event writer and the dump run
 * from flash. The SB16 state structure (heap) is unchanged. */
#ifndef AUDIO_TRACE_H
#define AUDIO_TRACE_H

#include <stdbool.h>
#include <stdint.h>

#if AUDIO_TRACE
#define AT_HIST 8u
#define AT_EVENTS 64u
#define AT_STEP 8192 /* |delta| between consecutive 44.1-kHz samples */

enum {
    AT_EV_LATE = 'L',    /* mixer callback late; val = us */
    AT_EV_UNDER = 'U',   /* SB16 queue empty while DMA runs; val = queued bytes */
    AT_EV_STEP = 'S',    /* SB16 output step; val = state<<16 | |delta|>>4 */
    AT_EV_SVC = 'G',     /* SB16 DMA serviced late while running; val = us */
    AT_EV_RUN = 'R',     /* SB16 start while a block runs; val = bytes left */
    AT_EV_NEW = 'N',     /* SB16 new stream dropped queued audio; val = bytes */
    AT_EV_CLIP = 'C',    /* final mix clipped (first of a burst); val = |peak|>>4 */
};

/* SB16 output state for steps (sb16_getsample) */
enum { AT_SB_PLAY, AT_SB_PRIME, AT_SB_UNDER, AT_SB_GAP, AT_SB_STATES };

typedef struct {
    /* core 0 periodic ISR */
    uint32_t mix_calls, late_hist[AT_HIST], late_max_us, catchup_max;
    /* final mix (timer_callback) */
    uint32_t clip_samples, clip_bursts, final_steps;
    /* SB16 output (sb16_getsample) */
    uint32_t sb_steps[AT_SB_STATES], sb_state_samples[AT_SB_STATES];
    uint32_t sb_underruns, sb_min_queue; /* min_queue: bytes + 1 while playing, 0 = none */
    /* SB16 starts and DMA (thread mode) */
    uint32_t sb_starts, sb_start_running, sb_start_carry, sb_start_new;
    uint32_t sb_drop_bytes, sb_carry_expired, sb_credit_cap;
    uint32_t sb_svc_hist[AT_HIST], sb_svc_max_us, sb_start_hist[AT_HIST];
    uint32_t sb_freq, sb_block, sb_auto;
    /* hook state (one SB16) */
    uint32_t sb_svc_us, sb_start_us;
    int32_t sb_old_left, sb_prev_l, final_prev_l;
    uint8_t sb_prev_state, final_clipping;
} audio_trace_t;

extern audio_trace_t audio_trace;

/* bucket of a microsecond value: <25,<50,<100,<200,<400,<800,<1600,more */
static inline unsigned audio_trace_bucket_us(uint32_t us)
{
    unsigned b = 0;
    for (uint32_t lim = 25u; b < AT_HIST - 1u && us >= lim; lim <<= 1)
        ++b;
    return b;
}
/* bucket of a millisecond value: <2,<4,<8,<16,<32,<64,<128,more */
static inline unsigned audio_trace_bucket_ms(uint32_t ms)
{
    unsigned b = 0;
    for (uint32_t lim = 2u; b < AT_HIST - 1u && ms >= lim; lim <<= 1)
        ++b;
    return b;
}

void audio_trace_event(uint8_t kind, uint32_t val);       /* flash, rare */
/* per-sample hooks (SCRATCH_Y on VGA256 HSTX) */
void audio_trace_mix(uint32_t late_us, bool first);       /* core0_periodic_isr */
void audio_trace_catchup(uint32_t calls);                 /* core0_periodic_isr */
void audio_trace_final(int l, int r);                     /* timer_callback */
void audio_trace_sb(unsigned state, int l, unsigned queued); /* sb16_getsample */
void audio_trace_dump(void (*emit)(const char *, ...));
void audio_trace_clear(void);
#endif

#endif
