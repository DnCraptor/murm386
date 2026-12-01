/* Host regression for the AdLib render queue (src/adlib.c): the timer
 * renders at most ADLIB_RENDER_TILE samples per tick (a long render in
 * the timer IRQ delays the 44.1-kHz mixer IRQ on the same core0), the
 * 44.1-kHz consumer gets every rendered sample once, in order, with no
 * underrun after the queue first fills. OPL is mocked: sample n is
 * 1 + n mod 4096, never 0 (an underrun outputs 0). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "pico.h"
#include "pico/time.h"
#include "adlib.h"
#include "pc.h"
#include "emu8950/emu8950.h"

static PC pc_obj = { 1 };
PC *pc = &pc_obj;
static repeating_timer_t *timer;
static int64_t timer_us;
static uint32_t max_tile;

bool add_repeating_timer_us(int64_t us, repeating_timer_callback_t cb, void *p,
                            repeating_timer_t *t)
{
    t->delay_us = us; t->user_data = p; t->cb = cb;
    timer = t; timer_us = us;
    return true;
}
OPL *OPL_new(uint32_t clk, uint32_t rate)
{ (void)clk; (void)rate; return calloc(1, sizeof(OPL)); }
void OPL_reset(OPL *opl) { opl->next = 0; }
void OPL_writeReg(OPL *opl, uint32_t reg, uint8_t val) { (void)opl; (void)reg; (void)val; }
void OPL_calc_buffer_linear(OPL *opl, int32_t *buffer, uint32_t n)
{
    if (n > max_tile) max_tile = n;
    for (uint32_t i = 0; i < n; ++i)
        buffer[i] = 1 + (opl->next++ & 0xfff);
}

int main(void)
{
    AdlibState *s = adlib_new();
    assert(s && timer && timer_us > 0 && timer_us <= 250);
    adlib_write(s, 0x388, 0x20);
    adlib_write(s, 0x389, 0x01);  /* start the OPL: first command */
    /* Ticks end-to-start: period plus a slow 90-us render. */
    const uint32_t tick_us = (uint32_t)timer_us + 90u;
    uint32_t next_tick = 0, expect = 0, underruns = 0;
    bool started = false;
    for (uint32_t n = 0; n < 10u * 44100u; ++n) {
        const uint32_t now = (uint32_t)((uint64_t)n * 1000000u / 44100u);
        while (next_tick <= now) {
            timer->cb(timer);
            next_tick += tick_us;
        }
        const int16_t v = adlib_getsample(s);
        if (!started) {
            if (v == 0) { assert(n < 44100u / 100u); continue; } /* filling */
            started = true;
        }
        if (v != (int16_t)((1 + (expect & 0xfff)) * 4)) ++underruns;
        else ++expect;
    }
    assert(max_tile <= 16 && underruns == 0 && expect > 10u * 44100u - 400u);
    printf("AdLib tiled render: tile<=%u, period %lld us + 90 us render, "
           "%u samples in order, no underrun: OK\n",
           max_tile, (long long)timer_us, expect);
    return 0;
}
