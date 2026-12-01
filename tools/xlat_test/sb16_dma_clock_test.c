/* Historical tests for the superseded byte FIFO, not built by the runner.
 * The fixed timeline uses sb16_timeline_backend_test.c instead. */
/* Host regression for the real SB16 DMA request clock and DMA callback.
 * Guest memory, IRQ, DREQ and the microsecond clock are mocked. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/sb16.c"

static uint8_t guest[65536];
static uint32_t now_us, bytes_read, irq_edges, dreq;
static bool irq_level;

void *pcmalloc(long size) { return malloc((size_t)size); }
uint32_t get_uticks(void) { return now_us; }
void i8257_dma_hold_DREQ(IsaDma *d, int ch) { (void)d; dreq |= 1u << ch; }
void i8257_dma_release_DREQ(IsaDma *d, int ch) { (void)d; dreq &= ~(1u << ch); }
void i8257_dma_register_channel(IsaDma *d, int ch, IsaDmaTransferHandler fn, void *p)
{ (void)d; (void)ch; (void)fn; (void)p; }
int i8257_dma_read_memory(IsaDma *d, int ch, void *p, int pos, int len)
{
    (void)d;
    assert(pos >= 0 && len > 0 && (unsigned)(pos + len) <= sizeof guest);
    if (ch & 4) assert(!(pos & 1) && !(len & 1));
    memcpy(p, guest + pos, (size_t)len);
    bytes_read += (unsigned)len;
    return len;
}
int i8257_dma_write_memory(IsaDma *d, int ch, void *p, int pos, int len)
{ (void)d; (void)ch; (void)p; (void)pos; return len; }
static void mock_irq(void *p, int irq, int level)
{
    (void)p; assert(irq == 5);
    if (level && !irq_level) ++irq_edges;
    irq_level = level != 0;
}
static void setup(SB16State *s)
{
    memset(s, 0, sizeof *s);
    memset(guest, 0x60, sizeof guest);
    s->voice = s; s->dma = 1; s->hdma = 5; s->irq = 5;
    s->set_irq = mock_irq; s->freq = 11025; s->time_const = -1;
    now_us = bytes_read = irq_edges = dreq = 0; irq_level = false;
}
static void intro_start(SB16State *s)
{
    s->freq = -1; s->time_const = 132;
    dma_cmd8(s, 0, 513);
    assert(s->bytes_per_second == 8065 && s->dma_credit == 0);
}
static void intro_test(void)
{
    SB16State s; setup(&s);
    s.audio_p = s.audio_q = AUDIO_BUF_LEN - 2;
    const unsigned base = s.audio_p;
    intro_start(&s);
    assert(SB_read_DMA(&s, 1, 0, 513) == 0 && bytes_read == 0);
    now_us = 123;
    assert(SB_read_DMA(&s, 1, 0, 513) == 0 && bytes_read == 0);
    /* Guest finishes the first byte before the first logical request. */
    guest[0] = 0x80;
    now_us = 124;
    int pos = SB_read_DMA(&s, 1, 0, 513);
    assert(pos == 1 && bytes_read == 1);
    assert(SB_read_DMA(&s, 1, pos, 513) == pos && bytes_read == 1);
    memset(guest, 0x90, 513);
    now_us = 400;
    pos = SB_read_DMA(&s, 1, pos, 513);
    assert(pos == 3 && s.dma_credit == 226000u);
    /* Irregular servicing is equivalent to the cumulative DSP clock. */
    while (now_us < 63608u) {
        uint32_t step = 17u + (now_us % 977u);
        if (step > 63608u - now_us) step = 63608u - now_us;
        now_us += step;
        pos = SB_read_DMA(&s, 1, pos, 513);
        assert(bytes_read == (uint32_t)((uint64_t)now_us * 8065 / 1000000u));
        assert(!irq_edges && s.dma_running);
    }
    assert(bytes_read == 512);
    ++now_us;
    pos = SB_read_DMA(&s, 1, pos, 513);
    /* Preserve the existing controller's modulo position convention. */
    assert(pos == 0 && bytes_read == 513 && irq_edges == 1 && !s.dma_running);
    assert(s.audio_q - base == 513 && s.audio_buf[base % AUDIO_BUF_LEN] == 0x80);
    for (unsigned i = 1; i < 513; ++i)
        assert(s.audio_buf[(base + i) % AUDIO_BUF_LEN] == 0x90);
    assert(SB_read_DMA(&s, 1, 0, 513) == 0 && bytes_read == 513);
    assert(sb16_ack_irq(&s, SB16_IRQ_8BIT));
    now_us += 7000;
    intro_start(&s);
    assert(s.audio_q - s.audio_p == 513 && s.dma_credit == 0);
    assert(SB_read_DMA(&s, 1, 0, 513) == 0);
    puts("INTRO: first request 124 us; 513 bytes and IRQ at 63609 us; no early reads: OK");
}
static void pause_wrap_test(void)
{
    SB16State s; setup(&s);
    now_us = UINT32_MAX - 199u;
    intro_start(&s);
    now_us += 400u; /* wrapping time_us_32 */
    int pos = SB_read_DMA(&s, 1, 0, 513);
    assert(pos == 3 && s.dma_credit == 226000u);
    now_us += 100u;
    s.dma_paused = true; control(&s, 0);
    assert(s.dma_credit == 1032500u);
    now_us += 3000000u;
    assert(SB_read_DMA(&s, 1, pos, 513) == pos && bytes_read == 3);
    continue_dma8(&s); s.dma_paused = false;
    pos = SB_read_DMA(&s, 1, pos, 513);
    assert(pos == 4 && s.dma_credit == 32500u);
    now_us += 119u;
    assert(SB_read_DMA(&s, 1, pos, 513) == pos);
    ++now_us;
    assert(SB_read_DMA(&s, 1, pos, 513) == 5);
    /* A stop keeps the due requests; a later block beyond the restart
     * carry (4 ms) is a new transfer and starts at zero. */
    control(&s, 0);
    assert(!s.dma_running);
    now_us += SB16_RESTART_CARRY_US + 1u;
    const uint32_t before = bytes_read;
    intro_start(&s);
    assert(SB_read_DMA(&s, 1, 0, 513) == 0 && bytes_read == before);
    puts("pause/resume, new transfer and 32-bit timer wrap: OK");
}
static void fifo_test(void)
{
    SB16State s; setup(&s);
    s.dma8_block_size = 8192;
    dma_cmd8(&s, DMA8_AUTO, -1);
    s.audio_q = AUDIO_BUF_LEN - 1;
    now_us = 1000;
    int pos = SB_read_DMA(&s, 1, 0, 8192);
    assert(pos == 1 && bytes_read == 1 && s.audio_q == AUDIO_BUF_LEN);
    assert(SB_read_DMA(&s, 1, pos, 8192) == pos && bytes_read == 1);
    s.audio_p += 8;
    pos = SB_read_DMA(&s, 1, pos, 8192);
    assert(pos == 9 && bytes_read == 9 && s.dma_credit == 2025000u);
    /* Very long service gap: saturation, no multiplication overflow and
     * no guest memory read beyond the actual free space in the ring. */
    now_us += 0x7fffffffu;
    assert(SB_read_DMA(&s, 1, pos, 8192) == pos);
    assert(s.dma_credit == AUDIO_BUF_LEN * SB16_DMA_CREDIT_SCALE);
    s.audio_p = s.audio_q;
    assert(SB_read_DMA(&s, 1, pos, 8192) == pos + AUDIO_BUF_LEN);
    assert(s.dma_credit == 0 && s.audio_q - s.audio_p == AUDIO_BUF_LEN);
    puts("FIFO full, partial transfer, retained credit and saturation: OK");
}
static void mode_test(void)
{
    for (unsigned mode = 0; mode < 6; ++mode) {
        SB16State s; setup(&s);
        int ch = 1, unit = 1;
        if (mode == 0) { s.dma8_block_size = 512; dma_cmd8(&s, DMA8_AUTO, -1); }
        else if (mode == 1) { s.mixer_regs[0x0e] = 2; dma_cmd8(&s, 0, 256); }
        else if (mode == 2) dma_cmd(&s, 0xc6, 0, 511);
        else if (mode == 3) dma_cmd(&s, 0xc0, 0, 511);
        else {
            ch = 5; unit = 2;
            dma_cmd(&s, mode == 4 ? 0xb6 : 0xb0, 0x30,
                    mode == 4 ? 255 : 127);
        }
        assert(s.block_size == 512);
        const unsigned rate = s.bytes_per_second;
        bool autoinit = s.dma_auto;
        unsigned pos = 0;
        assert(SB_read_DMA(&s, ch, 0, 512) == 0 && bytes_read == 0);
        uint32_t due = (512u * 1000000u + rate - 1u) / rate;
        for (now_us = 1; now_us < due; ++now_us) {
            pos = (unsigned)SB_read_DMA(&s, ch, (int)pos, 512);
            assert(bytes_read == ((uint64_t)now_us * rate / 1000000u / unit) * unit);
            assert(!irq_edges && s.dma_running);
        }
        pos = (unsigned)SB_read_DMA(&s, ch, (int)pos, 512);
        assert(pos == 0 && bytes_read == 512 && irq_edges == 1);
        assert(s.dma_running == autoinit);
        assert(sb16_ack_irq(&s, ch == 5 ? SB16_IRQ_16BIT : SB16_IRQ_8BIT));
        if (autoinit) {
            s.audio_p = s.audio_q;
            /* Preserve the fractional request credit over auto-init wrap. */
            now_us = (1024u * 1000000u + rate - 1u) / rate;
            pos = (unsigned)SB_read_DMA(&s, ch, 0, 512);
            assert(pos == 0 && bytes_read == 1024 && irq_edges == 2);
        }
    }
    puts("legacy mono/stereo, C0/C6 and B0/B6, word alignment and auto-init: OK");
}
static void audio_test(void)
{
    SB16State s; setup(&s);
    memset(guest, 0x90, 513);
    intro_start(&s);
    int pos = 0;
    unsigned consumed = 0, started = 0;
    for (unsigned tick = 1; tick <= 3900; ++tick) { /* 63.6 ms + reserve */
        now_us = (uint32_t)((uint64_t)tick * 1000000u / SOUND_FREQUENCY);
        if (tick % 18 == 0 && s.dma_running)
            pos = SB_read_DMA(&s, 1, pos, 513);
        unsigned before = s.audio_p;
        int l = 0, r = 0;
        sb16_getsample(&s, &r, &l);
        assert(l == r);
        if (l) started = 1;
        if (started && (s.active_out || s.audio_p != before)) assert(l == 0x1000);
        consumed += s.audio_p - before;
    }
    assert(bytes_read == 513 && consumed == 513 && irq_edges == 1);
    puts("existing 44.1-kHz mixer: all 513 constant PCM bytes drained: OK");
}
/* Use non-constant PCM so holding a sample cannot hide an underrun. */
static void playout_jitter_test(void)
{
    static const unsigned int gaps[] = {400, 1000, 2500, 300, 1400, 400};
    for (unsigned int m = 0; m < 3; ++m) {
        SB16State s; setup(&s);
        const unsigned rate = m == 0 ? 8065 : m == 1 ? 22050 : 44100;
        s.freq = rate;
        const int ch = m == 2 ? 5 : 1;
        const unsigned frame = m == 2 ? 4 : m == 1 ? 2 : 1;
        for (unsigned i = 0; i < sizeof guest; ++i)
            guest[i] = (uint8_t)(i * 17u + 19u);
        if (m == 2) dma_cmd(&s, 0xb6, 0x30, 2047);
        else dma_cmd(&s, 0xc6, m == 1 ? 0x20 : 0, 4095);
        int pos = 0;
        unsigned next = gaps[0], g = 1, started = 0, consumed = 0;
        for (unsigned tick = 1; tick <= SOUND_FREQUENCY; ++tick) {
            now_us = (uint32_t)((uint64_t)tick * 1000000u / SOUND_FREQUENCY);
            if (now_us >= next) {
                pos = SB_read_DMA(&s, ch, pos, 4096);
                next += gaps[g++ % (sizeof gaps / sizeof gaps[0])];
                if (irq_level) sb16_ack_irq(&s, ch == 5 ? SB16_IRQ_16BIT : SB16_IRQ_8BIT);
            }
            const unsigned p = s.audio_p;
            if (started) assert(s.audio_q - p >= frame && !s.audio_priming);
            int l = 0, r = 0;
            sb16_getsample(&s, &r, &l);
            if (!s.audio_priming) {
                const unsigned offset = p % 4096;
                int expected_l = m == 2 ? (int16_t)(guest[offset] | guest[offset+1] << 8)
                                         : ((int)guest[offset] - 128) * 256;
                int expected_r = m == 2 ? (int16_t)(guest[offset+2] | guest[offset+3] << 8)
                                         : m == 1 ? ((int)guest[offset+1] - 128) * 256 : expected_l;
                assert(l == expected_l && r == expected_r);
                started = 1;
            }
            consumed += (s.audio_p - p) / frame;
            assert(bytes_read <= (uint64_t)now_us * s.bytes_per_second / 1000000u);
        }
        /* One second minus the playout reserve (host latency only). */
        assert(started && consumed <= rate &&
               consumed >= rate - rate / SB16_PLAYOUT_RESERVE_HZ - rate / 100u);
        printf("playout jitter %u Hz, frame=%u: no underrun, %u frames consumed\n",rate,frame,consumed);
    }
}
static void short_and_restart_test(void)
{
    SB16State s; setup(&s); s.freq = 44100;
    memset(guest, 0x90, sizeof guest);
    dma_cmd8(&s, 0, 8); /* short single shot: less than reserve */
    now_us = 200;
    assert(SB_read_DMA(&s, 1, 0, 8) == 0 && !s.dma_running);
    assert(s.audio_q - s.audio_p == 8);
    for (int i = 0; i < 8; ++i) { int l=0,r=0; sb16_getsample(&s,&r,&l); assert(l==0x1000); }
    assert(s.audio_p == s.audio_q);
    dma_cmd8(&s, 0, 8);
    now_us += 200;
    assert(SB_read_DMA(&s, 1, 0, 8) == 0 && !s.dma_running);
    unsigned old_p = s.audio_p, old_q = s.audio_q;
    dma_cmd8(&s, 0, 8); /* IRQ-driven restart before the old block drained */
    assert(s.audio_p == old_p && s.audio_q == old_q);
    now_us += 200;
    assert(SB_read_DMA(&s, 1, 0, 8) == 0 && !s.dma_running);
    for (int i = 0; i < 16; ++i) { int l=0,r=0; sb16_getsample(&s,&r,&l); assert(l==0x1000); }
    assert(s.audio_p == s.audio_q);
    puts("short single-cycle blocks and same-format restart: OK");
}

