#ifndef SB16_TIMELINE_BACKEND_H
#define SB16_TIMELINE_BACKEND_H

/* Included by sb16.c after SB16State and the IRQ helpers. All production
 * is in guest/device thread mode, all consumption in the physical mixer.
 * DMA and IRQ timing never consult the physical output ring. */
extern uint32_t get_uticks(void);

#define SB16_DMA_CREDIT_SCALE 1000000u
#define SB16_DMA_MAX_CREDIT_BYTES 4096u
/* Single-cycle tail capture, see sb16_snapshot_tail(). */
#define SB16_SNAP_DELAY_US 10000u
/* ... and the first bytes are not read before this, see SB_read_DMA. */
#define SB16_HEAD_DELAY_US 3000u
/* A single-cycle DSP block whose 8237 block ended first, see SB_read_DMA. */
enum { SB16_RESID_NONE, SB16_RESID_STALLED, SB16_RESID_HELD };
#define SB16_RESID_HOLD_US 2000u
#define DMA8_AUTO 1

_Static_assert(SOUND_FREQUENCY == SB16_TL_RATE, "SB16 output clock");
_Static_assert(AUDIO_FORMAT_U8 == 0 && AUDIO_FORMAT_S8 == 1 &&
               AUDIO_FORMAT_U16 == 2 && AUDIO_FORMAT_S16 == 3, "PCM format encoding");

static void dma_clock_update(SB16State *s, uint32_t now_us)
{
    const uint32_t elapsed = now_us - s->dma_clock_us;
    s->dma_clock_us = now_us;
    if (!elapsed || s->bytes_per_second <= 0)
        return;
    const uint32_t cap = SB16_DMA_MAX_CREDIT_BYTES * SB16_DMA_CREDIT_SCALE;
    const uint64_t credit = (uint64_t)elapsed * (uint32_t)s->bytes_per_second + s->dma_credit;
#if AUDIO_TRACE
    if (credit > cap)
        audio_trace.sb_credit_cap++;
#endif
    s->dma_credit = credit > cap ? cap : (uint32_t)credit;
}

static void speaker(SB16State *s, int on)
{
    s->speaker = on;
    /* Preserve the existing direct-DAC speaker gate. PCM on the SB16
     * is not muted just because a single-cycle DMA block completed. */
    if (s->dac_direct && !s->dma_running && !s->dma_paused && !s->silence_pending) {
        const int16_t v = on ? s->direct_dac_sample : 0;
        sb16_tl_event(&s->timeline, get_uticks(), sb16_tl_pack(v, v));
    }
}

static void control(SB16State *s, int hold)
{
    const int dma = s->use_hdma ? s->hdma : s->dma;
    IsaDma *isa_dma = s->use_hdma ? s->isa_hdma : s->isa_dma;
    if (hold) {
        /* A stopped DSP did not request guest bytes. A pause preserves
         * its fractional/pending credit, a new command resets it below. */
        if (!s->dma_running)
            s->dma_clock_us = get_uticks();
    } else if (s->dma_running && s->dma_paused) {
        dma_clock_update(s, get_uticks());
    } else if (!s->dma_paused) {
        s->dma_credit = 0;
    }
    s->dma_running = hold;
    if (hold)
        i8257_dma_hold_DREQ(isa_dma, dma);
    else
        i8257_dma_release_DREQ(isa_dma, dma);
}

static void continue_dma8(SB16State *s)
{
    control(s, 1);
}

