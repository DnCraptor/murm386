/* Host test of the actual scanout ring helpers: contents, IRQ preemption in
 * the middle of a copy, and the slowest PSRAM they sustain.
 * cc -Wall -Wextra -Werror -DPICO_RP2350=1 -I<pico.h stub> scanout_host_test.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void *timed_copy(void *dst,const void *src,size_t n);
#define memcpy timed_copy
#include "../../src/compat/frank/scanout.h"
#undef memcpy
volatile uint32_t frank_scanout_format=8;
const uint8_t *frank_scanout_bands;
uint32_t frank_scanout_reader, frank_scanout_next, frank_scanout_ready;
uint32_t frank_scanout_tags[FRANK_GFX_RING_ROWS];

/* 640x480@60: 525 lines of 31.75 us, the first 480 are shown. Time runs only
 * inside a row copy (row_ns) or between two batches. */
#define LINE_NS 31746u
#define LINES 525u
static uint8_t vram[FRANK_GFX_INDEXED_SRAM], far[FRANK_GFX_FAR_BYTES];
static uint64_t now;
static unsigned line, shown, late, copies, row_ns, frame;
static bool osd;

static uint8_t pixel(unsigned y,unsigned x){return (uint8_t)(y*7u+x*3u+(y>>8));}
static void scan_line(void)
{
    if(line<480u && !osd){
        const uint8_t *r=frank_indexed_row(vram,line);
        unsigned y=line;
        assert(r);
        if(r[0]!=pixel(y,0)){ /* only ever the SRAM row above */
            assert(frank_indexed_far(y) && r==vram+frank_indexed_offset(y-1u));
            --y;++late;
        }
        for(unsigned x=0;x<640u;++x)assert(r[x]==pixel(y,x));
        frank_indexed_row_done(line);
        ++shown;
    }
    if(++line==LINES){line=0;++frame;}
}
static void run(uint64_t ns)
{
    for(uint64_t end=now+ns;now<end;){
        const uint64_t next=(now/LINE_NS+1u)*LINE_NS;
        if(next>end){now=end;break;}
        now=next;scan_line();
    }
}
static void *timed_copy(void *dst,const void *src,size_t n)
{
    assert(n==640u && frank_scanout_reader);
    ++copies;
    memcpy(dst,src,n/2);
    run(row_ns);
    memcpy((uint8_t *)dst+n/2,(const uint8_t *)src+n/2,n-n/2);
    return dst;
}
static void prefetch(void)
{
    const unsigned old=copies;
    frank_indexed_prefetch(vram);
    assert(copies-old<=FRANK_SCANOUT_COPY_BATCH && !frank_scanout_reader);
    run(2000u);
}
/* Late rows per 100 frames for a copy time per row. */
static unsigned measure(unsigned ns)
{
    row_ns=ns;
    for(unsigned end=frame+3u;frame<end;)prefetch();
    late=shown=0;
    for(unsigned end=frame+100u;frame<end;)prefetch();
    assert(shown>=99u*480u);
    return late;
}
int main(void)
{
    assert(FRANK_GFX_SRAM_ROWS==400u && FRANK_GFX_INDEXED_SRAM==409u*640u);
    for(unsigned y=0;y<480u;++y)for(unsigned x=0;x<640u;++x)
        (frank_indexed_far(y)?far:vram)[frank_indexed_offset(y)+x]=pixel(y,x);
    assert(!frank_indexed_row(vram,480u));
    frank_indexed_prefetch(vram);assert(!copies); /* no bands: nothing to do */
    frank_scanout_bands=far;
    static const unsigned good[]={20000u,67000u,120000u,160000u,197000u,205000u};
    for(unsigned i=0;i<sizeof good/sizeof *good;++i)assert(!measure(good[i]));
    /* Too slow: some rows are late, never wrong, and part of them still arrive. */
    const unsigned slow=measure(300000u);
    assert(slow && slow<100u*FRANK_GFX_BANDS*7u/10u);
    /* A stall of core 1 as long as the ring lasts, once per frame. */
    measure(67000u);late=0;
    for(unsigned end=frame+100u;frame<end;){
        const unsigned f=frame;
        while(frame==f && line<200u)prefetch();
        run(45u*LINE_NS);
        while(frame==f)prefetch();
    }
    assert(!late);
    /* The OSD stops the scanout anywhere and gives it back anywhere. */
    for(unsigned i=0;i<200u;++i){
        run((i*97u%LINES)*(uint64_t)LINE_NS);osd=true;
        prefetch();run((i*61u%(2u*LINES))*(uint64_t)LINE_NS);osd=false;
        for(unsigned end=frame+2u;frame<end;)prefetch();
        late=0;
        for(unsigned end=frame+2u;frame<end;)prefetch();
        assert(!late);
    }
    /* RGB555 red low, blue high; VGA/PIO HDMI output red high. */
    for(unsigned c=0;c<32768;++c){
        unsigned r=c&31,g=(c>>5)&31,b=c>>10;
        assert(frank_rgb222(c)==((r>>3)<<4 | (g>>3)<<2 | (b>>3)));
        assert(frank_rgb332(c)==((r>>2)<<5 | (g>>2)<<2 | (b>>3)));
    }
    printf("Frank scanout ring OK; at 300 us per row %u%% of the PSRAM rows are late\n",
           slow/FRANK_GFX_BANDS);
}
