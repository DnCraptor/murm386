/*
 * QEMU Soundblaster 16 emulation
 *
 * Copyright (c) 2003-2005 Vassili Karpov (malc)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "sb16.h"
#include "cdaudio.h"
#include <pico.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "i8257.h"
#include "audio_trace.h"
#include "sb16_timeline_pcm.h"

#if defined(BUILD_ESP32) || defined(RP2350_BUILD)
void *pcmalloc(long size);
#else
#define pcmalloc malloc
#endif

#ifdef SB16_LOG
#define dolog(...) fprintf(stderr, "sb16: " __VA_ARGS__)
#define qemu_log_mask(_, ...) fprintf(stderr, "sb16: " __VA_ARGS__)
#else
#define dolog(...)
#define qemu_log_mask(_, ...)
#endif

/* #define DEBUG */
/* #define DEBUG_SB16_MOST */

#ifdef DEBUG
#define ldebug(...) dolog (__VA_ARGS__)
#else
#define ldebug(...)
#endif

typedef enum {
    AUDIO_FORMAT_U8,
    AUDIO_FORMAT_S8,
    AUDIO_FORMAT_U16,
    AUDIO_FORMAT_S16,
} AudioFormat;

static const char e3[] = "COPYRIGHT (C) CREATIVE TECHNOLOGY LTD, 1992.";

struct SB16State {
//    QEMUSoundCard card;
    void *pic;
    void (*set_irq)(void *pic, int irq, int level);
    uint32_t irq;
    uint32_t dma;
    uint32_t hdma;
    uint32_t port;
    uint32_t ver;
    IsaDma *isa_dma;
    IsaDma *isa_hdma;

    int in_index;
    int out_data_len;
    int fmt_stereo;
    int fmt_signed;
    int fmt_bits;
    AudioFormat fmt;
    int dma_auto;
    int block_size;
    int dma8_block_size;  /* DSP 48h, in bytes, for subsequent legacy DMA starts. */
    int fifo;
    int freq;
    int time_const;
    int speaker;
    int16_t direct_dac_sample;
    int needed_bytes;
    int cmd;
    int use_hdma;
    int highspeed;
    int can_write;

    int v2x6;

    uint8_t csp_param;
    uint8_t csp_value;
    uint8_t csp_mode;
    uint8_t csp_regs[256];
    uint8_t csp_index;
    uint8_t csp_reg83[4];
    int csp_reg83r;
    int csp_reg83w;

    uint8_t in2_data[10];
    uint8_t out_data[50];
    uint8_t test_reg;
    uint8_t last_read_byte;
    int left_till_irq;

    int dma_running;
    bool dma_paused;
    bool dac_direct;
    uint8_t resid;        /* SB16_RESID_*, sb16_timeline_backend.h */
    uint32_t dma_clock_us;
    uint32_t dma_credit;  /* one byte of credit = 1000000 units */
    uint32_t silence_deadline_us;
    bool silence_pending;
    int bytes_per_second;
    int align;
    SB16Timeline timeline;
    SB16TimelinePCM pcm_partial;
    int pcm_stream_rate;
    uint8_t pcm_stream_mode;
    /* Tail of the running single-cycle block, read from guest memory once,
     * SB16_SNAP_DELAY_US after the start (see sb16_snapshot_tail). The
     * paced reads still time every byte; these bytes only supply data.
     * While pending the word holds the capture time, afterwards the 8237
     * position of snap[0]: no heap growth. A held DSP residual (no
     * capture then) keeps its deadline in the same word. */
    bool snap_pending;
    uint16_t snap_len;
    union {
        uint32_t snap_at_us;
        uint32_t snap_pos;
        uint32_t resid_until_us;
    };
#define SB16_SNAP_BYTES 512
    uint8_t snap[SB16_SNAP_BYTES];

//    QEMUTimer *aux_ts;
    /* mixer state */
    int mixer_nreg;
    uint8_t mixer_regs[256];

    uint8_t e2_valadd;
    uint8_t e2_valxor;
};

static int magic_of_irq (int irq)
{
    switch (irq) {
    case 5:
        return 2;
    case 7:
        return 4;
    case 9:
        return 1;
    case 10:
        return 8;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "bad irq %d\n", irq);
        return 2;
    }
}

static int irq_of_magic (int magic)
{
    switch (magic) {
    case 1:
        return 9;
    case 2:
        return 5;
    case 4:
        return 7;
    case 8:
        return 10;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "bad irq magic %d\n", magic);
        return -1;
    }
}

enum {
    SB16_IRQ_8BIT = 1,
    SB16_IRQ_16BIT = 2,
    SB16_IRQ_DMA_MASK = SB16_IRQ_8BIT | SB16_IRQ_16BIT,
};

static bool sb16_irq_pending(const SB16State *s)
{
    return (s->mixer_regs[0x82] & SB16_IRQ_DMA_MASK) != 0;
}

static void sb16_raise_irq(SB16State *s, uint8_t source)
{
    const bool pending = sb16_irq_pending(s);
    s->mixer_regs[0x82] |= source;
    if (!pending)
        s->set_irq(s->pic, s->irq, 1);
}

static bool sb16_ack_irq(SB16State *s, uint8_t source)
{
    if (!(s->mixer_regs[0x82] & source))
        return false;

    s->mixer_regs[0x82] &= ~source;
    if (!sb16_irq_pending(s))
        s->set_irq(s->pic, s->irq, 0);
    return true;
}

#if 0
static void log_dsp (SB16State *dsp)
{
    ldebug ("%s:%s:%d:%s:dmasize=%d:freq=%d:const=%d:speaker=%d\n",
            dsp->fmt_stereo ? "Stereo" : "Mono",
            dsp->fmt_signed ? "Signed" : "Unsigned",
            dsp->fmt_bits,
            dsp->dma_auto ? "Auto" : "Single",
            dsp->block_size,
            dsp->freq,
            dsp->time_const,
            dsp->speaker);
}
#endif

/* Retained for source comparison during the hardware trial, not compiled. */
#if 0
static void speaker (SB16State *s, int on)
{
    s->speaker = on;
    /* AUD_enable (s->voice, on); */
}

extern uint32_t get_uticks(void);

#define SB16_DMA_CREDIT_SCALE 1000000u
/* Longest gap between single-cycle blocks still treated as restart
 * latency (credited). Not the playout reserve: a longer gap is a pause
 * the guest made on purpose (UFO GEOSCAPE: ~10 ms every 137.5 ms). */
#define SB16_RESTART_CARRY_US 4000u

/* Count DSP requests in real time, not guest instructions or FIFO space.
 * A 64-bit multiply handles long service gaps without overflow. The
 * saturated credit and its conversion to whole bytes are 32-bit. */
static void dma_clock_update(SB16State *s, uint32_t now_us)
{
    const uint32_t elapsed = now_us - s->dma_clock_us;
    s->dma_clock_us = now_us;
    if (!elapsed || s->bytes_per_second <= 0)
        return;
    const uint32_t cap = AUDIO_BUF_LEN * SB16_DMA_CREDIT_SCALE;
    const uint64_t credit = (uint64_t)elapsed *
                            (uint32_t)s->bytes_per_second + s->dma_credit;
#if AUDIO_TRACE
    if (credit > cap)
        audio_trace.sb_credit_cap++;
#endif
    s->dma_credit = credit > cap ? cap : (uint32_t)credit;
}