/* Repeated same-format auto-init commands at IRQ boundaries must not
 * discard the fraction/whole-byte credit past the completed DSP block.
 * Exercise 60 seconds: short tests miss the cumulative FIFO depletion. */
static void auto_reissue_clock_test(void)
{
    static const unsigned rates[] = {11025, 22050, 44100};
    static const unsigned blocks[] = {2048, 4096, 4096};
    for (unsigned m = 0; m < 3; ++m) {
        SB16State s; setup(&s);
        s.freq = rates[m];
        const unsigned block = blocks[m];
        dma_cmd(&s, 0xc6, 0, block - 1);
        memset(guest, 0x90, sizeof guest);
        unsigned pos = 0, next = 400, restarts = 0;
        bool started = false;
        for (unsigned tick = 1; tick <= 60u * SOUND_FREQUENCY; ++tick) {
            now_us = (uint32_t)((uint64_t)tick * 1000000u / SOUND_FREQUENCY);
            if (now_us >= next) {
                pos = SB_read_DMA(&s, 1, pos, block);
                next += 400;
                if (irq_level) {
                    sb16_ack_irq(&s, SB16_IRQ_8BIT);
                    const uint32_t credit = s.dma_credit;
                    const uint32_t clock = s.dma_clock_us;
                    dma_cmd(&s, 0xc6, 0, block - 1);
                    assert(s.dma_credit == credit && s.dma_clock_us == clock);
                    ++restarts;
                }
            }
            if (started) assert(s.audio_q != s.audio_p && !s.audio_priming);
            int l = 0, r = 0;
            sb16_getsample(&s, &r, &l);
            if (!s.audio_priming) { started = true; assert(l == 0x1000 && r == l); }
            assert(bytes_read <= (uint64_t)now_us * rates[m] / 1000000u);
        }
        assert(started && restarts > 300);
        /* A block boundary can leave due credit for the next poll. */
        assert((uint64_t)bytes_read * 1000000u + s.dma_credit ==
               (uint64_t)s.dma_clock_us * rates[m]);
        printf("auto-init reissue %u Hz: %u restarts, 60 s, no underrun\n",
               rates[m], restarts);
        /* Replacing the running stream mid-block with the same format
         * keeps the queued (already fetched) audio and the request clock. */
        now_us += 300;
        SB_read_DMA(&s, 1, (int)pos, block);
        now_us += 50;
        const unsigned queued = s.audio_q - s.audio_p;
        const uint32_t clock = s.dma_clock_us, credit = s.dma_credit;
        dma_cmd(&s, 0xc0, 0, 511);
        assert(s.audio_q - s.audio_p == queued && s.dma_clock_us == clock &&
               s.dma_credit == credit && !s.audio_priming);
        /* After the stream ends and drains, a new single-cycle stream
         * starts with zero requests. */
        control(&s, 0);
        s.audio_p = s.audio_q;
        now_us += SB16_RESTART_CARRY_US + 1u;
        dma_cmd(&s, 0xc0, 0, 511);
        assert(s.dma_credit == 0 && s.dma_clock_us == now_us && s.audio_priming);
        unsigned before = bytes_read;
        assert(SB_read_DMA(&s, 1, 0, 512) == 0 && bytes_read == before);
    }
}