static void pcm_start(SB16State *s)
{
    const uint8_t mode = 0x80u | s->fmt | (s->fmt_stereo << 2) |
        (s->use_hdma << 3) | (s->dma_auto ? 16u : 0u);
    const bool keep = s->dma_running && s->dma_auto && !s->dma_paused &&
        s->pcm_stream_mode == mode && s->pcm_stream_rate == s->freq;
#if AUDIO_TRACE
    audio_trace_t *a = &audio_trace;
    const uint32_t now = get_uticks();
    a->sb_starts++;
    if (a->sb_start_us)
        a->sb_start_hist[audio_trace_bucket_ms((now - a->sb_start_us) / 1000u)]++;
    a->sb_start_us = now | 1u;
    a->sb_svc_us = 0;
    a->sb_tail_first_us = a->sb_tail_last_us = a->sb_tail_diff = 0;
    if (a->sb_end_us) {
        const uint32_t lat = now - a->sb_end_us;
        a->sb_restart_hist[audio_trace_bucket_us(lat / 16u)]++;
        if (lat > a->sb_restart_max_us)
            a->sb_restart_max_us = lat;
        a->sb_end_us = 0;
    }
    if (s->dma_running) {
        a->sb_start_running++;
        audio_trace_event(AT_EV_RUN, (uint32_t)a->sb_old_left);
    }
    if (!keep)
        a->sb_start_new++;
    a->sb_freq = (uint32_t)s->freq;
    a->sb_block = (uint32_t)s->block_size;
    a->sb_auto = (uint32_t)s->dma_auto;
#endif
    if (s->dma_running && ((s->pcm_stream_mode ^ mode) & 8u)) {
        const bool old_high = (s->pcm_stream_mode & 8u) != 0;
        i8257_dma_release_DREQ(old_high ? s->isa_hdma : s->isa_dma,
                              old_high ? s->hdma : s->dma);
    }
    if (!keep) {
        s->dma_clock_us = get_uticks();
        s->dma_credit = 0;
        s->pcm_partial = (SB16TimelinePCM){0};
    }
    if (s->resid != SB16_RESID_NONE) {
        /* The new transfer replaces the unfinished one; its rest is not
         * played and raises no interrupt. */
#if AUDIO_TRACE
        if (s->resid == SB16_RESID_HELD) {
            a->sb_resid_drop++;
            audio_trace_event(AT_EV_RESID_DROP, (uint32_t)a->sb_old_left);
            audio_trace_io(0xfffdu, 0, false,
                           (uint16_t)i8257_dma_position(s->isa_dma, s->dma),
                           (uint16_t)a->sb_old_left);
        }
#endif
        s->resid = SB16_RESID_NONE;
    }
    s->snap_len = 0;
    s->snap_pending = !s->dma_auto;
    s->snap_at_us = get_uticks() + SB16_SNAP_DELAY_US;
#if AUDIO_TRACE
    a->sb_head_sum = 0;
    a->sb_head_n = 0;
#endif
    s->pcm_stream_mode = mode;
    s->pcm_stream_rate = s->freq;
    s->dac_direct = false;
    /* The preceding DAC level and all already published frames survive. */
}

static void sb16_direct_dac(SB16State *s, int16_t sample)
{
    s->direct_dac_sample = sample;
    s->dac_direct = true;
    if (!s->dma_running && !s->dma_paused && !s->silence_pending) {
        const int16_t v = s->speaker ? sample : 0;
        sb16_tl_event(&s->timeline, get_uticks(), sb16_tl_pack(v, v));
    }
}

/* Request timing and data source are separate. The DSP requests every
 * byte at its paced time (credit), so DREQ, the 8237 count, TC and the
 * IRQ follow the real card. The data of a single-cycle block's tail is
 * read from guest memory earlier, once, SB16_SNAP_DELAY_US after the
 * start, when the producer has finished writing it:
 * - UFO INTRO starts the DMA and only then adds its last mixer channel
 *   into the playing buffer (0x13D39), ahead of the real DMA pointer. A
 *   read of the whole block at the start (44cbdc1) missed it: rattle.
 * - UFO GEOSCAPE mixes the next 1024 bytes into the same buffer on a
 *   timer tick 10.4 ms after the block ends. A tick delivered late to the
 *   guest (JIT compile, disk) starts the block late, the next one comes on
 *   time, and the mix overwrites the tail before its paced read: clicks.
 * Auto-init is paced only: double-buffered guests write the other half.
 * Writes to the tail after the capture are not heard. */