static void control (SB16State *s, int hold)
{
    int dma = s->use_hdma ? s->hdma : s->dma;
    IsaDma *isa_dma = s->use_hdma ? s->isa_hdma : s->isa_dma;
    if (hold) {
        /* Start/resume after a stop; a running stream keeps its clock.
         * A carried clock (pcm_start) also counts the time since the
         * previous block ended. */
        if (!s->dma_running) {
            const uint32_t now_us = get_uticks();
            if (!s->dma_clock_carry) {
                s->dma_clock_us = now_us;
            } else if (now_us - s->dma_clock_us > SB16_RESTART_CARRY_US) {
                /* A deliberate pause between blocks: start a new clock. */
#if AUDIO_TRACE
                audio_trace.sb_carry_expired++;
#endif
                s->dma_credit = 0;
                s->dma_clock_us = now_us;
                /* What is still queued is the tail of the previous block;
                 * the DSP was idle after it. Rebuild the playout reserve
                 * at the block boundary, not in the middle of the tail:
                 * otherwise the queue keeps only the short tail as its
                 * reserve for the whole next block. */
                if (!s->audio_prime_pending) {
                    s->audio_prime_at = s->audio_q;
                    s->audio_prime_pending = true;
                }
            }
        }
        s->dma_clock_carry = false;
    } else if (s->dma_running) {
        /* Pause or end of a block: keep the requests already due and stop
         * the clock here. pcm_start decides whether the next transfer
         * continues this clock or starts a new one at zero. */
        dma_clock_update(s, get_uticks());
    } else {
        s->dma_credit = 0;
    }
    s->dma_running = hold;

    ldebug ("hold %d high %d dma %d\n", hold, s->use_hdma, dma);

    if (hold) {
        i8257_dma_hold_DREQ(isa_dma, dma);
        AUD_set_active_out (s->voice, 1);
    }
    else {
        i8257_dma_release_DREQ(isa_dma, dma);
        AUD_set_active_out (s->voice, 0);
    }
}

#if 0
static void aux_timer (void *opaque)
{
    SB16State *s = opaque;
    s->can_write = 1;
    s->set_irq(s->pic, s->irq, 1);
}
#endif

#define DMA8_AUTO 1

static void continue_dma8 (SB16State *s)
{
    if (s->freq > 0) {
        set_audio(s, s->fmt, s->freq, 1 << s->fmt_stereo);
        s->voice = s;
    }

    control (s, 1);
}

/* A host-side playout reserve absorbs batching of DMA requests.  No
 * extra guest bytes are fetched: the clock budget remains unchanged,
 * only the host output starts later. It must exceed the longest gap
 * between device services on core0 (AUDIO_TRACE "sb svc_max_us": up to
 * ~11 ms in UFO, e.g. long REP MOVS/XMS copies within one CPU burst);
 * otherwise every such gap is an underrun, i.e. a click. */
#define SB16_PLAYOUT_RESERVE_HZ 64u /* 15.6 ms */

static void pcm_start(SB16State *s)
{
    const bool same_format = s->pcm_stream_valid &&
        s->pcm_stream_rate == s->freq &&
        s->pcm_stream_format == s->fmt &&
        s->pcm_stream_stereo == s->fmt_stereo;
    /* Bytes already in the host queue were fetched by the DSP in the past
     * and a real card has played or is playing them: a new transfer of the
     * same format never discards them. Only a format change (or a start
     * from pause) is a new stream. */
    const bool keep = same_format && !s->dma_paused;
#if AUDIO_TRACE
    {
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
        if (keep && s->dma_running) {
            a->sb_start_running++;
            audio_trace_event(AT_EV_RUN, (uint32_t)a->sb_old_left);
        } else if (keep && s->audio_p != s->audio_q) {
            a->sb_start_carry++;
        } else {
            const uint32_t dropped = keep ? 0u : s->audio_q - s->audio_p;
            a->sb_start_new++;
            a->sb_drop_bytes += dropped;
            if (dropped)
                audio_trace_event(AT_EV_NEW, dropped);
        }
        a->sb_freq = (uint32_t)s->freq;
        a->sb_block = (uint32_t)s->block_size;
        a->sb_auto = (uint32_t)s->dma_auto;
    }
#endif
    s->dma_clock_carry = false;
    if (keep && s->dma_running) {
        /* Auto-init reissued at the block IRQ, or a block replaced before
         * its end (e.g. a timer-driven restart that comes early): the DSP
         * keeps requesting at the same rate, so the clock and the credit
         * continue. */
    } else if (keep && s->audio_p != s->audio_q) {
        /* Single-cycle block restarted while the previous one still plays
         * (typically from the IRQ handler). The host plays continuously,
         * so the restart latency must not be lost block after block, or
         * the playout reserve drains and underruns periodically. Carry
         * the clock from the end of the previous block (control()). */
        s->dma_clock_carry = true;
    } else {
        /* A new transfer must not inherit old DMA requests. */
        s->dma_credit = 0;
        s->dma_clock_us = get_uticks();
    }
    if (!keep) {
        s->audio_p = s->audio_q;
        s->audio_phase = 0;
    }
    if (s->audio_p == s->audio_q) {
        s->audio_prime_pending = false;
        /* Nothing left to play: rebuild the playout reserve. A stopped
         * stream already outputs the direct DAC level (0) in its gap; the
         * reserve continues it rather than repeating an older sample. */
        s->audio_phase = 0;
        s->audio_priming = true;
        if (!s->dma_running)
            s->audio_last_l = s->audio_last_r = 0;
    }
    s->pcm_stream_valid = 1;
    s->pcm_stream_rate = s->freq;
    s->pcm_stream_format = s->fmt;
    s->pcm_stream_stereo = s->fmt_stereo;
}

#endif /* superseded clock/reserve model */
#include "sb16_timeline_backend.h"

#if AUDIO_TRACE
/* Guest accesses of the DSP and of its 8-bit 8237 channel (AUDIO_TRACE). */
void sb16_trace_io(SB16State *s, int port, uint8_t val, bool write)
{
    if (!s)
        return;
    const int ch = s->dma & 3;
    const bool dma = (port >= 0 && port < 8 && (port >> 1) == ch) ||
                     (port >= 8 && port < 0x10) ||
                     port == (ch == 1 ? 0x83 : ch == 3 ? 0x82 : ch == 0 ? 0x87 : 0x81);
    if (!dma && !(port >= 0x220 && port < 0x230))
        return;
    audio_trace_io((uint16_t)port, val, write,
                   (uint16_t)i8257_dma_position(s->isa_dma, s->dma),
                   (uint16_t)(s->left_till_irq < 0 ? 0 : s->left_till_irq));
}
#endif

static void dma_cmd8 (SB16State *s, int mask, int dma_len)
{
    const int stereo = (s->mixer_regs[0x0e] & 2) != 0;
    /* Preserve the legacy rounding for odd SB Pro stereo blocks. */
    const int block_size = dma_len == -1 ? s->dma8_block_size & ~stereo
                                        : dma_len << stereo;
    if (block_size <= 0)
        return;

#if AUDIO_TRACE
    audio_trace.sb_old_left = s->left_till_irq;
#endif
    s->direct_dac_sample = 0;
    s->fmt = AUDIO_FORMAT_U8;
    s->use_hdma = 0;
    s->fmt_bits = 8;
    s->fmt_signed = 0;
    s->fmt_stereo = stereo;
    if (-1 == s->time_const) {
        if (s->freq <= 0)
            s->freq = 11025;
    }
    else {
        int tmp = (256 - s->time_const);
        s->freq = (1000000 + (tmp / 2)) / tmp;
        s->freq >>= s->fmt_stereo;
        s->time_const = -1;
    }

    s->block_size = block_size;
    s->left_till_irq = block_size;
    s->bytes_per_second = (s->freq << s->fmt_stereo);
    s->dma_auto = (mask & DMA8_AUTO) != 0;
    s->align = (1 << s->fmt_stereo) - 1;

    if (s->block_size & s->align) {
        qemu_log_mask(LOG_GUEST_ERROR, "warning: misaligned block size %d,"
                      " alignment %d\n", s->block_size, s->align + 1);
    }

    ldebug ("freq %d, stereo %d, sign %d, bits %d, "
            "dma %d, auto %d, fifo %d, high %d\n",
            s->freq, s->fmt_stereo, s->fmt_signed, s->fmt_bits,
            s->block_size, s->dma_auto, s->fifo, s->highspeed);

    pcm_start(s);
    continue_dma8 (s);
    s->dma_paused = false;
    speaker (s, 1);
}