/* A command byte is not a new sampling rate. The old stream must
 * keep draining while the guest supplies the rate parameter bytes. */
static void pending_rate_command_test(void)
{
    static const unsigned cmds[] = {0x40, 0x41, 0x42};
    for (unsigned mode = 0; mode < 2; ++mode) {
        for (unsigned i = 0; i < sizeof cmds / sizeof cmds[0]; ++i) {
            SB16State s; setup(&s);
            s.freq = 22050;
            if (mode == 0) dma_cmd(&s, 0xc6, 0, 4095);
            else dma_cmd8(&s, 0, 128);
            memset(guest, 0x90, sizeof guest);
            now_us = 20000; /* past the playout reserve */
            SB_read_DMA(&s, 1, 0, mode == 0 ? 4096 : 128);
            int l = 0, r = 0;
            sb16_getsample(&s, &r, &l);
            assert(!s.audio_priming && l == 0x1000 && r == l);
            const unsigned p = s.audio_p;
            const uint32_t phase = s.audio_phase;
            const uint32_t credit = s.dma_credit;
            command(&s, cmds[i]);
            assert(s.needed_bytes == (cmds[i] == 0x40 ? 1 : 2));
            for (unsigned t = 0; t < 44; ++t) {
                l = r = 0;
                sb16_getsample(&s, &r, &l);
                assert(l == 0x1000 && r == l);
            }
            assert(s.freq == 22050 && s.audio_p - p == 22);
            assert(s.audio_phase == phase && s.dma_credit == credit);
        }
    }
    puts("pending rate commands: active and completed DMA tails drain: OK");
}