#if AUDIO_TRACE
static void sb16_trace_head_check(IsaDma *isa_dma, int nchan);
#endif
static void sb16_snapshot_tail(SB16State *s, IsaDma *isa_dma, int nchan,
                               int dma_pos, int dma_len)
{
    s->snap_pending = false;
    s->snap_len = 0;
#if AUDIO_TRACE
    if (audio_trace.sb_head_n)
        sb16_trace_head_check(isa_dma, nchan);
#endif
    const int left = s->left_till_irq;
    if (left <= 0 || dma_pos < 0 || dma_pos >= dma_len)
        return;
    /* Capture by 8237 position, not by DSP count. The two counts are
     * independent: UFO INTRO's single-cycle 8237 block (513 bytes) runs a
     * few bytes ahead of its DSP block of the same size, so the DSP tail
     * continues in the next 8237 block, which the guest has not even
     * programmed yet (AUDIO_TRACE X events: room 429..435 of 513).
     * Capture the DSP's bytes that lie in this 8237 block. */
    int end = dma_pos + left;
    if (end > dma_len) {
        end = dma_len;
#if AUDIO_TRACE
        audio_trace.sb_tail_refused++;
        audio_trace_event(AT_EV_TAIL_REFUSED,
            (uint32_t)(dma_len - dma_pos > 4095 ? 4095 : dma_len - dma_pos) << 12 |
            (uint32_t)(dma_len > 4095 ? 4095 : dma_len));
#endif
    }
    int n = end - dma_pos;
    if (n > SB16_SNAP_BYTES)
        n = SB16_SNAP_BYTES;
    if (nchan & 4)
        n &= ~1;
    if (n > 0 && i8257_dma_read_memory(isa_dma, nchan, s->snap, end - n, n) == n) {
        s->snap_pos = (uint32_t)(end - n);
        s->snap_len = (uint16_t)n;
#if AUDIO_TRACE
        audio_trace.sb_tail_blocks++;
#endif
    }
}

#if AUDIO_TRACE
/* Diagnostic: compare the captured bytes not yet played with guest memory.
 * A difference is a guest write after the capture that is not heard. Its
 * first and last sighting (since the start) tell a late producer (INTRO)
 * from an early overwrite by the next block (GEOSCAPE). Flash, 32-byte
 * stack buffer. */
static __attribute__((noinline)) void sb16_trace_tail(SB16State *s, IsaDma *isa_dma,
                                                      int nchan, int dma_pos, int dma_len,
                                                      uint32_t now)
{
    audio_trace_t *a = &audio_trace;
    /* The captured bytes not yet played: from the current position on. */
    const int from = dma_pos > (int)s->snap_pos ? dma_pos : (int)s->snap_pos;
    const int to = (int)s->snap_pos + (int)s->snap_len;
    if (dma_pos < 0 || from >= to || to > dma_len)
        return;
    uint8_t buf[32];
    uint32_t diff = 0;
    for (int pos = from; pos < to; pos += (int)sizeof buf) {
        int n = to - pos;
        if (n > (int)sizeof buf)
            n = sizeof buf;
        if (i8257_dma_read_memory(isa_dma, nchan, buf, pos, n) != n)
            return;
        const uint8_t *snap = s->snap + (pos - (int)s->snap_pos);
        for (int i = 0; i < n; ++i)
            diff += buf[i] != snap[i];
    }
    if (!diff)
        return;
    const uint32_t since = (now - a->sb_start_us) | 1u;
    if (!a->sb_tail_first_us)
        a->sb_tail_first_us = since;
    if (diff > a->sb_tail_diff) {
        a->sb_tail_diff = diff;
        a->sb_tail_last_us = since;
    }
}

/* Diagnostic: the head bytes read before the capture (checksum), and at
 * the capture whether the guest changed them after they were read (a
 * producer slower than SB16_HEAD_DELAY_US). */
static void sb16_trace_head(int pos, const uint8_t *buf, int n)
{
    audio_trace_t *a = &audio_trace;
    if (!a->sb_head_n)
        a->sb_head_from = (uint16_t)pos;
    for (int i = 0; i < n; ++i)
        a->sb_head_sum += buf[i];
    a->sb_head_n = (uint16_t)(a->sb_head_n + n);
}