static void dma_cmd (SB16State *s, uint8_t cmd, uint8_t d0, int dma_len)
{
#if AUDIO_TRACE
    audio_trace.sb_old_left = s->left_till_irq;
#endif
    s->direct_dac_sample = 0;
    s->use_hdma = cmd < 0xc0;
    s->fifo = (cmd >> 1) & 1;
    s->dma_auto = (cmd >> 2) & 1;
    s->fmt_signed = (d0 >> 4) & 1;
    s->fmt_stereo = (d0 >> 5) & 1;

    switch (cmd >> 4) {
    case 11:
        s->fmt_bits = 16;
        break;

    case 12:
        s->fmt_bits = 8;
        break;
    }

    if (-1 != s->time_const) {
#if 1
        int tmp = 256 - s->time_const;
        s->freq = (1000000 + (tmp / 2)) / tmp;
#else
        /* s->freq = 1000000 / ((255 - s->time_const) << s->fmt_stereo); */
        s->freq = 1000000 / ((255 - s->time_const));
#endif
        s->time_const = -1;
    }

    s->block_size = dma_len + 1;
    s->block_size <<= (s->fmt_bits == 16);
    if (!s->dma_auto) {
        /* It is clear that for DOOM and auto-init this value
           shouldn't take stereo into account, while Miles Sound Systems
           setsound.exe with single transfer mode wouldn't work without it
           wonders of SB16 yet again */
        s->block_size <<= s->fmt_stereo;
    }

    ldebug ("freq %d, stereo %d, sign %d, bits %d, "
            "dma %d, auto %d, fifo %d, high %d\n",
            s->freq, s->fmt_stereo, s->fmt_signed, s->fmt_bits,
            s->block_size, s->dma_auto, s->fifo, s->highspeed);

    if (16 == s->fmt_bits) {
        if (s->fmt_signed) {
            s->fmt = AUDIO_FORMAT_S16;
        }
        else {
            s->fmt = AUDIO_FORMAT_U16;
        }
    }
    else {
        if (s->fmt_signed) {
            s->fmt = AUDIO_FORMAT_S8;
        }
        else {
            s->fmt = AUDIO_FORMAT_U8;
        }
    }

    s->left_till_irq = s->block_size;

    s->bytes_per_second = (s->freq << s->fmt_stereo) << (s->fmt_bits == 16);
    s->highspeed = 0;
    s->align = (1 << (s->fmt_stereo + (s->fmt_bits == 16))) - 1;
    if (s->block_size & s->align) {
        qemu_log_mask(LOG_GUEST_ERROR, "warning: misaligned block size %d,"
                      " alignment %d\n", s->block_size, s->align + 1);
    }

    pcm_start(s);
    control (s, 1);
    s->dma_paused = false;
    speaker (s, 1);
}

static inline void dsp_out_data (SB16State *s, uint8_t val)
{
    ldebug ("outdata %#x\n", val);
    if ((size_t) s->out_data_len < sizeof (s->out_data)) {
        s->out_data[s->out_data_len++] = val;
    }
}

static inline uint8_t dsp_get_data (SB16State *s)
{
    if (s->in_index) {
        return s->in2_data[--s->in_index];
    }
    else {
        dolog ("buffer underflow\n");
        return 0;
    }
}

static void command (SB16State *s, uint8_t cmd)
{
    ldebug ("command %#x\n", cmd);

    if (cmd > 0xaf && cmd < 0xd0) {
        if (cmd & 8) {
            qemu_log_mask(LOG_UNIMP, "ADC not yet supported (command %#x)\n",
                          cmd);
        }

        switch (cmd >> 4) {
        case 11:
        case 12:
            break;
        default:
            qemu_log_mask(LOG_GUEST_ERROR, "%#x wrong bits\n", cmd);
        }
        s->needed_bytes = 3;
    }
    else {
        s->needed_bytes = 0;

        switch (cmd) {
        case 0x03:
            dsp_out_data (s, 0x10); /* s->csp_param); */
            goto warn;

        case 0x04:
            s->needed_bytes = 1;
            goto warn;

        case 0x05:
            s->needed_bytes = 2;
            goto warn;

        case 0x08:
            /* __asm__ ("int3"); */
            goto warn;

        case 0x0e:
            s->needed_bytes = 2;
            goto warn;

        case 0x09:
            dsp_out_data (s, 0xf8);
            goto warn;

        case 0x0f:
            s->needed_bytes = 1;
            goto warn;

        case 0x10:
            s->needed_bytes = 1;
            break;

        case 0x14:
            s->needed_bytes = 2;
            break;

        case 0x1c:              /* Auto-Initialize DMA DAC, 8-bit */
            dma_cmd8 (s, DMA8_AUTO, -1);
            break;

        case 0x20:              /* Direct ADC, Juice/PL */
            dsp_out_data (s, 0xff);
            goto warn;

        case 0x35:
            qemu_log_mask(LOG_UNIMP, "0x35 - MIDI command not implemented\n");
            break;

        case 0x40:
            /* Keep the current PCM clock while collecting parameters.
             * The new time constant takes effect at the next DMA start. */
            s->time_const = -1;
            s->needed_bytes = 1;
            break;

        case 0x41:
            s->time_const = -1;
            s->needed_bytes = 2;
            break;

        case 0x42:
            s->time_const = -1;
            s->needed_bytes = 2;
            goto warn;

        case 0x45:
            dsp_out_data (s, 0xaa);
            goto warn;

        case 0x47:                /* Continue Auto-Initialize DMA 16bit */
            break;

        case 0x48:
            s->needed_bytes = 2;
            break;

        case 0x74:
            s->needed_bytes = 2; /* DMA DAC, 4-bit ADPCM */
            qemu_log_mask(LOG_UNIMP, "0x75 - DMA DAC, 4-bit ADPCM not"
                          " implemented\n");
            break;

        case 0x75:              /* DMA DAC, 4-bit ADPCM Reference */
            s->needed_bytes = 2;
            qemu_log_mask(LOG_UNIMP, "0x74 - DMA DAC, 4-bit ADPCM Reference not"
                          " implemented\n");
            break;

        case 0x76:              /* DMA DAC, 2.6-bit ADPCM */
            s->needed_bytes = 2;
            qemu_log_mask(LOG_UNIMP, "0x74 - DMA DAC, 2.6-bit ADPCM not"
                          " implemented\n");
            break;

        case 0x77:              /* DMA DAC, 2.6-bit ADPCM Reference */
            s->needed_bytes = 2;
            qemu_log_mask(LOG_UNIMP, "0x74 - DMA DAC, 2.6-bit ADPCM Reference"
                          " not implemented\n");
            break;

        case 0x7d:
            qemu_log_mask(LOG_UNIMP, "0x7d - Autio-Initialize DMA DAC, 4-bit"
                          " ADPCM Reference\n");
            qemu_log_mask(LOG_UNIMP, "not implemented\n");
            break;

        case 0x7f:
            qemu_log_mask(LOG_UNIMP, "0x7d - Autio-Initialize DMA DAC, 2.6-bit"
                          " ADPCM Reference\n");
            qemu_log_mask(LOG_UNIMP, "not implemented\n");
            break;

        case 0x80:
            s->needed_bytes = 2;
            break;

        case 0x90:
            dma_cmd8(s, DMA8_AUTO, -1);
            break;
        case 0x91:
            dma_cmd8(s, 0, -1);
            break;

        case 0xd0:              /* halt DMA operation. 8bit */
        case 0xd5:              /* halt DMA operation. 16bit */
            if (s->dma_running && s->fmt_bits == (cmd == 0xd0 ? 8 : 16)) {
                s->dma_paused = true;
                control(s, 0);
            }
            break;

        case 0xd1:              /* speaker on */
            speaker (s, 1);
            break;

        case 0xd3:              /* speaker off */
            speaker (s, 0);
            break;

        case 0xd4:              /* continue DMA operation. 8bit */
            /* KQ6 (or maybe Sierras audblst.drv in general) resets
               the frequency between halt/continue */
            if (s->dma_paused && s->fmt_bits == 8) {
                continue_dma8(s);
                s->dma_paused = false;
            }
            break;

        case 0xd6:              /* continue DMA operation. 16bit */
            if (s->dma_paused && s->fmt_bits == 16) {
                control(s, 1);
                s->dma_paused = false;
            }
            break;

        case 0xd9:              /* exit auto-init DMA after this block. 16bit */
            s->dma_auto = 0;
            break;

        case 0xda:              /* exit auto-init DMA after this block. 8bit */
            s->dma_auto = 0;
            break;

        case 0xe0:              /* DSP identification */
            s->needed_bytes = 1;
            break;

        case 0xe1:
            dsp_out_data (s, s->ver & 0xff);
            dsp_out_data (s, s->ver >> 8);
            break;

        case 0xe2:
            s->needed_bytes = 1;
            goto warn;

        case 0xe3:
            {
                int i;
                for (i = sizeof (e3) - 1; i >= 0; --i)
                    dsp_out_data (s, e3[i]);
            }
            break;

        case 0xe4:              /* write test reg */
            s->needed_bytes = 1;
            break;

        case 0xe7:
            qemu_log_mask(LOG_UNIMP, "Attempt to probe for ESS (0xe7)?\n");
            break;

        case 0xe8:              /* read test reg */
            dsp_out_data (s, s->test_reg);
            break;

        case 0xf2:
        case 0xf3:
            dsp_out_data (s, 0xaa);
            sb16_raise_irq(s, cmd == 0xf2 ? SB16_IRQ_8BIT : SB16_IRQ_16BIT);
            break;

        case 0xf9:
            s->needed_bytes = 1;
            goto warn;

        case 0xfa:
            dsp_out_data (s, 0);
            goto warn;

        case 0xfc:              /* FIXME */
        case 0xf8:
            dsp_out_data (s, 0);
            goto warn;

        default:
            qemu_log_mask(LOG_UNIMP, "Unrecognized command %#x\n", cmd);
            break;
        }
    }

    if (!s->needed_bytes) {
        ldebug ("\n");
    }

 exit:
    if (!s->needed_bytes) {
        s->cmd = -1;
    }
    else {
        s->cmd = cmd;
    }
    return;

 warn:
    qemu_log_mask(LOG_UNIMP, "warning: command %#x,%d is not truly understood"
                  " yet\n", cmd, s->needed_bytes);
    goto exit;

}

