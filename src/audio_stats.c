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
    case 24: return 3u; /* layout version: 3 = per-program records */
    default: return 0;
    }
}

typedef struct {
    char name[AUDIO_STATS_NAME];
    uint32_t v[AUDIO_STATS_COUNT];
} audio_stats_rec_t;

static audio_stats_rec_t records[AUDIO_STATS_RECORDS];
static unsigned rec_head, rec_count;

void audio_stats_reset(uint32_t now_us)
{
    /* Writers on both cores may race the clear: a counter can keep one
     * update from before it. The hook state restarts with it. */
    memset(&audio_stats, 0, sizeof(audio_stats));
    audio_stats.start_us = now_us;
}

void audio_stats_exec_start(uint32_t now_us)
{
    audio_stats_reset(now_us);
}

void audio_stats_exec_end(const char *path, uint32_t now_us)
{
    const char *base = path;
    for (const char *p = path; *p; ++p)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    char name[AUDIO_STATS_NAME];
    unsigned n = 0;
    for (; base[n] && n < AUDIO_STATS_NAME; ++n)
        name[n] = (base[n] >= 'a' && base[n] <= 'z') ? (char)(base[n] - 32) : base[n];
    if (n < AUDIO_STATS_NAME)
        memset(name + n, 0, AUDIO_STATS_NAME - n);
    if (memcmp(name, "AUSTAT.", 7) != 0) {
        audio_stats_rec_t *r = &records[rec_head];
        memcpy(r->name, name, AUDIO_STATS_NAME);
        for (unsigned i = 0; i < AUDIO_STATS_COUNT; ++i)
            r->v[i] = audio_stats_get(i, now_us);
        rec_head = (rec_head + 1u) % AUDIO_STATS_RECORDS;
        if (rec_count < AUDIO_STATS_RECORDS)
            ++rec_count;
    }
    /* The parent continues: count its remaining run from here. */
    audio_stats_reset(now_us);
}

unsigned audio_stats_records(void)
{
    return rec_count;
}

void audio_stats_clear_records(uint32_t now_us)
{
    rec_head = rec_count = 0;
    audio_stats_reset(now_us);
}

bool audio_stats_record(unsigned rec, unsigned idx, uint32_t now_us, uint32_t *value)
{
    if (idx >= AUDIO_STATS_COUNT + AUDIO_STATS_NAME / 4u || rec > rec_count)
        return false;
    if (rec == 0) {
        if (idx >= AUDIO_STATS_COUNT)
            return false;
        *value = audio_stats_get(idx, now_us);
        return true;
    }
    const audio_stats_rec_t *r =
        &records[(rec_head + AUDIO_STATS_RECORDS - rec) % AUDIO_STATS_RECORDS];
    if (idx < AUDIO_STATS_COUNT) {
        *value = r->v[idx];
    } else {
        const unsigned k = (idx - AUDIO_STATS_COUNT) * 4u;
        *value = (uint32_t)(uint8_t)r->name[k] | (uint32_t)(uint8_t)r->name[k + 1] << 8 |
                 (uint32_t)(uint8_t)r->name[k + 2] << 16 | (uint32_t)(uint8_t)r->name[k + 3] << 24;
    }
    return true;
}
#endif