static void sb16_trace_head_check(IsaDma *isa_dma, int nchan)
{
    audio_trace_t *a = &audio_trace;
    uint8_t buf[32];
    uint32_t sum = 0;
    for (int done = 0; done < a->sb_head_n; ) {
        int n = a->sb_head_n - done;
        if (n > (int)sizeof buf)
            n = sizeof buf;
        if (i8257_dma_read_memory(isa_dma, nchan, buf, a->sb_head_from + done, n) != n)
            return;
        for (int i = 0; i < n; ++i)
            sum += buf[i];
        done += n;
    }
    if (sum != a->sb_head_sum) {
        a->sb_head_dirty++;
        audio_trace_event(AT_EV_HEAD, a->sb_head_n);
    }
}

/* Single-cycle block end: classify the block, reset the per-block state. */
static __attribute__((noinline)) void sb16_trace_tail_end(SB16State *s)
{
    audio_trace_t *a = &audio_trace;
    audio_trace_io(0xffffu, 0, false,
                   (uint16_t)i8257_dma_position(s->isa_dma, s->dma), 0);
    if (s->snap_pending)
        a->sb_tail_never++;
    {
        if (a->sb_tail_first_us) {
            const uint32_t f = a->sb_tail_first_us / 1000u, l = a->sb_tail_last_us / 1000u;
            a->sb_tail_dirty++;
            a->sb_tail_first_hist[audio_trace_bucket_ms(f)]++;
            a->sb_tail_last_hist[audio_trace_bucket_ms(l)]++;
            if (a->sb_tail_diff > a->sb_tail_diff_max)
                a->sb_tail_diff_max = a->sb_tail_diff;
            audio_trace_event(AT_EV_TAIL, (f < 4095u ? f : 4095u) << 12 |
                                          (l < 4095u ? l : 4095u));
        }
    }
    a->sb_tail_first_us = a->sb_tail_last_us = a->sb_tail_diff = 0;
}
#endif

static int write_audio(SB16State *s, int nchan, int dma_pos, int dma_len, int len)
{
    IsaDma *isa_dma = nchan & 4 ? s->isa_hdma : s->isa_dma;
    /* Also reached from DSP/DMA port writes (sb16_sync), on the core0
     * stack: keep the frame small. */
    uint8_t tmpbuf[64];
    /* Bytes at captured 8237 positions come from the capture. */
    int net = 0;
    while (net < len) {
        int n = len - net;
        if (n > dma_len - dma_pos)
            n = dma_len - dma_pos;
        if (n > (int)sizeof tmpbuf)
            n = sizeof tmpbuf;
        const int off = dma_pos - (int)s->snap_pos;
        int copied;
        if (s->snap_len && off >= 0 && off < (int)s->snap_len) {
            if (n > (int)s->snap_len - off)
                n = (int)s->snap_len - off;
            for (int i = 0; i < n; ++i)
                tmpbuf[i] = s->snap[off + i];
            copied = n;
            /* Consumed: a reprogrammed 8237 reuses these positions. */
            if (off + n == (int)s->snap_len)
                s->snap_len = 0;
        } else {
            if (s->snap_len && off < 0 && n > -off)
                n = -off;
            copied = i8257_dma_read_memory(isa_dma, nchan, tmpbuf, dma_pos, n);
#if AUDIO_TRACE
            if (s->snap_pending && copied > 0)
                sb16_trace_head(dma_pos, tmpbuf, copied);
#endif
        }
        if (copied <= 0 || copied > n)
            break;
        for (int i = 0; i < copied; ++i) {
            const uint32_t after = s->dma_credit -
                (uint32_t)(net + i + 1) * SB16_DMA_CREDIT_SCALE;
            sb16_tl_dma_byte(&s->timeline, &s->pcm_partial, tmpbuf[i], s->fmt,
                s->fmt_stereo, s->dma_clock_us, after, (uint32_t)s->bytes_per_second);
        }
        net += copied;
        dma_pos += copied;
    }
    return net;
}