static uint16_t dsp_get_lohi (SB16State *s)
{
    uint8_t hi = dsp_get_data (s);
    uint8_t lo = dsp_get_data (s);
    return (hi << 8) | lo;
}

static uint16_t dsp_get_hilo (SB16State *s)
{
    uint8_t lo = dsp_get_data (s);
    uint8_t hi = dsp_get_data (s);
    return (hi << 8) | lo;
}

static void complete (SB16State *s)
{
    int d0, d1, d2;
    ldebug ("complete command %#x, in_index %d, needed_bytes %d\n",
            s->cmd, s->in_index, s->needed_bytes);

    if (s->cmd > 0xaf && s->cmd < 0xd0) {
        d2 = dsp_get_data (s);
        d1 = dsp_get_data (s);
        d0 = dsp_get_data (s);

        if (s->cmd & 8) {
            dolog ("ADC params cmd = %#x d0 = %d, d1 = %d, d2 = %d\n",
                   s->cmd, d0, d1, d2);
        }
        else {
            ldebug ("cmd = %#x d0 = %d, d1 = %d, d2 = %d\n",
                    s->cmd, d0, d1, d2);
            dma_cmd (s, s->cmd, d0, d1 + (d2 << 8));
        }
    }
    else {
        switch (s->cmd) {
        case 0x04:
            s->csp_mode = dsp_get_data (s);
            s->csp_reg83r = 0;
            s->csp_reg83w = 0;
            ldebug ("CSP command 0x04: mode=%#x\n", s->csp_mode);
            break;

        case 0x05:
            s->csp_param = dsp_get_data (s);
            s->csp_value = dsp_get_data (s);
            ldebug ("CSP command 0x05: param=%#x value=%#x\n",
                    s->csp_param,
                    s->csp_value);
            break;

        case 0x0e:
            d0 = dsp_get_data (s);
            d1 = dsp_get_data (s);
            ldebug ("write CSP register %d <- %#x\n", d1, d0);
            if (d1 == 0x83) {
                ldebug ("0x83[%d] <- %#x\n", s->csp_reg83r, d0);
                s->csp_reg83[s->csp_reg83r % 4] = d0;
                s->csp_reg83r += 1;
            }
            else {
                s->csp_regs[d1] = d0;
            }
            break;

        case 0x0f:
            d0 = dsp_get_data (s);
            ldebug ("read CSP register %#x -> %#x, mode=%#x\n",
                    d0, s->csp_regs[d0], s->csp_mode);
            if (d0 == 0x83) {
                ldebug ("0x83[%d] -> %#x\n",
                        s->csp_reg83w,
                        s->csp_reg83[s->csp_reg83w % 4]);
                dsp_out_data (s, s->csp_reg83[s->csp_reg83w % 4]);
                s->csp_reg83w += 1;
            }
            else {
                dsp_out_data (s, s->csp_regs[d0]);
            }
            break;

        case 0x10:
            /* The guest supplies the timing. Hold the last DAC value. */
            sb16_direct_dac(s, (dsp_get_data(s) - 128) * 256);
            break;

        case 0x14:
            dma_cmd8 (s, 0, dsp_get_lohi (s) + 1);
            break;

        case 0x40:
            s->time_const = dsp_get_data (s);
            ldebug ("set time const %d\n", s->time_const);
            break;

        case 0x41:
        case 0x42:
            /*
             * 0x41 is documented as setting the output sample rate,
             * and 0x42 the input sample rate, but in fact SB16 hardware
             * seems to have only a single sample rate under the hood,
             * and FT2 sets output freq with this (go figure).  Compare:
             * http://homepages.cae.wisc.edu/~brodskye/sb16doc/sb16doc.html#SamplingRate
             */
            d0 = dsp_get_hilo (s);
            if (s->dma_running && s->freq != d0) {
                s->dma_clock_us = get_uticks();
                s->dma_credit = 0;
            }
            s->freq = d0;
            if (s->pcm_stream_mode)
                s->pcm_stream_rate = d0;
            s->bytes_per_second =
                (s->freq << s->fmt_stereo) << (s->fmt_bits == 16);
            ldebug ("set freq %d\n", s->freq);
            break;

        case 0x48:
            s->dma8_block_size = dsp_get_lohi(s) + 1;
            ldebug ("set dma block len %d\n", s->dma8_block_size);
            break;

        case 0x74:
        case 0x75:
        case 0x76:
        case 0x77:
            /* ADPCM stuff, ignore */
            break;

        case 0x80:
            {
                uint32_t rate = s->freq > 0 ? s->freq : 11025;
                uint32_t samples = dsp_get_lohi(s) + 1;
                uint32_t duration_us = ((uint64_t)samples * 1000000 + rate - 1) / rate;
                s->silence_deadline_us = get_uticks() + duration_us;
                s->silence_pending = true;
                s->dac_direct = false;
                sb16_tl_event(&s->timeline, get_uticks(), 0);
            }
            break;

        case 0xe0:
            d0 = dsp_get_data (s);
            s->out_data_len = 0;
            ldebug ("E0 data = %#x\n", d0);
            dsp_out_data (s, ~d0);
            break;

        case 0xe2:
            d0 = dsp_get_data (s);
            s->e2_valadd += ((uint8_t) d0) ^ s->e2_valxor;
            s->e2_valxor = (s->e2_valxor >> 2) | (s->e2_valxor << 6);
            i8257_dma_write_memory(s->isa_dma, s->dma, &(s->e2_valadd), 0, 1);
            break;

        case 0xe4:
            s->test_reg = dsp_get_data (s);
            break;

        case 0xf9:
            d0 = dsp_get_data (s);
            ldebug ("command 0xf9 with %#x\n", d0);
            switch (d0) {
            case 0x0e:
                dsp_out_data (s, 0xff);
                break;

            case 0x0f:
                dsp_out_data (s, 0x07);
                break;

            case 0x37:
                dsp_out_data (s, 0x38);
                break;

            default:
                dsp_out_data (s, 0x00);
                break;
            }
            break;

        default:
            qemu_log_mask(LOG_UNIMP, "complete: unrecognized command %#x\n",
                          s->cmd);
            return;
        }
    }

    ldebug ("\n");
    s->cmd = -1;
}

