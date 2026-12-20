/* Audio click diagnostics (AUDIO_TRACE, requires XLAT_LOG): mixer timing
 * on core 0, the final mix, SB16 playout and SB16 DMA service. Counters
 * and an event ring are appended to xlat.log at every DOS program exit
 * (AU lines), then cleared. No output or allocation in the hooks.
 * Also per source of the final mix: SB16 output state transitions (with
 * the level step they make), AdLib underruns and steps, and steps of the
 * other devices, to tell which source makes an audible click.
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
#define AT_EVENTS 32u /* SCRATCH_Y: the ring shares it with PM32 and MPU state */
#define AT_STEP 8192 /* |delta| between consecutive 44.1-kHz samples */

enum {
    AT_EV_LATE = 'L',    /* mixer callback late >= 400 us; val = us */
    AT_EV_UNDER = 'U',   /* SB16 queue empty while DMA runs; val = queued bytes */
    AT_EV_STEP = 'S',    /* SB16 output step; val = state<<16 | |delta|>>4 */
    AT_EV_SVC = 'G',     /* SB16 DMA serviced late while running; val = us */
    AT_EV_RUN = 'R',     /* SB16 start while a block runs; val = bytes left */
    AT_EV_NEW = 'N',     /* SB16 new stream dropped queued audio; val = bytes */
    AT_EV_CLIP = 'C',    /* final mix clipped (first of a burst); val = |peak|>>4 */
    AT_EV_TRANS = 'T',   /* SB16 state change with |step| > AT_TRANS_EV;
                            val = from<<20 | to<<16 | |step|>>4 */
    AT_EV_ADLIB_UNDER = 'A', /* AdLib queue empty (first of a burst); val = 0 */
    AT_EV_ADLIB_STEP = 'D',  /* AdLib output |step| > AT_SRC_STEP; val = |step|>>4 */
    AT_EV_OTHER_STEP = 'O',  /* other devices' |step| > AT_SRC_STEP; val = |step|>>4 */
    AT_EV_TAIL = 'W',    /* guest wrote the captured SB16 tail after the capture;
                            val = first_ms<<12 | last_ms since the block start */
    AT_EV_TAIL_REFUSED = 'X', /* the DSP block's tail continues past the 8237
                            count; only this 8237 block is captured;
                            val = room<<12 | 8237 length */
    AT_EV_HEAD = 'Z',    /* the guest changed the single-cycle head after it was
                            read (SB16_HEAD_DELAY_US too short); val = bytes */
    AT_EV_RESID_HOLD = 'H',   /* single-cycle DSP rest held at the 8237 re-arm;
                                 val = DSP bytes left */
    AT_EV_RESID_DROP = 'Q',   /* ... replaced by the next DMA command; val = left */
    AT_EV_RESID_RESUME = 'Y', /* ... played on after SB16_RESID_HOLD_US; val = left */
};
#define AT_TRANS_BIG 1024  /* SB16 state change counted as a step */
#define AT_TRANS_EV 2048   /* ... and logged as an event */
#define AT_SRC_STEP 4096   /* AdLib and other sources render at 44.1 kHz */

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
    /* SB16 state transitions [from][to]: count, |step| > AT_TRANS_BIG, max */
    uint32_t sb_tr[AT_SB_STATES][AT_SB_STATES];
    uint32_t sb_tr_big[AT_SB_STATES][AT_SB_STATES];
    uint32_t sb_tr_max[AT_SB_STATES][AT_SB_STATES];
    /* single-cycle block end (IRQ) to the next start, in 16-us units */
    uint32_t sb_restart_hist[AT_HIST], sb_restart_max_us;
    /* single-cycle tail capture (sb16_snapshot_tail): captured blocks, those
     * whose captured bytes the guest changed before they were played, when
     * (ms since the start) a change was first/last seen, most bytes changed */
    uint32_t sb_tail_blocks, sb_tail_dirty, sb_tail_diff_max;
    /* captures cut at the 8237 count (DSP tail in the next 8237 block), and
     * single-cycle blocks that ended before the capture time */
    uint32_t sb_tail_refused, sb_tail_never;
    /* single-cycle heads changed by the guest after their delayed read */
    uint32_t sb_head_dirty;
    /* single-cycle DSP rests held at an 8237 re-arm: dropped by the next DMA
     * command, played on after the hold */
    uint32_t sb_resid_drop, sb_resid_resume;
    uint32_t sb_tail_first_hist[AT_HIST], sb_tail_last_hist[AT_HIST];
    /* other sources of the final mix */
    uint32_t adlib_under_samples, adlib_under_bursts, adlib_steps, other_steps;
    /* hook state (one SB16) */
    uint32_t sb_svc_us, sb_start_us, sb_end_us;
    uint32_t sb_tail_first_us, sb_tail_last_us, sb_tail_diff;
    uint32_t sb_head_sum;
    uint16_t sb_head_n, sb_head_from;
    int32_t sb_old_left, sb_prev_l, final_prev_l;
    int32_t final_prev_sb, final_prev_ad, final_prev_other;
    uint8_t sb_prev_state, final_clipping;
    uint8_t adlib_under_now, adlib_under_prev;
    /* Timer IRQ 0 (Prince-style FM music ticks): PIT pulses, pulses that
     * found IRQ 0 still requested (lost ticks), guest acknowledgements and
     * the pulse-to-INTA latency; PIT catch-up (several due periods at one
     * update) and the channel-0 reload count. */
    uint32_t irq0_raised, irq0_lost, irq0_acked, irq0_lat_hist[AT_HIST], irq0_lat_max_us;
    uint32_t irq0_raise_us, pit_catchup_max, pit_catchup_extra, pit0_count;
    /* AdLib service (timer IRQ): tile render time, the gap between two
     * services (start to start), most commands drained at once */
    uint32_t ad_svc, ad_tile_hist[AT_HIST], ad_tile_max_us, ad_gap_hist[AT_HIST];
    uint32_t ad_gap_max_us, ad_last_us, ad_cmds_max, ad_cmds;
    uint8_t irq0_pending;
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