static int SB_read_DMA(void *opaque, int nchan, int dma_pos, int dma_len)
{
    SB16State *s = opaque;
    if (s->dma_paused || !s->dma_running || s->bytes_per_second <= 0 ||
        nchan != (int)(s->use_hdma ? s->hdma : s->dma) ||
        dma_pos < 0 || dma_pos >= dma_len || s->block_size <= 0)
        return dma_pos;
    if (s->left_till_irq <= 0)
        s->left_till_irq = s->block_size;
    const uint32_t now = get_uticks();
#if AUDIO_TRACE
    if (audio_trace.sb_svc_us) {
        const uint32_t gap = now - audio_trace.sb_svc_us;
        audio_trace.sb_svc_hist[audio_trace_bucket_us(gap)]++;
        if (gap > audio_trace.sb_svc_max_us)
            audio_trace.sb_svc_max_us = gap;
        if (gap >= 4000u)
            audio_trace_event(AT_EV_SVC, gap);
    }
    audio_trace.sb_svc_us = now | 1u;
#endif
    /* The 8237 block of a single-cycle DSP block ended first and the guest
     * has armed the channel again. On a real PC this does not happen at
     * UFO INTRO's timing; here a tick delivered late lets the next tick
     * restart the 8237 before the DSP block ended, and from then on the DSP
     * ends a few bytes past every 8237 TC. At the re-arm the rest would take
     * the first bytes of the next block before the guest has mixed its last
     * channel into them (it does so after DSP 14h, 0x13D39): at every block,
     * a rattle at the guest's 14 Hz block rate (AUDIO_TRACE io: E at 8237
     * position 3..4 inside the DSP command). Hold the whole rest until the
     * next DMA command, which drops it (pcm_start) and so realigns DSP and
     * 8237, or SB16_RESID_HOLD_US, then play it on. */
    if (s->resid == SB16_RESID_STALLED) {
        s->resid = SB16_RESID_HELD;
        s->resid_until_us = now + SB16_RESID_HOLD_US;
#if AUDIO_TRACE
        audio_trace_event(AT_EV_RESID_HOLD, (uint32_t)s->left_till_irq);
        audio_trace_io(0xfffeu, 0, false, (uint16_t)dma_pos, (uint16_t)s->left_till_irq);
#endif
    }
    if (s->resid == SB16_RESID_HELD) {
        s->dma_clock_us = now;
        s->dma_credit = 0;
        if ((int32_t)(now - s->resid_until_us) < 0)
            return dma_pos;
        s->resid = SB16_RESID_NONE;
#if AUDIO_TRACE
        audio_trace.sb_resid_resume++;
        audio_trace_event(AT_EV_RESID_RESUME, (uint32_t)s->left_till_irq);
#endif
    }
    dma_clock_update(s, now);
    /* The head of a single-cycle block: UFO INTRO adds its last mixer
     * channel to the buffer after DSP 14h (0x13D39). A real CPU is far
     * ahead of the DSP's first bytes; here the guest is slower than the
     * paced reads, the first bytes lose that channel at every block, a
     * rattle at the guest's 14 Hz block rate (gone with the same EXE
     * patched to start the DSP after the mix). Read nothing for
     * SB16_HEAD_DELAY_US, then the owed bytes at once with their paced
     * timestamps; the fixed output delay (SB16_TL_DELAY) covers it. Not
     * for blocks shorter than the capture delay: their IRQ stays on time.
     * The 8237 count of the head lags by the same time. */
    if (s->snap_pending &&
        (int32_t)(now - (s->snap_at_us - (SB16_SNAP_DELAY_US - SB16_HEAD_DELAY_US))) < 0 &&
        (uint32_t)s->block_size * (1000000u / SB16_SNAP_DELAY_US) > (uint32_t)s->bytes_per_second)
        return dma_pos;
    if (s->snap_pending && (int32_t)(now - s->snap_at_us) >= 0)
        sb16_snapshot_tail(s, nchan & 4 ? s->isa_hdma : s->isa_dma, nchan,
                           dma_pos, dma_len);
#if AUDIO_TRACE
    else if (s->snap_len)
        sb16_trace_tail(s, nchan & 4 ? s->isa_hdma : s->isa_dma, nchan,
                        dma_pos, dma_len, now);
#endif
    /* DSP and controller counts are independent. The 8237 owns TC,
     * masking and auto-init; never wrap a non-auto controller block.
     * One service may still span several auto-init blocks. */
    IsaDma *isa_dma = nchan & 4 ? s->isa_hdma : s->isa_dma;
    while (s->dma_running && dma_pos < dma_len) {
        int copy = (int)(s->dma_credit / SB16_DMA_CREDIT_SCALE);
        if (copy > s->left_till_irq)
            copy = s->left_till_irq;
        if (copy > dma_len - dma_pos)
            copy = dma_len - dma_pos;
        if (nchan & 4)
            copy &= ~1;
        if (copy <= 0)
            break;
        const int written = write_audio(s, nchan, dma_pos, dma_len, copy);
        s->dma_credit -= (uint32_t)written * SB16_DMA_CREDIT_SCALE;
        /* Publish controller progress, including TC, before the DSP
         * interrupt. Only a controller in auto-init can return zero. */
        dma_pos = i8257_dma_commit_position(isa_dma, nchan, dma_pos + written);
        s->left_till_irq -= written;
        if (s->left_till_irq == 0) {
            sb16_raise_irq(s, nchan & 4 ? SB16_IRQ_16BIT : SB16_IRQ_8BIT);
            s->left_till_irq = s->block_size;
            if (!s->dma_auto) {
#if AUDIO_TRACE
                audio_trace.sb_end_us = get_uticks() | 1u;
                sb16_trace_tail_end(s);
#endif
                control(s, 0);
                s->snap_pending = false;
                s->snap_len = 0;
                s->resid = SB16_RESID_NONE;
                /* No forced silence, no restart carry, no queue flush. */
            }
        }
        if (written < copy)
            break;
    }
    /* Non-auto 8237 at TC, DSP block unfinished: wait for the next arm. */
    if (s->dma_running && !s->dma_auto && s->left_till_irq > 0 && dma_pos >= dma_len) {
        s->resid = SB16_RESID_STALLED;
        s->snap_pending = false;
        s->snap_len = 0;
    }
    return dma_pos;
}