static void legacy_reset (SB16State *s)
{
    s->freq = 11025;
    s->fmt_signed = 0;
    s->fmt_bits = 8;
    s->fmt_stereo = 0;
    s->fmt = AUDIO_FORMAT_U8;
}

static void reset (SB16State *s)
{
    s->silence_pending = false;
    s->dac_direct = false;
    s->direct_dac_sample = 0;
    s->set_irq(s->pic, s->irq, 0);
    if (s->dma_auto) {
        s->set_irq(s->pic, s->irq, 1);
        s->set_irq(s->pic, s->irq, 0);
    }

    s->mixer_regs[0x82] = 0;
    s->dma_auto = 0;
    s->in_index = 0;
    s->out_data_len = 0;
    s->left_till_irq = 0;
    s->resid = 0;
    s->needed_bytes = 0;
    s->block_size = -1;
    s->dma8_block_size = 0;
    s->highspeed = 0;
    s->v2x6 = 0;
    s->cmd = -1;
    s->time_const = -1;

    s->e2_valadd = 0xaa;
    s->e2_valxor = 0x96;

    dsp_out_data (s, 0xaa);
    speaker (s, 0);
    control (s, 0);
    s->pcm_stream_mode = 0;
    s->pcm_partial = (SB16TimelinePCM){0};
    s->snap_pending = false;
    s->snap_len = 0;
    s->dma_paused = false;
    s->dma_credit = 0;
    sb16_tl_event(&s->timeline, get_uticks(), 0);
    legacy_reset (s);
}

void sb16_dsp_write(void *opaque, uint32_t nport, uint32_t val)
{
    SB16State *s = opaque;
    int iport;

    iport = nport - s->port;

    if (iport == 0x06 || iport == 0x0c)
        sb16_sync(s);
    ldebug ("write %#x <- %#x\n", nport, val);
    switch (iport) {
    case 0x06:
        switch (val) {
        case 0x00:
            if (s->v2x6 == 1) {
                reset (s);
            }
            s->v2x6 = 0;
            break;

        case 0x01:
        case 0x03:              /* FreeBSD kludge */
            s->v2x6 = 1;
            break;

        case 0xc6:
            s->v2x6 = 0;        /* Prince of Persia, csp.sys, diagnose.exe */
            break;

        case 0xb8:              /* Panic */
            reset (s);
            break;

        case 0x39:
            dsp_out_data (s, 0x38);
            reset (s);
            s->v2x6 = 0x39;
            break;

        default:
            s->v2x6 = val;
            break;
        }
        break;

    case 0x0c:                  /* write data or command | write status */
/*         if (s->highspeed) */
/*             break; */

        /* Simulate DSP busy after receiving a byte.  On real hardware
         * the DSP briefly goes busy (port 0x22C bit 7=1) while it
         * processes each written byte.  Games poll for this busy→ready
         * transition before writing the next byte. */
        s->can_write = 0;

        if (s->needed_bytes == 0) {
            command (s, val);
#if 0
            if (0 == s->needed_bytes) {
                log_dsp (s);
            }
#endif
        }
        else {
            if (s->in_index == sizeof (s->in2_data)) {
                dolog ("in data overrun\n");
            }
            else {
                s->in2_data[s->in_index++] = val;
                if (s->in_index == s->needed_bytes) {
                    s->needed_bytes = 0;
                    complete (s);
#if 0
                    log_dsp (s);
#endif
                }
            }
        }
        break;

    default:
        ldebug ("(nport=%#x, val=%#x)\n", nport, val);
        break;
    }
}

uint32_t sb16_dsp_read(void *opaque, uint32_t nport)
{
    SB16State *s = opaque;
    int iport, retval, ack = 0;

    iport = nport - s->port;
    /* Completion/status must observe requests due under the current DMA
     * configuration. A guest can reuse the source immediately after ACK. */
    if (s->dma_running && (iport == 0x0e || iport == 0x0f))
        sb16_sync(s);
    else if (s->silence_pending)
        sb16_service(s, get_uticks());

    switch (iport) {
    case 0x06:                  /* reset */
        retval = 0xff;
        break;

    case 0x0a:                  /* read data */
        if (s->out_data_len) {
            retval = s->out_data[--s->out_data_len];
            s->last_read_byte = retval;
        }
        else {
            if (s->cmd != -1) {
                dolog ("empty output buffer for command %#x\n",
                       s->cmd);
            }
            retval = s->last_read_byte;
            /* goto error; */
        }
        break;

    case 0x0c:                  /* 0 can write / write-buffer status */
        /* Bit 7: DSP busy.  Brief pulse when DMA block completes.
         * Auto-clears after one read so the two-phase poll pattern
         * (wait-busy then wait-ready) works even with CLI. */
        retval = s->can_write ? 0 : 0x80;
        if (!s->can_write)
            s->can_write = 1;
        break;

    case 0x0d:                  /* timer interrupt clear */
        /* dolog ("timer interrupt clear\n"); */
        retval = 0;
        break;

    case 0x0e:                  /* data available status | irq 8 ack */
        /* Bit 7: on real SB hardware this indicates an 8-bit IRQ is
         * pending.  Games poll this port to detect DMA completion.
         * Also set when DSP has output data available. */
        retval = (s->mixer_regs[0x82] & SB16_IRQ_8BIT) ? 0x80
               : (!s->out_data_len || s->highspeed) ? 0 : 0x80;
        ack = sb16_ack_irq(s, SB16_IRQ_8BIT);
        break;

    case 0x0f:                  /* irq 16 ack */
        retval = 0xff;
        ack = sb16_ack_irq(s, SB16_IRQ_16BIT);
        break;

    default:
        goto error;
    }

    if (!ack) {
        ldebug ("read %#x -> %#x\n", nport, retval);
    }

    return retval;

 error:
    dolog ("warning: dsp_read %#x error\n", nport);
    return 0xff;
}

static void reset_mixer (SB16State *s)
{
    int i;

    memset (s->mixer_regs, 0xff, 0x7f);
    memset (s->mixer_regs + 0x83, 0xff, sizeof (s->mixer_regs) - 0x83);

    s->mixer_regs[0x02] = 4;    /* master volume 3bits */
    s->mixer_regs[0x06] = 4;    /* MIDI volume 3bits */
    s->mixer_regs[0x08] = 0;    /* CD volume 3bits */
    s->mixer_regs[0x0a] = 0;    /* voice volume 2bits */

    /* d5=input filt, d3=lowpass filt, d1,d2=input source */
    s->mixer_regs[0x0c] = 0;

    /* d5=output filt, d1=stereo switch */
    s->mixer_regs[0x0e] = 0;

    /* voice volume L d5,d7, R d1,d3 */
    s->mixer_regs[0x04] = (4 << 5) | (4 << 1);
    /* master ... */
    s->mixer_regs[0x22] = (4 << 5) | (4 << 1);
    /* MIDI ... */
    s->mixer_regs[0x26] = (4 << 5) | (4 << 1);

    for (i = 0x30; i < 0x48; i++) {
        s->mixer_regs[i] = 0x20;
    }
}

void sb16_mixer_write_indexb(void *opaque, uint32_t nport, uint32_t val)
{
    SB16State *s = opaque;
    (void) nport;
    s->mixer_nreg = val;
}

