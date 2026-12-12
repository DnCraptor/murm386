/* Host test of the same inline cache and colour conversion used by scanout. */
#include <assert.h>
#include <stdio.h>
#include "../../src/compat/frank/scanout.h"
volatile uint32_t frank_scanout_format=8;
const uint8_t *frank_scanout_tail;
uint32_t frank_scanout_reader, frank_scanout_next=FRANK_GFX_INDEXED_ROWS;
uint32_t frank_scanout_tags[FRANK_GFX_INDEXED_CACHE_ROWS];
static uint8_t vram[FRANK_GFX_INDEXED_SRAM], tail[80*640];
int main(void){
    for(unsigned y=0;y<80;++y)for(unsigned x=0;x<640;++x)tail[y*640+x]=(uint8_t)(y*17+x*3);
    frank_scanout_tail=tail;
    assert(frank_indexed_row(vram,399)==vram+399*640);
    assert(!frank_indexed_row(vram,400) && !frank_indexed_row(vram,480));
    for(unsigned frame=0;frame<3;++frame){
        frank_indexed_row_done(0);
        for(unsigned n=0;n<8;++n)frank_indexed_prefetch(vram);
        for(unsigned y=400;y<480;++y){
            const uint8_t *r=frank_indexed_row(vram,y);
            assert(r && r>=vram+400*640 && r+640<=vram+sizeof vram);
            assert(!memcmp(r,tail+(y-400)*640,640));
            frank_indexed_row_done(y);
            assert(!frank_indexed_row(vram,y));
            frank_indexed_prefetch(vram);
        }
    }
    /* RGB555 red low, blue high; VGA/PIO HDMI output red high. */
    for(unsigned c=0;c<32768;++c){
        unsigned r=c&31,g=(c>>5)&31,b=c>>10;
        assert(frank_rgb222(c)==((r>>3)<<4 | (g>>3)<<2 | (b>>3)));
        assert(frank_rgb332(c)==((r>>2)<<5 | (g>>2)<<2 | (b>>3)));
    }
    frank_scanout_tail=NULL;
    frank_indexed_prefetch(vram);assert(!frank_scanout_reader);
    puts("Frank SRAM scanline cache and colour conversion OK");
}
