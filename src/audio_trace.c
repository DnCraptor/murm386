/* Audio click diagnostics. See audio_trace.h. */
#include "audio_trace.h"

#if AUDIO_TRACE
#include <string.h>
#include <pico.h>
#if defined(M2P2_HSTX_AUDIO)
#include "hstx_audio.h"
#include "hstx_video.h"
#endif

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
    uint32_t kind_val; /* kind << 24 | val (24 bits, saturated) */
} at_event_t;
static at_event_t at_ring[AT_EVENTS] AT_DATA(ring);
static uint32_t at_next AT_DATA(next);
static uint32_t at_start_us AT_DATA(start);

void audio_trace_event(uint8_t kind, uint32_t val)
{
    /* Written from the mixer ISR and from thread mode. */
    const uint32_t i = __atomic_fetch_add(&at_next, 1u, __ATOMIC_RELAXED) % AT_EVENTS;
    at_ring[i].t_us = get_uticks();
    at_ring[i].kind_val = (uint32_t)kind << 24 | (val > 0xffffffu ? 0xffffffu : val);
}

#if defined(NO_PAGING)
#include "board_config.h"
#include "fdos/psram_alloc.h"
#include "fdos/psram_layout.h"
#define AT_IO_OWNER 0xfffeu /* not a DOS segment, like the JIT's 0xffff */
typedef struct {
    uint32_t t_us;
    uint16_t port, pos, left, rep;
    uint8_t val, write;
    uint8_t pad[2];
} at_io_t;
/* State in SCRATCH_Y like the rest of the trace; the ring is in PSRAM. */
static at_io_t *at_io AT_DATA(io);
static uint32_t at_io_next AT_DATA(io_next);
static uint32_t at_io_state AT_DATA(io_state); /* 0 untried, 1 on, 2 off */

static void at_io_reserve(void)
{
    fdos_psram_span *span =
        fdos_native_span_reserve(AT_IO_OWNER, (AT_IO * sizeof(at_io_t) + 1023u) & ~1023u);
    at_io_state = span ? 1u : 2u;
    at_io = span ? (at_io_t *)((uintptr_t)PSRAM_BASE_ADDR + FDOS_XMS_EMB_BASE_PHYS + span->base)
                 : NULL;
    at_io_next = 0;
}

void audio_trace_io_reset(void)
{
    at_io_reserve();
}

void audio_trace_io(uint16_t port, uint8_t val, bool write, uint16_t pos, uint16_t left)
{
    /* Not reserved yet, or the pool was not ready at the reset: retry at
     * DSP command writes, which are few. */
    if (at_io_state == 0 || (at_io_state == 2u && write && port >= 0x200 && (port & 0xf) == 0xc))
        at_io_reserve();
    if (at_io_state != 1u)
        return;
    if (at_io_next) {
        at_io_t *e = &at_io[(at_io_next - 1u) % AT_IO];
        if (e->port == port && e->val == val && e->write == (uint8_t)write &&
            e->rep < 0xffffu) {
            e->rep++;
            e->pos = pos;
            e->left = left;
            return;
        }
    }
    at_io_t *e = &at_io[at_io_next++ % AT_IO];
    e->t_us = get_uticks();
    e->port = port;
    e->val = val;
    e->write = (uint8_t)write;
    e->pos = pos;
    e->left = left;
    e->rep = 0;
}

/* After the events: if the log is short of room, only the io lines are cut.
 * "AU io <us> <W|R|E> <port> <val> <8237 pos> <DSP left> <count>". */
static void at_io_dump(void (*emit)(const char *, ...))
{
    emit("AU io state=%s n=%lu\r\n",
         at_io_state == 1u ? "on" : at_io_state == 2u ? "no-span" : "unused",
         (unsigned long)at_io_next);
    if (at_io_state != 1u || !at_io_next)
        return;
    const uint32_t n = at_io_next < AT_IO ? at_io_next : AT_IO;
    const uint32_t t0 = at_io[(at_io_next - n) % AT_IO].t_us;
    for (uint32_t k = 0; k < n; ++k) {
        const at_io_t *e = &at_io[(at_io_next - n + k) % AT_IO];
        emit("AU io %lu %c %03X %02X %u %u %u\r\n", (unsigned long)(e->t_us - t0),
             e->port == 0xffffu ? 'E' : e->port == 0xfffeu ? 'H' : e->port == 0xfffdu ? 'D' :
             e->write ? 'W' : 'R', (unsigned)(e->port & 0xfff),
             (unsigned)e->val, (unsigned)e->pos, (unsigned)e->left, (unsigned)e->rep + 1u);
    }
    at_io_next = 0;
}
#else
void audio_trace_io(uint16_t port, uint8_t val, bool write, uint16_t pos, uint16_t left)
{
    (void)port; (void)val; (void)write; (void)pos; (void)left;
}
void audio_trace_io_reset(void) {}
static void at_io_dump(void (*emit)(const char *, ...)) { (void)emit; }
#endif