void sb16_mixer_write_datab(void *opaque, uint32_t nport, uint32_t val)
{
    SB16State *s = opaque;

    (void) nport;
    sb16_sync(s);
    ldebug ("mixer_write [%#x] <- %#x\n", s->mixer_nreg, val);

    switch (s->mixer_nreg) {
    case 0x00:
        reset_mixer (s);
        cdaudio_sb_volume(31, 31);
        break;

    /* The volume of the CD as the SB 2, the SB Pro and the SB 16 have it.
     * Until a program sets it, it is the full one: there is no SBCONFIG or
     * mixer program here that would do it at the start. */
    case 0x08:
        cdaudio_sb_volume((val >> 1 & 7u) * 31u / 7u, (val >> 1 & 7u) * 31u / 7u);
        break;
    case 0x28:
        cdaudio_sb_volume((val >> 5 & 7u) * 31u / 7u, (val >> 1 & 7u) * 31u / 7u);
        break;
    case 0x36:
    case 0x37:
        s->mixer_regs[s->mixer_nreg] = (uint8_t)val;
        cdaudio_sb_volume(s->mixer_regs[0x36] >> 3, s->mixer_regs[0x37] >> 3);
        break;

    case 0x80:
        {
            int irq = irq_of_magic (val);
            ldebug ("setting irq to %d (val=%#x)\n", irq, val);
            if (irq > 0 && irq != s->irq) {
                const bool pending = sb16_irq_pending(s);
                if (pending)
                    s->set_irq(s->pic, s->irq, 0);
                s->irq = irq;
                if (pending)
                    s->set_irq(s->pic, s->irq, 1);
            }
        }
        break;

    case 0x81:
        {
            int dma, hdma;

            dma = __builtin_ctz (val & 0xf);
            hdma = __builtin_ctz (val & 0xf0);
            if (dma != s->dma || hdma != s->hdma) {
                qemu_log_mask(LOG_GUEST_ERROR, "attempt to change DMA 8bit"
                              " %d(%d), 16bit %d(%d) (val=%#x)\n", dma, s->dma,
                              hdma, s->hdma, val);
            }
#if 0
            s->dma = dma;
            s->hdma = hdma;
#endif
        }
        break;

    case 0x82:
        qemu_log_mask(LOG_GUEST_ERROR, "attempt to write into IRQ status"
                      " register (val=%#x)\n", val);
        return;

    default:
        if (s->mixer_nreg >= 0x80) {
            ldebug ("attempt to write mixer[%#x] <- %#x\n", s->mixer_nreg, val);
        }
        break;
    }

    s->mixer_regs[s->mixer_nreg] = val;
}

uint32_t sb16_mixer_read(void *opaque, uint32_t nport)
{
    SB16State *s = opaque;

    (void) nport;
#ifndef DEBUG_SB16_MOST
    if (s->mixer_nreg != 0x82) {
        ldebug ("mixer_read[%#x] -> %#x\n",
                s->mixer_nreg, s->mixer_regs[s->mixer_nreg]);
    }
#else
    ldebug ("mixer_read[%#x] -> %#x\n",
            s->mixer_nreg, s->mixer_regs[s->mixer_nreg]);
#endif
    return s->mixer_regs[s->mixer_nreg];
}

/* Superseded byte FIFO, DMA callback and host resamplers. */
#if 0
static int write_audio (SB16State *s, int nchan, int dma_pos,
                        int dma_len, int len)
{
    IsaDma *isa_dma = nchan == s->dma ? s->isa_dma : s->isa_hdma;

    int temp, net;
#if defined(BUILD_ESP32) || defined(RP2350_BUILD)
    uint8_t tmpbuf[512];
#else
    uint8_t tmpbuf[4096];
#endif

    temp = len;
    net = 0;

    while (temp) {
        int left = dma_len - dma_pos;
        int copied;
        size_t to_copy;

        to_copy = temp;
        if (left < temp)
            to_copy = left;
        if (to_copy > sizeof (tmpbuf)) {
            to_copy = sizeof (tmpbuf);
        }

        copied = i8257_dma_read_memory(isa_dma, nchan, tmpbuf, dma_pos, to_copy);

        unsigned int len = AUDIO_BUF_LEN - (s->audio_q - s->audio_p);
        if (len > AUDIO_BUF_LEN)
            len = 0;
        if (copied < len)
            len = copied;
        if (len) {
            unsigned int q = s->audio_q % AUDIO_BUF_LEN;
            if (q + len < AUDIO_BUF_LEN) {
                memcpy(s->audio_buf + q, tmpbuf, len);
            } else {
                unsigned int r = AUDIO_BUF_LEN - q;
                memcpy(s->audio_buf + q, tmpbuf, r);
                memcpy(s->audio_buf, tmpbuf + r, len - r);
            }
            s->audio_q += len;
        }
        copied = len;

        temp -= copied;
        dma_pos = (dma_pos + copied) % dma_len;
        net += copied;

        if (!copied) {
#if defined(RP2350_BUILD) || defined(BUILD_ESP32)
            // Buffer full: release DREQ to stop DMA spinning
            i8257_dma_release_DREQ(isa_dma, nchan);
#endif
            break;
        }
    }
    return net;
}

static int SB_read_DMA (void *opaque, int nchan, int dma_pos, int dma_len)
{
    SB16State *s = opaque;
    int till, copy, written, free;

    if (s->dma_paused || !s->dma_running ||
        nchan != (int)(s->use_hdma ? s->hdma : s->dma) ||
        dma_pos < 0 || dma_pos >= dma_len)
        return dma_pos;

    if (s->block_size <= 0) {
        qemu_log_mask(LOG_GUEST_ERROR, "invalid block size=%d nchan=%d"
                      " dma_pos=%d dma_len=%d\n", s->block_size, nchan,
                      dma_pos, dma_len);
        return dma_pos;
    }

    if (s->left_till_irq < 0) {
        s->left_till_irq = s->block_size;
    }

    if (s->voice) {
        // RP2350/ESP32: Ignore audio_free, fill buffer as much as possible
#if !defined(RP2350_BUILD) && !defined(BUILD_ESP32)
        free = s->audio_free & ~s->align;
        if ((free <= 0) || !dma_len) {
            return dma_pos;
        }
#else
        free = dma_len;
#endif
    }
    else {
        free = dma_len;
    }

    copy = free;
    till = s->left_till_irq;

#ifdef DEBUG_SB16_MOST
    dolog ("pos:%06d %d till:%d len:%d\n",
           dma_pos, free, till, dma_len);
#endif

    if (till <= copy) {
        copy = till;
    }

    /* DREQ is represented by a level in the 8237 model. Limit how
     * much this asserted level may transfer by the DSP's clock credit.
     * Do not fetch even a single guest byte before its request is due. */
#if AUDIO_TRACE
    {
        const uint32_t now = get_uticks();
        if (audio_trace.sb_svc_us) {
            const uint32_t gap = now - audio_trace.sb_svc_us;
            audio_trace.sb_svc_hist[audio_trace_bucket_us(gap)]++;
            if (gap > audio_trace.sb_svc_max_us)
                audio_trace.sb_svc_max_us = gap;
            if (gap >= 4000u)
                audio_trace_event(AT_EV_SVC, gap);
        }
        audio_trace.sb_svc_us = now | 1u;
    }
#endif
    dma_clock_update(s, get_uticks());
    const unsigned int queued = s->audio_q - s->audio_p;
    if (queued >= AUDIO_BUF_LEN)
        return dma_pos;
    unsigned int budget = s->dma_credit / SB16_DMA_CREDIT_SCALE;
    const unsigned int room = AUDIO_BUF_LEN - queued;
    if (budget > room)
        budget = room;
    if (copy > (int)budget)
        copy = (int)budget;
    if (nchan & 4)
        copy &= ~1; /* The high DMA controller transfers words. */
    if (copy <= 0)
        return dma_pos;

    written = write_audio (s, nchan, dma_pos, dma_len, copy);
    s->dma_credit -= (uint32_t)written * SB16_DMA_CREDIT_SCALE;
    dma_pos = (dma_pos + written) % dma_len;
    s->left_till_irq -= written;

    if (s->left_till_irq <= 0) {
        sb16_raise_irq(s, nchan & 4 ? SB16_IRQ_16BIT : SB16_IRQ_8BIT);
        /* Signal DSP busy on port 0x22C so polling loops detect the
         * block completion.  Cleared on next read of port 0x22C. */
        if (s->dma_auto == 0) {
#if AUDIO_TRACE
            audio_trace.sb_end_us = get_uticks() | 1u;
#endif
            control (s, 0);
            speaker (s, 0);
        }
    }

#ifdef DEBUG_SB16_MOST
    ldebug ("pos %5d free %5d size %5d till % 5d copy %5d written %5d size %5d\n",
            dma_pos, free, dma_len, s->left_till_irq, copy, written,
            s->block_size);
#endif

    while (s->left_till_irq <= 0) {
        s->left_till_irq = s->block_size + s->left_till_irq;
    }

    return dma_pos;
}

