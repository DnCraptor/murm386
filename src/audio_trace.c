/* Audio click diagnostics. See audio_trace.h. */
#include "audio_trace.h"

#if AUDIO_TRACE
#include <string.h>
#include <pico.h>

extern uint32_t get_uticks(void);

/* Placement: see audio_trace.h. The scratch_y section is copied (zeroed
 * here) by crt0, like the PM32 statistics; no main-SRAM BSS. */
#if defined(NO_PAGING) && defined(VGA256) && defined(M2P2_HSTX_AUDIO)
#define AT_DATA(name) __attribute__((section(".scratch_y.at_" #name)))
#define AT_CODE(name) __attribute__((section(".scratch_y.at_" #name), noinline)) name
#else
#define AT_DATA(name)
#define AT_CODE(name) __not_in_flash_func(name)
#endif

audio_trace_t audio_trace AT_DATA(state);

typedef struct {
    uint32_t t_us;
    uint32_t val;
    uint8_t kind;
} at_event_t;
static at_event_t at_ring[AT_EVENTS] AT_DATA(ring);
static uint32_t at_next AT_DATA(next);
static uint32_t at_start_us AT_DATA(start);

void audio_trace_event(uint8_t kind, uint32_t val)
{
    /* Written from the mixer ISR and from thread mode. */
    const uint32_t i = __atomic_fetch_add(&at_next, 1u, __ATOMIC_RELAXED) % AT_EVENTS;
    at_ring[i].t_us = get_uticks();
    at_ring[i].val = val;
    at_ring[i].kind = kind;
}

void AT_CODE(audio_trace_mix)(uint32_t late, bool first)
{
    audio_trace_t *a = &audio_trace;
    a->mix_calls++;
    a->late_hist[audio_trace_bucket_us(late)]++;
    if (late > a->late_max_us)
        a->late_max_us = late;
    if (first && late >= 200u)
        audio_trace_event(AT_EV_LATE, late);
}

void AT_CODE(audio_trace_catchup)(uint32_t calls)
{
    if (calls > audio_trace.catchup_max)
        audio_trace.catchup_max = calls;
}

void AT_CODE(audio_trace_final)(int l, int r)
{
    audio_trace_t *a = &audio_trace;
    const int m = l > r ? l : r, n = l < r ? l : r;
    if (m > 32767 || n < -32768) {
        a->clip_samples++;
        if (!a->final_clipping) {
            a->clip_bursts++;
            audio_trace_event(AT_EV_CLIP, (uint32_t)(m > -n ? m : -n) >> 4);
        }
        a->final_clipping = 1;
    } else {
        a->final_clipping = 0;
    }
    const int d = l - a->final_prev_l;
    if (d > AT_STEP || d < -AT_STEP)
        a->final_steps++;
    a->final_prev_l = l;
}

void AT_CODE(audio_trace_sb)(unsigned state, int l, unsigned queued)
{
    audio_trace_t *a = &audio_trace;
    a->sb_state_samples[state]++;
    const int d = l - a->sb_prev_l;
    if (d > AT_STEP || d < -AT_STEP) {
        a->sb_steps[state]++;
        if (state != AT_SB_PLAY)
            audio_trace_event(AT_EV_STEP, (uint32_t)state << 16 | (uint32_t)(d < 0 ? -d : d) >> 4);
    }
    if (state == AT_SB_UNDER && a->sb_prev_state != AT_SB_UNDER) {
        a->sb_underruns++;
        audio_trace_event(AT_EV_UNDER, queued);
    }
    if (state == AT_SB_PLAY && (!a->sb_min_queue || queued + 1u < a->sb_min_queue))
        a->sb_min_queue = queued + 1u;
    a->sb_prev_l = l;
    a->sb_prev_state = (uint8_t)state;
}