void AT_CODE(audio_trace_mix)(uint32_t late, bool first)
{
    audio_trace_t *a = &audio_trace;
    a->mix_calls++;
    a->late_hist[audio_trace_bucket_us(late)]++;
    if (late > a->late_max_us)
        a->late_max_us = late;
    if (first && late >= 400u)
        audio_trace_event(AT_EV_LATE, late);
}

void AT_CODE(audio_trace_catchup)(uint32_t calls)
{
    if (calls > audio_trace.catchup_max)
        audio_trace.catchup_max = calls;
}

static inline int at_abs(int v) { return v < 0 ? -v : v; }

void AT_CODE(audio_trace_final)(int l, int r, int adlib)
{
    audio_trace_t *a = &audio_trace;
    /* Per source: SB16 (left, from audio_trace_sb of this sample), AdLib,
     * and the rest. The SB16 steps of its own 8-11 kHz samples are normal
     * and are judged by state transitions in audio_trace_sb instead. */
    const int sb = a->sb_prev_l;
    const int other = l - sb - adlib;
    if (a->adlib_under_now) {
        a->adlib_under_samples++;
        if (!a->adlib_under_prev) {
            a->adlib_under_bursts++;
            audio_trace_event(AT_EV_ADLIB_UNDER, 0);
        }
    } else if (at_abs(adlib - a->final_prev_ad) > AT_SRC_STEP) {
        a->adlib_steps++;
        audio_trace_event(AT_EV_ADLIB_STEP, (uint32_t)at_abs(adlib - a->final_prev_ad) >> 4);
    }
    a->adlib_under_prev = a->adlib_under_now;
    a->adlib_under_now = 0;
    if (at_abs(other - a->final_prev_other) > AT_SRC_STEP) {
        a->other_steps++;
        audio_trace_event(AT_EV_OTHER_STEP, (uint32_t)at_abs(other - a->final_prev_other) >> 4);
    }
    a->final_prev_sb = sb;
    a->final_prev_ad = adlib;
    a->final_prev_other = other;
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
    if (state != a->sb_prev_state) {
        const unsigned f = a->sb_prev_state;
        const int ad = d < 0 ? -d : d;
        a->sb_tr[f][state]++;
        if (ad > AT_TRANS_BIG)
            a->sb_tr_big[f][state]++;
        if ((uint32_t)ad > a->sb_tr_max[f][state])
            a->sb_tr_max[f][state] = (uint32_t)ad;
        if (ad > AT_TRANS_EV)
            audio_trace_event(AT_EV_TRANS, (uint32_t)f << 20 | (uint32_t)state << 16 |
                                           (uint32_t)ad >> 4);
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
    {
        static const char *const r_l[AT_HIST] = {"<400us", "<800", "<1.6ms", "<3.2",
                                                 "<6.4", "<12.8", "<25.6", "more"};
        hist(emit, "sb restart_after_end", a->sb_restart_hist, r_l);
        emit("AU sb restart_max_us=%lu\r\n", (unsigned long)a->sb_restart_max_us);
    }
    emit("AU sb tail blocks=%lu dirty=%lu diff_max=%lu refused=%lu never=%lu\r\n",
         (unsigned long)a->sb_tail_blocks, (unsigned long)a->sb_tail_dirty,
         (unsigned long)a->sb_tail_diff_max, (unsigned long)a->sb_tail_refused,
         (unsigned long)a->sb_tail_never);
    emit("AU sb head dirty=%lu\r\n", (unsigned long)a->sb_head_dirty);
    emit("AU sb resid drop=%lu resume=%lu\r\n", (unsigned long)a->sb_resid_drop,
         (unsigned long)a->sb_resid_resume);
    hist(emit, "sb tail_first", a->sb_tail_first_hist, ms_l);
    hist(emit, "sb tail_last", a->sb_tail_last_hist, ms_l);
    for (unsigned f = 0; f < AT_SB_STATES; ++f)
        for (unsigned t = 0; t < AT_SB_STATES; ++t)
            if (a->sb_tr[f][t])
                emit("AU sb trans %s->%s n=%lu big=%lu max=%lu\r\n", st_l[f], st_l[t],
                     (unsigned long)a->sb_tr[f][t], (unsigned long)a->sb_tr_big[f][t],
                     (unsigned long)a->sb_tr_max[f][t]);
    hist(emit, "irq0 latency", a->irq0_lat_hist, us_l);
    emit("AU irq0 raised=%lu lost=%lu acked=%lu lat_max_us=%lu pit_count=%lu "
         "pit_catchup_max=%lu pit_catchup_extra=%lu\r\n",
         (unsigned long)a->irq0_raised, (unsigned long)a->irq0_lost,
         (unsigned long)a->irq0_acked, (unsigned long)a->irq0_lat_max_us,
         (unsigned long)a->pit0_count, (unsigned long)a->pit_catchup_max,
         (unsigned long)a->pit_catchup_extra);
    hist(emit, "adlib tile", a->ad_tile_hist, us_l);
    hist(emit, "adlib gap", a->ad_gap_hist, us_l);
    emit("AU adlib svc=%lu tile_max_us=%lu gap_max_us=%lu cmds=%lu cmds_max=%lu\r\n",
         (unsigned long)a->ad_svc, (unsigned long)a->ad_tile_max_us,
         (unsigned long)a->ad_gap_max_us, (unsigned long)a->ad_cmds,
         (unsigned long)a->ad_cmds_max);
    emit("AU adlib under_samples=%lu under_bursts=%lu steps=%lu other_steps=%lu\r\n",
         (unsigned long)a->adlib_under_samples, (unsigned long)a->adlib_under_bursts,
         (unsigned long)a->adlib_steps, (unsigned long)a->other_steps);
    /* HDMI output counters live on two cores and are cumulative. Do not
     * reset them in audio_trace_clear(). Each field is a separate snapshot. */
#if defined(M2P2_HSTX_AUDIO)
    if (!hstx_video_is_vga()) {
        uint32_t missing, edges, dropped;
        hstx_audio_trace_snapshot(&missing, &edges, &dropped);
        emit("AU hstx missing_total=%lu nonzero_edges_total=%lu dropped_total=%lu restart_total=%lu enabled=%u\r\n",
             (unsigned long)missing, (unsigned long)edges, (unsigned long)dropped,
             (unsigned long)hstx_video_restart_count, (unsigned)hstx_audio_is_enabled());
    }
#endif
    /* oldest first; times relative to the dump */
    const uint32_t n = at_next < AT_EVENTS ? at_next : AT_EVENTS;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t i = (at_next - n + k) % AT_EVENTS;
        emit("AU ev -%lums %c %lu\r\n", (unsigned long)((now - at_ring[i].t_us) / 1000u),
             (char)(at_ring[i].kind_val >> 24),
             (unsigned long)(at_ring[i].kind_val & 0xffffffu));
    }
    at_io_dump(emit);
}