/* Can the service wait? 0: no. Else the channels that need no run either:
 * bits 0-3 of the 8-bit controller, 4-7 of the other one. The reads are paced
 * by time and have their timestamps, and the output is 16 ms late, so a few
 * bytes more at once sound the same. But the end of a block is an interrupt:
 * that one is not late. With no transfer the timeline only repeats its last
 * level, four times as seldom. The code of a service is up to 2 KiB of flash,
 * which costs the guest as much of the XIP cache each time. */
unsigned __not_in_flash_func(sb16_later)(const SB16State *s, uint32_t now_us, uint32_t most_us)
{
    if (!s || (s->silence_pending && (int32_t)(now_us - s->silence_deadline_us) >= 0))
        return 0;
    if (!s->dma_running)
        return !sb16_tl_started(&s->timeline) ||
               (int32_t)(now_us - s->timeline.next_us) < (int32_t)(4u * most_us) ? 0x100u : 0u;
    if (s->bytes_per_second <= 0 || s->left_till_irq <= 0 || s->snap_pending || s->resid != SB16_RESID_NONE)
        return 0;
    const uint32_t elapsed = now_us - s->dma_clock_us;
    if (elapsed >= most_us || (uint64_t)elapsed * (uint32_t)s->bytes_per_second + s->dma_credit >=
                              (uint64_t)(uint32_t)s->left_till_irq * SB16_DMA_CREDIT_SCALE)
        return 0;
    return s->use_hdma ? 0x10u << (s->hdma & 3) : 1u << (s->dma & 3);
}