static void hist(void (*emit)(const char *, ...), const char *name, const uint32_t *h,
                 const char *const *labels)
{
    emit("AU %s %s:%lu %s:%lu %s:%lu %s:%lu %s:%lu %s:%lu %s:%lu %s:%lu\r\n", name,
         labels[0], (unsigned long)h[0], labels[1], (unsigned long)h[1],
         labels[2], (unsigned long)h[2], labels[3], (unsigned long)h[3],
         labels[4], (unsigned long)h[4], labels[5], (unsigned long)h[5],
         labels[6], (unsigned long)h[6], labels[7], (unsigned long)h[7]);
}

void audio_trace_dump(void (*emit)(const char *, ...))
{
    static const char *const us_l[AT_HIST] = {"<25us", "<50", "<100", "<200", "<400",
                                              "<800", "<1600", "more"};
    static const char *const ms_l[AT_HIST] = {"<2ms", "<4", "<8", "<16", "<32",
                                              "<64", "<128", "more"};
    static const char *const st_l[AT_SB_STATES] = {"play", "prime", "under", "gap"};
    const audio_trace_t *a = &audio_trace;
    const uint32_t now = get_uticks();
    emit("AU interval_ms=%lu mix=%lu late_max_us=%lu catchup_max=%lu\r\n",
         (unsigned long)((now - at_start_us) / 1000u), (unsigned long)a->mix_calls,
         (unsigned long)a->late_max_us, (unsigned long)a->catchup_max);
    hist(emit, "late", a->late_hist, us_l);
    emit("AU mix clip_samples=%lu clip_bursts=%lu steps=%lu\r\n",
         (unsigned long)a->clip_samples, (unsigned long)a->clip_bursts,
         (unsigned long)a->final_steps);
    for (unsigned s = 0; s < AT_SB_STATES; ++s)
        emit("AU sb out %s samples=%lu steps=%lu\r\n", st_l[s],
             (unsigned long)a->sb_state_samples[s], (unsigned long)a->sb_steps[s]);
    emit("AU sb underruns=%lu min_queue=%ld freq=%lu block=%lu auto=%lu\r\n",
         (unsigned long)a->sb_underruns, (long)a->sb_min_queue - 1,
         (unsigned long)a->sb_freq, (unsigned long)a->sb_block, (unsigned long)a->sb_auto);
    emit("AU sb starts=%lu running=%lu carry=%lu new=%lu drop_bytes=%lu carry_expired=%lu "
         "credit_cap=%lu\r\n",
         (unsigned long)a->sb_starts, (unsigned long)a->sb_start_running,
         (unsigned long)a->sb_start_carry, (unsigned long)a->sb_start_new,
         (unsigned long)a->sb_drop_bytes, (unsigned long)a->sb_carry_expired,
         (unsigned long)a->sb_credit_cap);
    hist(emit, "sb svc", a->sb_svc_hist, us_l);
    emit("AU sb svc_max_us=%lu\r\n", (unsigned long)a->sb_svc_max_us);
    hist(emit, "sb start_interval", a->sb_start_hist, ms_l);
    /* oldest first; times relative to the dump */
    const uint32_t n = at_next < AT_EVENTS ? at_next : AT_EVENTS;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t i = (at_next - n + k) % AT_EVENTS;
        emit("AU ev -%lums %c %lu\r\n", (unsigned long)((now - at_ring[i].t_us) / 1000u),
             at_ring[i].kind, (unsigned long)at_ring[i].val);
    }
}

void audio_trace_clear(void)
{
    /* Keep the hook state that describes the running stream. */
    const audio_trace_t keep = audio_trace;
    memset(&audio_trace, 0, sizeof(audio_trace));
    audio_trace.sb_svc_us = keep.sb_svc_us;
    audio_trace.sb_start_us = keep.sb_start_us;
    audio_trace.sb_old_left = keep.sb_old_left;
    audio_trace.sb_prev_l = keep.sb_prev_l;
    audio_trace.final_prev_l = keep.final_prev_l;
    audio_trace.sb_prev_state = keep.sb_prev_state;
    audio_trace.final_clipping = keep.final_clipping;
    at_next = 0;
    at_start_us = get_uticks();
}
#endif
