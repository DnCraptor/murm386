#ifndef SB16_TIMELINE_BACKEND_H
#define SB16_TIMELINE_BACKEND_H

/* Included by sb16.c after SB16State and the IRQ helpers. All production
 * is in guest/device thread mode, all consumption in the physical mixer.
 * DMA and IRQ timing never consult the physical output ring. */
extern uint32_t get_uticks(void);

#define SB16_DMA_CREDIT_SCALE 1000000u
#define SB16_DMA_MAX_CREDIT_BYTES 4096u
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

static int write_audio(SB16State *s, int nchan, int dma_pos, int dma_len, int len)
{
    IsaDma *isa_dma = nchan & 4 ? s->isa_hdma : s->isa_dma;
    uint8_t tmpbuf[512];
    int net = 0;
    while (net < len) {
        int n = len - net;
        if (n > dma_len - dma_pos)
            n = dma_len - dma_pos;
        if (n > (int)sizeof tmpbuf)
            n = sizeof tmpbuf;
        const int copied = i8257_dma_read_memory(isa_dma, nchan, tmpbuf, dma_pos, n);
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
    dma_clock_update(s, now);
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
#endif
                control(s, 0);
                /* No forced silence, no restart carry, no queue flush. */
            }
        }
        if (written < copy)
            break;
    }
    return dma_pos;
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
        if (dma && (dma->mask & (1u << chan))) {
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

/* Conservative source interval, using the same address arithmetic as
 * i8257_dma_read_memory. A masked or stopped channel cannot read RAM. */
void sb16_dma_source_range(SB16State *s, uint32_t *lo, uint32_t *hi)
{
    *lo = *hi = 0;
    if (!s || !s->dma_running || s->dma_paused || s->bytes_per_second <= 0)
        return;
    const unsigned ch = (s->use_hdma ? s->hdma : s->dma) & 3u;
    const I8257State *d = s->use_hdma ? s->isa_hdma : s->isa_dma;
    if (!d || (d->mask & (1u << ch)))
        return;
    const I8257Regs *r = &d->regs[ch];
    const uint32_t n = ((uint32_t)r->base[1] + 1u) << d->dshift;
    const uint32_t base = ((uint32_t)(r->pageh & 0x7fu) << 24) |
                          ((uint32_t)r->page << 16) | (uint32_t)r->now[0];
    if ((r->mode & 0x0cu) != 8u || (uint32_t)r->now[1] >= n)
        return;
    if (r->mode & 0x20u) {
        if (base < n - 1u || base == UINT32_MAX)
            return;
        *lo = base - (n - 1u);
        *hi = base + 1u;
    } else if (base <= UINT32_MAX - n) {
        *lo = base;
        *hi = base + n;
    }
}

static bool sb16_dma_overlap(uint32_t lo, uint32_t hi, uint32_t addr, uint32_t len)
{
    return len && lo < hi && addr < hi &&
           (addr >= lo || len > lo - addr);
}

/* A CPU store is ordered after requests already due, not after future
 * requests. Preserve future reads of the guest's newly written bytes. */
void sb16_dma_before_write(SB16State *s, uint32_t addr, uint32_t len)
{
    uint32_t lo, hi;
    sb16_dma_source_range(s, &lo, &hi);
    if (!sb16_dma_overlap(lo, hi, addr, len))
        return;
    const unsigned ch = (s->use_hdma ? s->hdma : s->dma) & 3u;
    const I8257State *d = s->use_hdma ? s->isa_hdma : s->isa_dma;
    const I8257Regs *r = &d->regs[ch];
    const uint32_t pos = (uint32_t)r->now[1];
    const uint32_t remain = hi - lo - pos;
    const uint64_t credit = s->dma_credit +
        (uint64_t)(get_uticks() - s->dma_clock_us) * (uint32_t)s->bytes_per_second;
    uint32_t due = credit >= (uint64_t)SB16_DMA_MAX_CREDIT_BYTES * SB16_DMA_CREDIT_SCALE ?
        SB16_DMA_MAX_CREDIT_BYTES : (uint32_t)(credit / SB16_DMA_CREDIT_SCALE);
    if (!s->dma_auto && due > (uint32_t)s->left_till_irq)
        due = (uint32_t)s->left_till_irq;
    due &= ~((1u << d->dshift) - 1u);
    if (!due)
        return;
    /* A controller auto-init may cross TC and read the start again.
     * Otherwise only the due prefix of the current block matters. */
    if (!(r->mode & 0x10u) || due <= remain) {
        if (due > remain)
            due = remain;
        const uint32_t first = (r->mode & 0x20u) ? hi - pos - due : lo + pos;
        if (!sb16_dma_overlap(first, first + due, addr, len))
            return;
    }
    sb16_sync(s);
}

void __not_in_flash_func(sb16_getsample)(SB16State *s, int *r_v, int *l_v)
{
    SB16Timeline *t = &s->timeline;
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