/* SBCLICK4 mode 7: single-cycle 14h blocks, each restarted from the
 * guest IRQ handler after a real latency (measured on hardware: average
 * 154 us, maximum 632 us). The DSP is idle between blocks, but the host
 * playout must not lose that time block after block: 60 seconds without
 * an underrun, and the long-run fetch rate is the DSP rate. */
static void single_cycle_irq_restart_test(void)
{
    static const unsigned latency[] = {120, 154, 90, 632, 140, 210, 154, 60};
    SB16State s; setup(&s);
    memset(guest, 0x90, sizeof guest);
    s.freq = -1; s.time_const = 165;
    dma_cmd8(&s, 0, 512);
    const unsigned rate = (unsigned)s.bytes_per_second;
    unsigned pos = 0, next = 400, restarts = 0, l_i = 0;
    uint32_t restart_at = 0;
    bool pending = false, started = false;
    for (unsigned tick = 1; tick <= 60u * SOUND_FREQUENCY; ++tick) {
        now_us = (uint32_t)((uint64_t)tick * 1000000u / SOUND_FREQUENCY);
        if (pending && now_us >= restart_at) {
            sb16_ack_irq(&s, SB16_IRQ_8BIT);
            dma_cmd8(&s, 0, 512);
            pending = false; pos = 0; ++restarts;
        }
        if (now_us >= next) {
            next += 400;
            if (s.dma_running) {
                pos = (unsigned)SB_read_DMA(&s, 1, (int)pos, 512);
                if (irq_level && !pending) {
                    pending = true;
                    restart_at = now_us + latency[l_i++ % (sizeof latency / sizeof latency[0])];
                }
            }
        }
        if (started) assert(s.audio_q != s.audio_p && !s.audio_priming);
        int l = 0, r = 0;
        sb16_getsample(&s, &r, &l);
        if (!s.audio_priming) { started = true; assert(l == 0x1000 && r == l); }
    }
    assert(started && restarts > 1200);
    /* Never ahead of the DSP clock; at most one block plus one poll behind. */
    assert((uint64_t)bytes_read * 1000000u <= (uint64_t)now_us * rate);
    assert((uint64_t)(bytes_read + 512u + rate / 2500u) * 1000000u >=
           (uint64_t)now_us * rate);
    printf("single-cycle IRQ restart %u Hz: %u restarts, 60 s, no underrun\n",
           rate, restarts);
}

