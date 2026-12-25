#ifndef MURM386_FRANK_SCANOUT_H
#define MURM386_FRANK_SCANOUT_H
#include <pico.h>
#include "frank_gfx.h"
#include <string.h>
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
/* Private scanout format: 0=ordinary VGA, 8=640x480 indexed, 16=BGR555.
 * The DMA consumer and ordinary-thread prefetch producer share core 1. */
extern volatile uint32_t frank_scanout_format;
extern const uint8_t *frank_scanout_bands; /* the PSRAM rows, one per band */
extern uint32_t frank_scanout_reader;
/* Low byte of next: PSRAM rows of this frame already shown; bits 8..31 count
 * frames. ready is the producer's own position in the same units. A ring slot
 * is valid only while its tag names the wanted frame and row. */
extern uint32_t frank_scanout_next, frank_scanout_ready;
extern uint32_t frank_scanout_tags[FRANK_GFX_RING_ROWS];
#define FRANK_SCANOUT_FRAME 256u
#define FRANK_SCANOUT_COPY_BATCH 8u
_Static_assert(FRANK_GFX_BANDS < FRANK_SCANOUT_FRAME, "row number");
static inline __attribute__((always_inline)) unsigned frank_scanout_mode(void)
{
    return __atomic_load_n(&frank_scanout_format, __ATOMIC_ACQUIRE);
}
static inline __attribute__((always_inline)) const uint8_t *frank_indexed_row(const uint8_t *vram,unsigned y)
{
    if(y>=480u)return NULL;
    if(frank_indexed_far(y)){
        const unsigned band=y/FRANK_GFX_BAND_ROWS, slot=band%FRANK_GFX_RING_ROWS;
        const unsigned next=__atomic_load_n(&frank_scanout_next,__ATOMIC_RELAXED);
        const unsigned tag=(next&~(FRANK_SCANOUT_FRAME-1u))+band+1u;
        if(__atomic_load_n(&frank_scanout_tags[slot],__ATOMIC_ACQUIRE)==tag)
            return vram+(FRANK_GFX_SRAM_ROWS+slot)*640u;
        --y; /* Late: repeat the SRAM row above rather than drop the line. */
    }
    return vram+frank_indexed_offset(y);
}
static inline __attribute__((always_inline)) void frank_indexed_row_done(unsigned y)
{
    if(y>=480u || !frank_indexed_far(y))return;
    const unsigned last=__atomic_load_n(&frank_scanout_next,__ATOMIC_RELAXED);
    unsigned shown=y/FRANK_GFX_BAND_ROWS+1u;
    unsigned frame=last&~(FRANK_SCANOUT_FRAME-1u);
    /* The scanout went back without finishing a frame (OSD, timing restart). */
    if(shown<=(last&(FRANK_SCANOUT_FRAME-1u)))frame+=FRANK_SCANOUT_FRAME;
    /* Use the vertical blank to fill the ring for the next frame. */
    if(shown==FRANK_GFX_BANDS){frame+=FRANK_SCANOUT_FRAME;shown=0u;}
    __atomic_store_n(&frank_scanout_next,frame|shown,__ATOMIC_RELEASE);
}
static inline void frank_indexed_prefetch(uint8_t *vram)
{
    __atomic_store_n(&frank_scanout_reader,1u,__ATOMIC_SEQ_CST);
    const uint8_t *bands=__atomic_load_n(&frank_scanout_bands,__ATOMIC_SEQ_CST);
    if(bands)for(unsigned i=0;i<FRANK_SCANOUT_COPY_BATCH;++i){
        const unsigned next=__atomic_load_n(&frank_scanout_next,__ATOMIC_ACQUIRE);
        const unsigned shown=next&(FRANK_SCANOUT_FRAME-1u), frame=next-shown;
        unsigned n=__atomic_load_n(&frank_scanout_ready,__ATOMIC_RELAXED)-frame;
        if(n>FRANK_GFX_BANDS)n=0u; /* position in an earlier frame */
        /* Behind: the row due next would most likely come too late again,
         * and so would every row after it. Give it up and get ahead. */
        if(shown && n<=shown)n=shown+1u;
        if(n>=FRANK_GFX_BANDS || n>=shown+FRANK_GFX_RING_ROWS)break;
        const unsigned slot=n%FRANK_GFX_RING_ROWS;
        __atomic_store_n(&frank_scanout_tags[slot],0u,__ATOMIC_RELEASE);
        memcpy(vram+(FRANK_GFX_SRAM_ROWS+slot)*640u,bands+n*640u,640u);
        __atomic_store_n(&frank_scanout_ready,frame+n+1u,__ATOMIC_RELAXED);
        __atomic_store_n(&frank_scanout_tags[slot],frame+n+1u,__ATOMIC_RELEASE);
    }
    __atomic_store_n(&frank_scanout_reader,0u,__ATOMIC_SEQ_CST);
}
static inline __attribute__((always_inline)) unsigned frank_rgb332(unsigned c)
{
    return ((c&0x1cu)<<3)|((c&0x380u)>>5)|((c&0x6000u)>>13);
}
static inline __attribute__((always_inline)) unsigned frank_rgb222(unsigned c)
{
    return ((c&0x18u)<<1)|((c&0x300u)>>6)|((c&0x6000u)>>13);
}
#endif
#endif