void sb16_service(SB16State *s, uint32_t now_us)
{
    if (!s)
        return;
    uint32_t limit = now_us;
    if (s->dma_running && s->bytes_per_second > 0) {
        const unsigned unit = s->use_hdma ? 2u : 1u;
        const unsigned chan = (s->use_hdma ? s->hdma : s->dma) & 3u;
        const I8257State *dma = s->use_hdma ? s->isa_hdma : s->isa_dma;
        if (dma && ((dma->mask & (1u << chan)) || s->resid == SB16_RESID_HELD)) {
            /* The DSP can assert DREQ while masked, but cannot accumulate
             * an unlimited backlog of transfers. Keep one pending unit. */
            dma_clock_update(s, now_us);
            const uint32_t pending = unit * SB16_DMA_CREDIT_SCALE;
            if (s->dma_credit > pending)
                s->dma_credit = pending;
        } else {
            /* Don't publish beyond an unprocessed request. A later DMA
             * callback must still be able to supply its sample at its time. */
            limit = s->dma_clock_us;
            const uint32_t pending = unit * SB16_DMA_CREDIT_SCALE;
            if (s->dma_credit >= pending)
                limit -= (s->dma_credit - pending) / (uint32_t)s->bytes_per_second;
        }
    }
    sb16_tl_render_before(&s->timeline, limit);
    if (s->silence_pending && (int32_t)(now_us - s->silence_deadline_us) >= 0) {
        s->silence_pending = false;
        sb16_raise_irq(s, SB16_IRQ_8BIT);
    }
}

/* Call before guest changes DSP or DMA registers. Deliver requests due
 * under the OLD configuration, before its memory address/rate changes. */
void sb16_sync(SB16State *s)
{
    if (!s)
        return;
    if (s->dma_running)
        i8257_dma_run(s->use_hdma ? s->isa_hdma : s->isa_dma);
    sb16_service(s, get_uticks());
}

/* Before the guest reads a count of the controller: where the transfer is now.
 * Not between the two bytes of it. */
void sb16_look(SB16State *s, const I8257State *d)
{
    if (s && s->dma_running && !d->flip_flop && !sb16_later(s, get_uticks(), SB16_LOOK_US))
        sb16_sync(s);
}

/* Producer service without a guest access, from the core0 periodic IRQ
 * (pc_audio_pump), at most once a millisecond: flash is fine. Only the
 * SB16's own 8237 channel runs. */
void sb16_pump(SB16State *s)
{
    if (!s)
        return;
    if (s->dma_running)
        i8257_dma_run_channel(s->use_hdma ? s->isa_hdma : s->isa_dma,
                              s->use_hdma ? s->hdma : s->dma);
    sb16_service(s, get_uticks());
}

void __not_in_flash_func(sb16_getsample)(SB16State *s, int *r_v, int *l_v)
{
    SB16Timeline *t = &s->timeline;
#if defined(PICO_RP2350) && PICO_RP2350
    if (sb16_tl_lease(t) != SB16_TL_FREE)
        return;
#endif
    if (!sb16_tl_started(t))
        sb16_tl_start(t, get_uticks());
#if AUDIO_TRACE
    const bool priming = t->warmup != 0;
    const uint32_t head = __atomic_load_n(&t->head, __ATOMIC_ACQUIRE);
    const uint32_t read = t->read;
    const unsigned queued = sb16_tl_before(read, head) ? (head - read) * 4u : 0u;
#endif
    uint32_t pcm;
    const bool valid = sb16_tl_pop(t, &pcm);
    const int l = (int16_t)pcm, r = (int16_t)(pcm >> 16);
#if AUDIO_TRACE
    audio_trace_sb(priming ? AT_SB_PRIME : valid ? AT_SB_PLAY : AT_SB_UNDER, l, queued);
#else
    (void)valid;
#endif
    *l_v += l;
    *r_v += r;
}

void sb16_audio_callback(void *opaque, uint8_t *stream, int free)
{
    SB16State *s = opaque;
    while (free >= 4) {
        int l = 0, r = 0;
        sb16_getsample(s, &r, &l);
        const uint32_t pcm = sb16_tl_pack((int16_t)l, (int16_t)r);
        memcpy(stream, &pcm, 4);
        stream += 4;
        free -= 4;
    }
}

#endif
