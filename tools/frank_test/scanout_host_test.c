/* Host test of the actual scanout cache helpers, including IRQ preemption. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void *interruptible_copy(void *dst,const void *src,size_t n);
#define memcpy interruptible_copy
#include "../../src/compat/frank/scanout.h"
#undef memcpy
volatile uint32_t frank_scanout_format=8;
const uint8_t *frank_scanout_tail;
uint32_t frank_scanout_reader, frank_scanout_next=FRANK_GFX_INDEXED_ROWS;
uint32_t frank_scanout_tags[FRANK_GFX_INDEXED_CACHE_ROWS];
#define FIRST FRANK_GFX_INDEXED_ROWS
#define SLOTS FRANK_GFX_INDEXED_CACHE_ROWS
static uint8_t vram[FRANK_GFX_INDEXED_SRAM], tail[(480-FIRST)*640];
static unsigned copies, interrupt_y=480;
static void *interruptible_copy(void *dst,const void *src,size_t n){
    ++copies;
    assert(n==640 && frank_scanout_reader);
    memcpy(dst,src,n/2);
    if(interrupt_y<480){
        unsigned y=interrupt_y;interrupt_y=480;
        assert(!frank_indexed_row(vram,y));
        frank_indexed_row_done(y);
    }
    memcpy((uint8_t *)dst+n/2,(const uint8_t *)src+n/2,n-n/2);
    return dst;
}
static void prefetch(void){
    unsigned old=copies;
    frank_indexed_prefetch(vram);
    assert(copies-old<=FRANK_SCANOUT_COPY_BATCH && !frank_scanout_reader);
}
static void consume(unsigned y){
    const uint8_t *r=frank_indexed_row(vram,y);
    assert(r && r>=vram+FIRST*640 && r+640<=vram+sizeof vram);
    assert(!memcmp(r,tail+(y-FIRST)*640,640));
    frank_indexed_row_done(y);
    assert(!frank_indexed_row(vram,y));
}
static void reset(void){
    frank_scanout_next=FIRST;
    memset(frank_scanout_tags,0,sizeof frank_scanout_tags);
    frank_scanout_tail=tail;
}
int main(void){
    for(unsigned y=0;y<480-FIRST;++y)for(unsigned x=0;x<640;++x)tail[y*640+x]=(uint8_t)(y*17+x*3);
    reset();
    assert(FRANK_GFX_INDEXED_SRAM==408*640 && SLOTS==64);
    assert(frank_indexed_row(vram,FIRST-1)==vram+(FIRST-1)*640);
    assert(!frank_indexed_row(vram,FIRST) && !frank_indexed_row(vram,480));
    for(unsigned frame=0;frame<5;++frame){
        /* New published image every frame, so stale tags cannot pass. */
        for(unsigned y=0;y<480-FIRST;++y)tail[y*640]=(uint8_t)(frame+3*y);
        frank_indexed_row_done(0);
        for(unsigned n=0;n<SLOTS/FRANK_SCANOUT_COPY_BATCH;++n)prefetch();
        unsigned old=copies;prefetch();assert(copies==old);
        /* A core1 scheduling gap of half a ring, then burst refill. */
        for(unsigned y=FIRST;y<480;){
            unsigned end=y+32<480?y+32:480;
            while(y<end)consume(y++);
            for(unsigned n=0;n<4 && y<480;++n)prefetch();
        }
    }
    /* Missed copy interrupted in its middle: no partial row is visible,
       no late publication from the old frame can match the new epoch. */
    reset();
    frank_scanout_next=479u;interrupt_y=479u;
    prefetch();
    assert(frank_scanout_next==(FRANK_SCANOUT_EPOCH|FIRST));
    assert(!frank_indexed_row(vram,479));
    prefetch();assert(frank_indexed_row(vram,FIRST));
    /* OSD or an aborted frame: restart, invalidating prior generation. */
    consume(FIRST);frank_indexed_row_done(0);
    assert(!frank_indexed_row(vram,FIRST+1));
    prefetch();assert(frank_indexed_row(vram,FIRST));
    /* RGB555 red low, blue high; VGA/PIO HDMI output red high. */
    for(unsigned c=0;c<32768;++c){
        unsigned r=c&31,g=(c>>5)&31,b=c>>10;
        assert(frank_rgb222(c)==((r>>3)<<4 | (g>>3)<<2 | (b>>3)));
        assert(frank_rgb332(c)==((r>>2)<<5 | (g>>2)<<2 | (b>>3)));
    }
    frank_scanout_tail=NULL;
    unsigned old=copies;prefetch();assert(copies==old);
    puts("Frank scanline cache: batch, stalls, IRQ preemption and colour conversion OK");
}