/* UFO GEOSCAPE: no SB IRQ. An 80-Hz timer mixes 1024 bytes into the one
 * DMA buffer every 11 ticks and restarts 14h for 1025 bytes (tc 132,
 * 8065 Hz: 127.1 ms of 137.5). Late ticks lengthen the gap; an early
 * tick replaces a block before its end. Every fetched byte must be
 * played (nothing discarded); with nothing queued the output level does
 * not jump (the game's last byte, 0x80, equals the gap level). */
static void timer_restart_test(void)
{
    static const int jitter[] = {0, 0, -12000, 0, 3000, 0, 0, -11000, 0, 0, 25000, 0};
    SB16State s; setup(&s);
    s.speaker = 1;
    for (unsigned i = 0; i < 1025; ++i)
        guest[i] = (uint8_t)(i == 1024 ? 0x80 : 0x40 + (i * 7u) % 0x80u);
    unsigned pos = 0, restarts = 0, played = 0;
    uint32_t next = 0;
    int last = 0;
    unsigned prev_p = 0;
    bool seen = false;
    for (unsigned tick = 0; tick <= 30u * SOUND_FREQUENCY; ++tick) {
        now_us = (uint32_t)((uint64_t)tick * 1000000u / SOUND_FREQUENCY);
        if (now_us >= next && tick < 29u * SOUND_FREQUENCY) {
            (void)sb16_ack_irq(&s, SB16_IRQ_8BIT);
            s.time_const = 132;
            dma_cmd8(&s, 0, 1025);
            pos = 0; ++restarts;
            next += 137500u + (uint32_t)jitter[restarts % (sizeof jitter / sizeof jitter[0])];
        }
        if (s.dma_running && tick % 18u == 0)
            pos = (unsigned)SB_read_DMA(&s, 1, (int)pos, 1025);
        const unsigned p0 = s.audio_p;
        int l = 0, r = 0;
        sb16_getsample(&s, &r, &l);
        played += s.audio_p - p0;
        /* Nothing queued (gap or playout reserve): the level is held. */
        if (seen && p0 == s.audio_q && p0 == prev_p) assert(l == last);
        if (s.audio_p != p0) seen = true;
        last = l; prev_p = p0;
    }
    assert(restarts > 200 && s.audio_p == s.audio_q && played == bytes_read);
    printf("timer-restarted single-cycle (GEOSCAPE): %u restarts, %u bytes, none dropped: OK\n",
           restarts, (unsigned)bytes_read);
}

