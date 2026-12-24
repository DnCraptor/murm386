/* Audio timing counters for release builds. See audio_stats.h. */
#include "audio_stats.h"

#if defined(AUDIO_STATS) && AUDIO_STATS
#include <string.h>

audio_stats_t audio_stats;

uint32_t audio_stats_get(unsigned idx, uint32_t now_us)
{
    const audio_stats_t *a = &audio_stats;
    switch (idx) {
    case 0: return (now_us - a->start_us) / 1000u;
    case 1: return a->irq0_raised;
    case 2: return a->irq0_lost;
    case 3: return a->irq0_acked;
    case 4: return a->irq0_lat_max_us;
    case 5: return a->irq0_lat_1ms;
    case 6: return a->irq0_lat_4ms;
    case 7: return a->irq0_lat_16ms;
    case 8: return a->irq0_lat_50ms;
    case 9: return a->pit_catchup_extra;
    case 10: return a->pit0_count;
    case 11: return a->ad_svc;
    case 12: return a->ad_tile_max_us;
    case 13: return a->ad_gap_max_us;
    case 14: return a->ad_gap_1ms;
    case 15: return a->ad_cmds;
    case 16: return a->ad_cmds_max;
    case 17: return a->ad_under_samples;
    case 18: return a->ad_under_bursts;
    case 19: return a->mix_calls;
    case 20: return a->mix_gap_max_us;
    case 21: return a->mix_gap_100us;
    case 22: return a->mix_gap_1ms;
    case 23: return (uint32_t)sizeof(audio_stats_t);
    case 24: return 2u; /* layout version */
    default: return 0;
    }
}

void audio_stats_reset(uint32_t now_us)
{
    /* Writers on both cores may race the clear: a counter can keep one
     * update from before it. The hook state restarts with it. */
    memset(&audio_stats, 0, sizeof(audio_stats));
    audio_stats.start_us = now_us;
}
#endif