void audio_trace_clear(void)
{
    /* Keep the hook state that describes the running stream. */
    const audio_trace_t keep = audio_trace;
    memset(&audio_trace, 0, sizeof(audio_trace));
    audio_trace.sb_svc_us = keep.sb_svc_us;
    audio_trace.sb_start_us = keep.sb_start_us;
    audio_trace.sb_end_us = keep.sb_end_us;
    audio_trace.sb_tail_first_us = keep.sb_tail_first_us;
    audio_trace.sb_tail_last_us = keep.sb_tail_last_us;
    audio_trace.sb_tail_diff = keep.sb_tail_diff;
    audio_trace.final_prev_sb = keep.final_prev_sb;
    audio_trace.final_prev_ad = keep.final_prev_ad;
    audio_trace.final_prev_other = keep.final_prev_other;
    audio_trace.adlib_under_prev = keep.adlib_under_prev;
    audio_trace.sb_old_left = keep.sb_old_left;
    audio_trace.sb_prev_l = keep.sb_prev_l;
    audio_trace.final_prev_l = keep.final_prev_l;
    audio_trace.sb_prev_state = keep.sb_prev_state;
    audio_trace.final_clipping = keep.final_clipping;
    at_next = 0;
    at_start_us = get_uticks();
}
#endif