/* IRQ 0 hooks (i8259, interrupts off). now = microseconds. */
static inline void audio_trace_irq0_raise(bool requested, uint32_t now)
{
    audio_trace_t *a = &audio_trace;
    a->irq0_raised++;
    if (requested) {
        a->irq0_lost++;
    } else if (!a->irq0_pending) {
        a->irq0_pending = 1;
        a->irq0_raise_us = now;
    }
}
static inline void audio_trace_irq0_ack(uint32_t now)
{
    audio_trace_t *a = &audio_trace;
    a->irq0_acked++;
    if (a->irq0_pending) {
        const uint32_t us = now - a->irq0_raise_us;
        a->irq0_pending = 0;
        a->irq0_lat_hist[audio_trace_bucket_us(us)]++;
        if (us > a->irq0_lat_max_us)
            a->irq0_lat_max_us = us;
    }
}
static inline void audio_trace_pit_catchup(uint32_t pulses, uint32_t count)
{
    audio_trace_t *a = &audio_trace;
    a->pit0_count = count;
    if (pulses > 1u)
        a->pit_catchup_extra += pulses - 1u;
    if (pulses > a->pit_catchup_max)
        a->pit_catchup_max = pulses;
}
/* AdLib service: start time, commands drained, render time (0: none) */
static inline void audio_trace_adlib_svc(uint32_t start, uint32_t cmds, uint32_t tile_us,
                                         bool rendered)
{
    audio_trace_t *a = &audio_trace;
    if (a->ad_svc) {
        const uint32_t gap = start - a->ad_last_us;
        a->ad_gap_hist[audio_trace_bucket_us(gap)]++;
        if (gap > a->ad_gap_max_us)
            a->ad_gap_max_us = gap;
    }
    a->ad_svc++;
    a->ad_last_us = start;
    a->ad_cmds += cmds;
    if (cmds > a->ad_cmds_max)
        a->ad_cmds_max = cmds;
    if (rendered) {
        a->ad_tile_hist[audio_trace_bucket_us(tile_us)]++;
        if (tile_us > a->ad_tile_max_us)
            a->ad_tile_max_us = tile_us;
    }
}
/* per-sample hooks (SCRATCH_Y on VGA256 HSTX) */
void audio_trace_mix(uint32_t late_us, bool first);       /* core0_periodic_isr */
void audio_trace_catchup(uint32_t calls);                 /* core0_periodic_isr */
void audio_trace_final(int l, int r, int adlib);          /* timer_callback */
void audio_trace_sb(unsigned state, int l, unsigned queued); /* sb16_getsample */
/* Guest I/O to the SB16 DSP and its 8237 channel (flash, thread mode):
 * a 1024-entry ring in a native PSRAM span, repeats of the same access
 * folded. pos = 8237 position, left = DSP bytes to the block end; port
 * 0xFFFF marks a single-cycle block end (E), 0xFFFE a held DSP rest (H),
 * 0xFFFD its drop at the next DMA command (D). Dumped as AU io lines. */
void audio_trace_io(uint16_t port, uint8_t val, bool write, uint16_t pos, uint16_t left);
/* The ring's span is reserved at every reset_umb(), which clears the span
 * table: then the native pool is still empty. Reserving it lazily at the
 * first SB16 access fails once a DOS extender has taken all XMS. */
void audio_trace_io_reset(void);
#define AT_IO 1024u
#define AT_IO_LINE 44u /* longest "AU io" line, for the log room */
void audio_trace_dump(void (*emit)(const char *, ...));
void audio_trace_clear(void);
#endif

#endif
