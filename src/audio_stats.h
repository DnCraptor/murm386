/* Audio timing counters for release builds (CMake AUDIO_STATS, off by
 * default): timer IRQ 0 delivery, the AdLib service and the 44.1-kHz
 * mixer. Read and cleared by INT 2Fh AX=E309h (tools/austat, AUSTAT.COM),
 * so an intermittent fault can be checked right after it is heard,
 * without an XLAT_LOG build. Every DOS EXEC clears the live counters at
 * the child's start and keeps them at its end, with the program's name,
 * in a ring of the last AUDIO_STATS_RECORDS programs (AUSTAT.COM itself
 * is not kept). Each field has one writer: IRQ 0 and AdLib
 * fields core 0 (interrupts off or the timer IRQ), mixer fields core 1. */
#ifndef AUDIO_STATS_H
#define AUDIO_STATS_H

#include <stdbool.h>
#include <stdint.h>

#if defined(AUDIO_STATS) && AUDIO_STATS

typedef struct {
    uint32_t start_us;
    /* IRQ 0: PIT pulses, pulses that found it still requested (lost),
     * acknowledgements, pulse-to-INTA latency */
    uint32_t irq0_raised, irq0_lost, irq0_acked;
    uint32_t irq0_lat_max_us, irq0_lat_1ms, irq0_lat_4ms, irq0_lat_16ms, irq0_lat_50ms;
    uint32_t pit_catchup_extra, pit0_count;
    /* AdLib service (core 0 timer IRQ): calls, tile render time, the gap
     * between two calls (start to start), register writes */
    uint32_t ad_svc, ad_tile_max_us, ad_gap_max_us, ad_gap_1ms;
    uint32_t ad_cmds, ad_cmds_max;
    /* mixer: AdLib samples missing after the first register write */
    uint32_t ad_under_samples, ad_under_bursts;
    /* mixer calls (core 1), the gap between two calls */
    uint32_t mix_calls, mix_gap_max_us, mix_gap_100us, mix_gap_1ms;
    /* hook state */
    uint32_t irq0_raise_us, ad_last_us, mix_last_us;
    uint8_t irq0_pending, ad_under_prev;
} audio_stats_t;

extern audio_stats_t audio_stats;

#define AUDIO_STATS_COUNT 25u
#define AUDIO_STATS_RECORDS 4u
#define AUDIO_STATS_NAME 12u
/* Counter idx (INT 2Fh AX=E309h BX=idx); idx 0 is the ms since the reset. */
uint32_t audio_stats_get(unsigned idx, uint32_t now_us);
void audio_stats_reset(uint32_t now_us);
/* DOS EXEC: the child starts (clear) and ends (keep, name = its path). */
void audio_stats_exec_start(uint32_t now_us);
void audio_stats_exec_end(const char *path, uint32_t now_us);
/* Record rec (0: live counters, 1: the last program to end, ...): counter
 * idx below AUDIO_STATS_COUNT, then the name packed 4 bytes per index.
 * False if there is no such record or index. */
bool audio_stats_record(unsigned rec, unsigned idx, uint32_t now_us, uint32_t *value);
unsigned audio_stats_records(void);
void audio_stats_clear_records(uint32_t now_us);

static inline void audio_stats_irq0_raise(bool requested, uint32_t now)
{
    audio_stats_t *a = &audio_stats;
    a->irq0_raised++;
    if (requested) {
        a->irq0_lost++;
    } else if (!a->irq0_pending) {
        a->irq0_pending = 1;
        a->irq0_raise_us = now;
    }
}

static inline void audio_stats_irq0_ack(uint32_t now)
{
    audio_stats_t *a = &audio_stats;
    a->irq0_acked++;
    if (a->irq0_pending) {
        const uint32_t us = now - a->irq0_raise_us;
        a->irq0_pending = 0;
        if (us > a->irq0_lat_max_us)
            a->irq0_lat_max_us = us;
        a->irq0_lat_1ms += us >= 1000u;
        a->irq0_lat_4ms += us >= 4000u;
        a->irq0_lat_16ms += us >= 16000u;
        a->irq0_lat_50ms += us >= 50000u;
    }
}

static inline void audio_stats_pit_catchup(uint32_t pulses, uint32_t count)
{
    audio_stats.pit0_count = count;
    if (pulses > 1u)
        audio_stats.pit_catchup_extra += pulses - 1u;
}

static inline void audio_stats_adlib_svc(uint32_t start, uint32_t cmds, uint32_t tile_us,
                                         bool rendered)
{
    audio_stats_t *a = &audio_stats;
    if (a->ad_svc) {
        const uint32_t gap = start - a->ad_last_us;
        if (gap > a->ad_gap_max_us)
            a->ad_gap_max_us = gap;
        a->ad_gap_1ms += gap >= 1000u;
    }
    a->ad_svc++;
    a->ad_last_us = start;
    a->ad_cmds += cmds;
    if (cmds > a->ad_cmds_max)
        a->ad_cmds_max = cmds;
    if (rendered && tile_us > a->ad_tile_max_us)
        a->ad_tile_max_us = tile_us;
}

/* adlib_getsample (core 1): one call per mixed sample */
static inline void audio_stats_adlib_sample(bool missing)
{
    audio_stats_t *a = &audio_stats;
    if (missing) {
        a->ad_under_samples++;
        a->ad_under_bursts += !a->ad_under_prev;
    }
    a->ad_under_prev = missing;
}

static inline void audio_stats_mix(uint32_t now)
{
    audio_stats_t *a = &audio_stats;
    if (a->mix_calls) {
        const uint32_t gap = now - a->mix_last_us;
        if (gap > a->mix_gap_max_us)
            a->mix_gap_max_us = gap;
        a->mix_gap_100us += gap >= 100u;
        a->mix_gap_1ms += gap >= 1000u;
    }
    a->mix_calls++;
    a->mix_last_us = now;
}

#endif
#endif
