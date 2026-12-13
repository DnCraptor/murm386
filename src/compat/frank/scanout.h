#ifndef MURM386_FRANK_SCANOUT_H
#define MURM386_FRANK_SCANOUT_H
#include <pico.h>
#include "frank_gfx.h"
#include <string.h>
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
/* Private scanout format: 0=ordinary VGA, 8=640x480 indexed, 16=BGR555.
 * The DMA consumer and ordinary-thread prefetch producer share core 1. */
extern volatile uint32_t frank_scanout_format;
extern const uint8_t *frank_scanout_bands;
extern uint32_t frank_scanout_reader;
/* IRQ requests one band per half-frame. Bits 9..31 identify the request,
 * bit 8 selects the half and the producer appends a ready prefix length. */
extern uint32_t frank_scanout_next, frank_scanout_ready;
#define FRANK_SCANOUT_HALF 256u
#define FRANK_SCANOUT_EPOCH 512u
#define FRANK_SCANOUT_COPY_BATCH 8u
_Static_assert(FRANK_GFX_BAND_ROWS < FRANK_SCANOUT_HALF, "band length");
static inline __attribute__((always_inline)) unsigned frank_scanout_mode(void)
{
    return __atomic_load_n(&frank_scanout_format, __ATOMIC_ACQUIRE);
}
static inline __attribute__((always_inline)) const uint8_t *frank_indexed_row(const uint8_t *vram,unsigned y)
{
    if(y>=480u)return NULL;
    if(!frank_indexed_cached(y))return vram+y*640u;
    unsigned half=y>=FRANK_GFX_HALF_ROWS ? FRANK_SCANOUT_HALF : 0u;
    unsigned slot=y-FRANK_GFX_BAND_START-(half ? FRANK_GFX_HALF_ROWS : 0u);
    unsigned request=__atomic_load_n(&frank_scanout_next,__ATOMIC_RELAXED);
    unsigned count=__atomic_load_n(&frank_scanout_ready,__ATOMIC_ACQUIRE)-request;
    if((request&FRANK_SCANOUT_HALF)!=half || count>FRANK_GFX_BAND_ROWS || slot>=count)
        return NULL;
    return vram+(FRANK_GFX_BAND_START+slot)*640u;
}
static inline __attribute__((always_inline)) void frank_indexed_row_done(unsigned y)
{
    /* The first row of each half is resident. Start a fresh request even
     * after a skipped half-frame (OSD or a timing restart). */
    if(y==0u || y==FRANK_GFX_HALF_ROWS){
        unsigned last=__atomic_load_n(&frank_scanout_next,__ATOMIC_RELAXED);
        unsigned next=((last&~FRANK_SCANOUT_HALF)+FRANK_SCANOUT_EPOCH) |
                      (y ? FRANK_SCANOUT_HALF : 0u);
        __atomic_store_n(&frank_scanout_next,next,__ATOMIC_RELEASE);
    }
}
/* The two 72-row bands occupy the same addresses 240 lines apart. There
 * are 167 resident rows before the first deadline in each half. The old
 * ring could only start refilling once the last 136 lines were on screen. */
static inline void frank_indexed_prefetch(uint8_t *vram)
{
    __atomic_store_n(&frank_scanout_reader,1u,__ATOMIC_SEQ_CST);
    const uint8_t *bands=__atomic_load_n(&frank_scanout_bands,__ATOMIC_SEQ_CST);
    if(bands){
        unsigned request=__atomic_load_n(&frank_scanout_next,__ATOMIC_ACQUIRE);
        unsigned n=__atomic_load_n(&frank_scanout_ready,__ATOMIC_RELAXED)-request;
        if(n>FRANK_GFX_BAND_ROWS)n=0;
        if(request&FRANK_SCANOUT_HALF)bands+=FRANK_GFX_BAND_BYTES;
        for(unsigned i=0;i<FRANK_SCANOUT_COPY_BATCH && n<FRANK_GFX_BAND_ROWS;++i){
            if(__atomic_load_n(&frank_scanout_next,__ATOMIC_ACQUIRE)!=request)break;
            unsigned row=FRANK_GFX_BAND_START+n;
            memcpy(vram+row*640u,bands+n*640u,640u);
            /* An IRQ halfway through memcpy may already have requested
             * the other band. Only a matching request can use this row. */
            ++n;
            __atomic_store_n(&frank_scanout_ready,request+n,__ATOMIC_RELEASE);
        }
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