/* AUDIO_TRACE on hardware (UFO INTRO/GEOSCAPE): device service on core0
 * normally every 0.4-0.8 ms, but up to ~10.8 ms (sb svc_max_us) about
 * ten times a second. Every such gap longer than the playout reserve
 * was an underrun: the output held a sample, then the stream resumed
 * late, i.e. a click. With the reserve, no underrun inside a block:
 * also after a timer restart beyond the carry window, where only the
 * previous block's tail is queued (the reserve is rebuilt at the block
 * boundary, where the DSP was idle too). */
static bool sb_underrun(const SB16State *s)
{
    return s->active_out && !s->audio_priming && s->audio_q == s->audio_p &&
           !s->audio_prime_pending;
}
static unsigned service_gap_run(bool timer)
{
    SB16State s; setup(&s);
    s.speaker = 1;
    for (unsigned i = 0; i < sizeof guest; ++i)
        guest[i] = (uint8_t)(timer && i == 1024 ? 0x80 : 0x40 + (i * 7u) % 0x80u);
    const unsigned block = timer ? 1025u : 2048u;
    if (!timer) { s.freq = 22050; dma_cmd(&s, 0xc6, 0, (int)block - 1); }
    unsigned pos = 0, underruns = 0, restarts = 0, played = 0;
    uint32_t next_restart = 0, next_svc = 0, next_stall = 50000u;
    for (unsigned tick = 0; tick <= 20u * SOUND_FREQUENCY; ++tick) {
        now_us = (uint32_t)((uint64_t)tick * 1000000u / SOUND_FREQUENCY);
        if (timer && now_us >= next_restart) {
            (void)sb16_ack_irq(&s, SB16_IRQ_8BIT);
            s.time_const = 132;
            dma_cmd8(&s, 0, (int)block);
            pos = 0; ++restarts;
            next_restart += 137500u;
        }
        if (now_us >= next_svc) {
            if (s.dma_running) {
                pos = (unsigned)SB_read_DMA(&s, 1, (int)pos, (int)block);
                if (!timer && irq_level) {
                    sb16_ack_irq(&s, SB16_IRQ_8BIT);
                    ++restarts;
                }
            }
            next_svc = now_us + 400u;
            if (now_us >= next_stall) {
                next_svc = now_us + 10800u;
                next_stall = now_us + 97000u;
            }
        }
        underruns += sb_underrun(&s);
        const unsigned p0 = s.audio_p;
        int l = 0, r = 0;
        sb16_getsample(&s, &r, &l);
        played += s.audio_p - p0;
    }
    assert(restarts > 100 && played <= bytes_read);
    return underruns;
}
static void service_gap_test(void)
{
    assert(service_gap_run(false) == 0);
    puts("auto-init 22050 Hz, 10.8-ms service gaps: no underrun: OK");
    assert(service_gap_run(true) == 0);
    puts("timer-restarted single-cycle (GEOSCAPE), 10.8-ms service gaps: no underrun: OK");
}

int main(void)
{
    pending_rate_command_test();
    intro_test(); pause_wrap_test(); fifo_test(); mode_test(); audio_test();
    playout_jitter_test(); short_and_restart_test();
    auto_reissue_clock_test();
    single_cycle_irq_restart_test();
    timer_restart_test();
    service_gap_test();
    puts("SB16 DMA request clock: PASS");
    return 0;
}