static int gcd(int a, int b)
{
    while (b != 0) {
        int temp = b;
        b = a % b;
        a = temp;
    }
    return a;
}

// Optimized Resamplers using fixed-point stepping (eliminates large loops for dirty frequencies)

static int resample_s16m(int16_t *out, int olen, int os,
                         int16_t *in, int ip, int ilen, int itlen, int is)
{
    // Mono Input -> Stereo Output
    // olen: output buffer size in int16_t (pairs)
    // ilen: input buffer size in int16_t (samples)
    
    // Safety check: avoid divide by zero
    if (os <= 0) return 0;
    
    uint64_t step = ((uint64_t)is << 32) / os;
    uint64_t pos = 0;
    int j = 0;
    
    while (j + 1 < olen) {
        int input_idx = pos >> 32;
        if (input_idx >= ilen) break;
        
        int16_t val = in[(ip + input_idx) % itlen];
        out[j++] = val;
        out[j++] = val;
        
        pos += step;
    }
    return pos >> 32;
}

static int resample_s16s(int16_t *out, int olen, int os,
                         int16_t *in, int ip, int ilen, int itlen, int is)
{
    // Stereo Input -> Stereo Output
    // ilen: input buffer size in int16_t (samples, L+R interleave)
    // itlen: total buffer size in int16_t

    if (os <= 0) return 0;
    
    uint64_t step = ((uint64_t)is << 32) / os;
    uint64_t pos = 0;
    int j = 0;
    
    while (j + 1 < olen) {
        int input_idx = (pos >> 32) * 2; // Pairs
        if (input_idx + 1 >= ilen) break;
        
        out[j++] = in[(ip + input_idx) % itlen];
        out[j++] = in[(ip + input_idx + 1) % itlen];
        
        pos += step;
    }
    return (pos >> 32) * 2;
}

static int resample_u16m(int16_t *out, int olen, int os,
                         int16_t *in, int ip, int ilen, int itlen, int is)
{
    // U16 Mono -> Stereo
    if (os <= 0) return 0;
    
    uint64_t step = ((uint64_t)is << 32) / os;
    uint64_t pos = 0;
    int j = 0;
    
    while (j + 1 < olen) {
        int input_idx = pos >> 32;
        if (input_idx >= ilen) break;
        
        int16_t val = in[(ip + input_idx) % itlen] - 32768;
        out[j++] = val;
        out[j++] = val;
        
        pos += step;
    }
    return pos >> 32;
}

static int resample_u16s(int16_t *out, int olen, int os,
                         int16_t *in, int ip, int ilen, int itlen, int is)
{
    // U16 Stereo -> Stereo
    if (os <= 0) return 0;
    
    uint64_t step = ((uint64_t)is << 32) / os;
    uint64_t pos = 0;
    int j = 0;
    
    while (j + 1 < olen) {
        int input_idx = (pos >> 32) * 2;
        if (input_idx + 1 >= ilen) break;
        
        out[j++] = in[(ip + input_idx) % itlen] - 32768;
        out[j++] = in[(ip + input_idx + 1) % itlen] - 32768;
        
        pos += step;
    }
    return (pos >> 32) * 2;
}

static int resample_u8m(int16_t *out, int olen, int os,
                        uint8_t *in, int ip, int ilen, int itlen, int is)
{
    // U8 Mono -> Stereo
    if (os <= 0) return 0;

    uint64_t step = ((uint64_t)is << 32) / os;
    uint64_t pos = 0;
    int j = 0;

    while (j + 1 < olen) {
        int input_idx = pos >> 32;
        if (input_idx >= ilen) break;

        uint8_t d = in[(ip + input_idx) % itlen];
        int16_t sample = (int16_t)(d - 128) << 8;
        out[j++] = sample;
        out[j++] = sample;

        pos += step;
    }
    return pos >> 32;
}

static int resample_u8s(int16_t *out, int olen, int os,
                        uint8_t *in, int ip, int ilen, int itlen, int is)
{
    // U8 Stereo -> Stereo
    if (os <= 0) return 0;

    uint64_t step = ((uint64_t)is << 32) / os;
    uint64_t pos = 0;
    int j = 0;

    while (j + 1 < olen) {
        int input_idx = (pos >> 32) * 2;
        if (input_idx + 1 >= ilen) break;

        uint8_t d1 = in[(ip + input_idx) % itlen];
        uint8_t d2 = in[(ip + input_idx + 1) % itlen];
        
        out[j++] = (int16_t)(d1 - 128) << 8;
        out[j++] = (int16_t)(d2 - 128) << 8;

        pos += step;
    }
    return (pos >> 32) * 2;
}

void sb16_audio_callback (void *opaque, uint8_t *stream, int free)
{
    SB16State *s = opaque;
    s->audio_free = free;

    // Continue playing if buffer has data, even if DMA (active_out) has stopped
    if (s->dma_paused || (!s->active_out && s->audio_q == s->audio_p))
        return;

    unsigned int len = s->audio_q - s->audio_p;
    if (len > AUDIO_BUF_LEN) {
        s->audio_p = s->audio_q;
        return;
    }

    unsigned int p = s->audio_p % AUDIO_BUF_LEN;

    int i;
    switch (s->fmt) {
    case AUDIO_FORMAT_S16:
        if (s->fmt_stereo) {
            i = resample_s16s((int16_t *) stream, free / 2, SOUND_FREQUENCY,
                              (int16_t *) s->audio_buf, p / 2, len / 2,
                              AUDIO_BUF_LEN / 2, s->freq);
        } else {
            i = resample_s16m((int16_t *) stream, free / 2, SOUND_FREQUENCY,
                              (int16_t *) s->audio_buf, p / 2, len / 2,
                              AUDIO_BUF_LEN / 2, s->freq);
        }
        i *= 2;
        s->audio_p += i;
        break;
    case AUDIO_FORMAT_U16:
        if (s->fmt_stereo) {
            i = resample_u16s((int16_t *) stream, free / 2, 44100,
                              (int16_t *) s->audio_buf, p / 2, len / 2,
                              AUDIO_BUF_LEN / 2, s->freq);
        } else {
            i = resample_u16m((int16_t *) stream, free / 2, 44100,
                              (int16_t *) s->audio_buf, p / 2, len / 2,
                              AUDIO_BUF_LEN / 2, s->freq);
        }
        i *= 2;
        s->audio_p += i;
        break;
    case AUDIO_FORMAT_U8:
        if (s->fmt_stereo) {
            i = resample_u8s((int16_t *) stream, free / 2, 44100,
                             s->audio_buf, p, len, AUDIO_BUF_LEN, s->freq);
        } else {
            i = resample_u8m((int16_t *) stream, free / 2, 44100,
                             s->audio_buf, p, len, AUDIO_BUF_LEN, s->freq);
        }
        s->audio_p += i;
        break;
    default:
        dolog("bad format %d\n", s->fmt);
        s->audio_p = s->audio_q;
    }

#if defined(RP2350_BUILD) || defined(BUILD_ESP32)
        // Buffer space available: re-assert DREQ if DMA is active
        if (s->dma_running) {
            int dma = s->use_hdma ? s->hdma : s->dma;
            IsaDma *isa_dma = s->use_hdma ? s->isa_hdma : s->isa_dma;
            i8257_dma_hold_DREQ(isa_dma, dma);
        }
#endif
}

