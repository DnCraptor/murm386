/* Test the actual firmware timeline helper, independent of the DSP and DMA. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../src/sb16_timeline_pcm.h"

#define N 441000u
static uint32_t time_at(uint32_t n)
{
    return (uint32_t)((uint64_t)n * 1000000u / SB16_TL_RATE);
}
static uint32_t value(uint32_t n)
{
    return (n * 257u + 0x1234u) ^ ((n * 197u + 0x2345u) << 16);
}
static uint32_t due(uint32_t start, uint32_t n, uint32_t rate)
{
    return start + (uint32_t)(((uint64_t)n * 1000000u + rate - 1u) / rate);
}
static uint32_t oracle[N];
static void run(uint32_t rate, uint32_t block, uint32_t period,
                uint32_t max_gap, uint32_t origin)
{
    SB16Timeline t = {0};
    sb16_tl_start(&t, origin);
    uint32_t start = 0, index = 1, total = 0, next = due(start,index,rate);
    uint32_t expected = 0, oi = 0, svc = 0, calls = 0, misses = 0, max = 0;
    uint32_t seed = 1;
    /* Independent oracle uses integer rational comparisons, not the
     * timeline's incremental output grid. */
    for (uint32_t k = 0; k < N; ++k) {
        const uint32_t now = time_at(k);
        while (svc <= now) {
            while (next <= svc) {
                while (oi < N && (uint64_t)oi * 1000000u < (uint64_t)next * SB16_TL_RATE)
                    oracle[oi++] = expected;
                expected = value(++total);
                sb16_tl_event(&t, origin + next, expected);
                if (index == block && period) { start += period; index = 1; }
                else ++index;
                next = due(start, index, rate);
            }
            sb16_tl_render_before(&t, origin + svc);
            const uint32_t fill = t.head - t.first;
            assert(fill <= SB16_TL_CAP);
            const int32_t ready = (int32_t)(t.head - t.read);
            if (ready > 0 && (uint32_t)ready > max) max = (uint32_t)ready;
            seed = seed * 1664525u + 1013904223u;
            svc += (++calls % 241u == 0) ? max_gap : 310u + seed % 491u;
        }
        uint32_t out;
        const bool ok = sb16_tl_pop(&t, &out);
        if (k < SB16_TL_DELAY) { assert(ok && out == 0); continue; }
        const uint32_t want = k - SB16_TL_DELAY;
        assert(t.read == want + 1u);
        if (ok) {
            /* In a service gap, the oracle may not have filled the tail
             * yet. Its current DAC level is valid through the next event. */
            assert(out == (want < oi ? oracle[want] : expected));
        } else ++misses;
    }
    printf("%u Hz, block %u, period %u, gap %u, wrap %s: max=%u missing=%u\n",
           rate,block,period,max_gap,origin ? "yes" : "no",max,misses);
    if (max_gap <= 12500) assert(misses == 0 && max <= SB16_TL_CAP);
    else assert(misses != 0);
}
static void overflow(void)
{
    SB16Timeline t = {0}; uint32_t out;
    sb16_tl_start(&t, 0);
    sb16_tl_event(&t,0,11);
    sb16_tl_render_before(&t,10000);
    sb16_tl_event(&t,10000,22);
    sb16_tl_render_before(&t,100000);
    for(unsigned i=0;i<SB16_TL_DELAY;i++) assert(sb16_tl_pop(&t,&out) && !out);
    assert(!sb16_tl_pop(&t,&out));
    while(t.read != t.first) assert(!sb16_tl_pop(&t,&out));
    assert(sb16_tl_pop(&t,&out) && out==22);
    /* Huge service gap: skip old output without iterating for seconds. */
    sb16_tl_render_before(&t,1000000000u);
    assert(t.head-t.first == SB16_TL_CAP);
    assert(t.next_us==1000000000u && t.frac==0);
}
static void formats(void)
{
    SB16Timeline t = {0}; SB16TimelinePCM p = {0};
    sb16_tl_start(&t, 0);
    sb16_tl_dma_byte(&t,&p,0xa0,0,false,1000,0,1000);
    assert(t.dac==0x20002000u);
    sb16_tl_dma_byte(&t,&p,0x10,1,true,2000,1000000,2000);
    assert(p.count==1 && t.dac==0x20002000u);
    sb16_tl_dma_byte(&t,&p,0xf0,1,true,2000,0,2000);
    assert(p.count==0 && t.dac==0xf0001000u);
    sb16_tl_dma_byte(&t,&p,0x34,3,true,3000,3000000,4000);
    sb16_tl_dma_byte(&t,&p,0x12,3,true,3000,2000000,4000);
    sb16_tl_dma_byte(&t,&p,0xdc,3,true,3000,1000000,4000);
    assert(t.dac==0xf0001000u && p.count==3);
    sb16_tl_dma_byte(&t,&p,0xfe,3,true,3000,0,4000);
    assert(t.dac==0xfedc1234u && !p.count);
    sb16_tl_dma_byte(&t,&p,0xff,2,false,4000,1000000,2000);
    sb16_tl_dma_byte(&t,&p,0xff,2,false,4000,0,2000);
    assert(t.dac==0x7fff7fffu);
    sb16_tl_render_before(&t,5000);
    assert(t.pcm[44]==0 && t.pcm[45]==0x20002000u);
    assert(t.pcm[89]==0xf0001000u && t.pcm[133]==0xfedc1234u);
    assert(t.pcm[177]==0x7fff7fffu);
}
int main(void)
{
    _Static_assert(sizeof(((SB16Timeline *)0)->pcm)==4096, "FIFO bytes");
    run(8065,513,71427,12500,0);
    run(8065,1025,137493,12500,UINT32_MAX-60000u);
    run(11025,512,46590,12500,0);
    run(44100,1024,0,12500,0);
    run(44100,1024,0,24000,0);
    overflow();
    formats();
    puts("SB16 fixed timeline: PASS");
}