#endif /* superseded byte FIFO */
#if 0
static int sb16_post_load (void *opaque, int version_id)
{
    SB16State *s = opaque;

    if (s->voice) {
//        AUD_close_out (&s->card, s->voice);
        s->voice = NULL;
    }

    if (s->dma_running) {
        if (s->freq) {
            set_audio(s, s->fmt, s->freq, 1 << s->fmt_stereo);
            s->voice = s;
        }

        control (s, 1);
        speaker (s, s->speaker);
    }
    return 0;
}

static const MemoryRegionPortio sb16_ioport_list[] = {
    {  4, 1, 1, .write = mixer_write_indexb },
    {  5, 1, 1, .read = mixer_read, .write = mixer_write_datab },
    {  6, 1, 1, .read = dsp_read, .write = dsp_write },
    { 10, 1, 1, .read = dsp_read },
    { 12, 1, 1, .write = dsp_write },
    { 12, 4, 1, .read = dsp_read },
    PORTIO_END_OF_LIST (),
};
#endif

#if defined(PICO_RP2350) && PICO_RP2350
SB16Timeline *__not_in_flash_func(sb16_frank_timeline)(SB16State *s)
{
    return s ? &s->timeline : NULL;
}
#endif

SB16State *sb16_new(
    int port, // 0x220
    int irq, // 5
    void *isa_dma,
    void *isa_hdma,
    void *pic,
    void (*set_irq)(void *pic, int irq, int level))
{
    SB16State *s = pcmalloc(sizeof(SB16State));
    memset(s, 0, sizeof(SB16State));

    s->ver = 0x0405;
    s->port = port;
    s->irq = irq;
    s->dma = 1;
    s->hdma = 5;
    s->cmd = -1;

    s->isa_hdma = isa_hdma;
    s->isa_dma = isa_dma;

    s->pic = pic;
    s->set_irq = set_irq;

    s->mixer_regs[0x80] = magic_of_irq (s->irq);
    s->mixer_regs[0x81] = (1 << s->dma) | (1 << s->hdma);
    s->mixer_regs[0x82] = 2 << 5;

    s->csp_regs[5] = 1;
    s->csp_regs[9] = 0xf8;

    reset_mixer (s);
//    s->aux_ts = timer_new_ns(QEMU_CLOCK_VIRTUAL, aux_timer, s);
//    if (!s->aux_ts) {
//        error_setg(errp, "warning: Could not create auxiliary timer");
//    }

    sb16_bind_dma(s);

    s->can_write = 1;

    return s;
}

void sb16_bind_dma(SB16State *s)
{
    if (!s)
        return;
    i8257_dma_register_channel(s->isa_hdma, s->hdma, SB_read_DMA, s);
    i8257_dma_register_channel(s->isa_dma, s->dma, SB_read_DMA, s);
}

/* Superseded mixer-side resampler. */
#if 0
static inline __attribute__((always_inline))
int sb16_pcm_at(const SB16State *s, unsigned int p)
{
    const unsigned int lo = s->audio_buf[p % AUDIO_BUF_LEN];
    switch (s->fmt) {
    case AUDIO_FORMAT_U8:
        return ((int)lo - 128) * 256;
    case AUDIO_FORMAT_S8:
        return (int8_t)lo * 256;
    case AUDIO_FORMAT_U16: {
        const unsigned int hi = s->audio_buf[(p + 1) % AUDIO_BUF_LEN];
        return (int)(lo | (hi << 8)) - 32768;
    }
    case AUDIO_FORMAT_S16: {
        const unsigned int hi = s->audio_buf[(p + 1) % AUDIO_BUF_LEN];
        return (int16_t)(lo | (hi << 8));
    }
    }
    return 0;
}

// Called by the mixer at SOUND_FREQUENCY.
#if AUDIO_TRACE
#define SB16_STATE(x) (*state = (x))
static inline __attribute__((always_inline)) void
sb16_getsample_impl(SB16State *s, int *r_v, int *l_v, unsigned *state)
#else
#define SB16_STATE(x) ((void)0)
void __not_in_flash_func(sb16_getsample)(SB16State *s, int* r_v, int* l_v)
#endif
{
    SB16_STATE(AT_SB_GAP);
    if (s->dma_paused) {
        // Hold the DAC level without consuming queued PCM or resampling phase.
        *l_v += s->audio_last_l;
        *r_v += s->audio_last_r;
        return;
    }

    const unsigned int p = s->audio_p;
    const unsigned int q = s->audio_q;
    const unsigned int len = q - p;
    if (!s->active_out && len == 0) {
        if (s->speaker && !s->silence_pending) {
            const int16_t sample = s->direct_dac_sample;
            *l_v += sample;
            *r_v += sample;
        }
        return;
    }

    const unsigned int sample_size =
        (s->fmt == AUDIO_FORMAT_U8 || s->fmt == AUDIO_FORMAT_S8) ? 1 : 2;
    const unsigned int frame_size = sample_size << s->fmt_stereo;
    const unsigned int frames = len / frame_size;
    const bool have_frame = len <= AUDIO_BUF_LEN && frames != 0 && s->freq > 0;

    if (s->audio_prime_pending && (int)(p - s->audio_prime_at) >= 0) {
        /* The previous block has played out (control()). */
        s->audio_prime_pending = false;
        s->audio_priming = true;
    }
    if (s->audio_priming) {
        unsigned int target = s->freq > 0 ?
            ((unsigned int)s->freq + SB16_PLAYOUT_RESERVE_HZ - 1u) /
                SB16_PLAYOUT_RESERVE_HZ : 1u;
        if (target > AUDIO_BUF_LEN / (2u * frame_size))
            target = AUDIO_BUF_LEN / (2u * frame_size);
        /* A short completed single-cycle block must drain even below target. */
        if (s->active_out && len <= AUDIO_BUF_LEN && frames < target) {
            SB16_STATE(AT_SB_PRIME);
            *l_v += s->audio_last_l;
            *r_v += s->audio_last_r;
            goto rearm_dma;
        }
        s->audio_priming = false;
    }

    if (len > AUDIO_BUF_LEN || (!s->active_out && frames == 0)) {
        // Drop an invalid queue or an incomplete frame at end of playback.
        s->audio_p = q;
        s->audio_phase = 0;
    } else if (frames == 0) {
        // Rebuild the playout reserve after a real underrun.
        SB16_STATE(AT_SB_UNDER);
        s->audio_phase = 0;
        s->audio_priming = true;
    } else if (have_frame) {
        SB16_STATE(AT_SB_PLAY);
        s->audio_last_l = sb16_pcm_at(s, p);
        s->audio_last_r = s->fmt_stereo ? sb16_pcm_at(s, p + sample_size)
                                       : s->audio_last_l;

        // Read the current frame before releasing it to the DMA producer.
        const uint32_t phase = s->audio_phase + (uint32_t)s->freq;
        unsigned int advance = phase / SOUND_FREQUENCY;
        s->audio_phase = phase % SOUND_FREQUENCY;
        if (advance > frames)
            advance = frames;
        s->audio_p = p + advance * frame_size;
    }

    // Keep the DAC level during an active DMA underrun.
    if (have_frame || s->active_out) {
        *l_v += s->audio_last_l;
        *r_v += s->audio_last_r;
    }

rearm_dma:
    if (s->dma_running) {
        int dma = s->use_hdma ? s->hdma : s->dma;
        IsaDma *isa_dma = s->use_hdma ? s->isa_hdma : s->isa_dma;
        i8257_dma_hold_DREQ(isa_dma, dma);
    }
}
#undef SB16_STATE

#if AUDIO_TRACE
void __not_in_flash_func(sb16_getsample)(SB16State *s, int* r_v, int* l_v)
{
    const unsigned queued = s->audio_q - s->audio_p;
    unsigned state = AT_SB_GAP;
    int l = 0, r = 0;
    sb16_getsample_impl(s, &r, &l, &state);
    audio_trace_sb(state, l, queued);
    *l_v += l;
    *r_v += r;
}
#endif

#endif /* superseded mixer-side resampler */
