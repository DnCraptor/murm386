#ifndef MURM386_FRANK_SCANOUT_H
#define MURM386_FRANK_SCANOUT_H
#include <pico.h>
#include "frank_gfx.h"
#include <string.h>
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
/* Private scanout format: 0=ordinary VGA, 8=640x480 indexed, 16=BGR555.
 * First 400 indexed rows and eight cached tail rows reside in SRAM.
 * The DMA consumer and ordinary-thread prefetch producer share core 1. */
extern volatile uint32_t frank_scanout_format;
extern const uint8_t *frank_scanout_tail;
extern uint32_t frank_scanout_reader;
extern uint32_t frank_scanout_next;
extern uint32_t frank_scanout_tags[FRANK_GFX_INDEXED_CACHE_ROWS];
static inline __attribute__((always_inline)) unsigned frank_scanout_mode(void)
{
    return __atomic_load_n(&frank_scanout_format, __ATOMIC_ACQUIRE);
}
static inline __attribute__((always_inline)) const uint8_t *frank_indexed_row(const uint8_t *vram,unsigned y)
{
    if(y>=480u)return NULL;
    if(y<FRANK_GFX_INDEXED_ROWS)return vram+y*640u;
    unsigned slot=(y-FRANK_GFX_INDEXED_ROWS)&(FRANK_GFX_INDEXED_CACHE_ROWS-1u);
    if(__atomic_load_n(&frank_scanout_tags[slot],__ATOMIC_ACQUIRE)!=y+1u)return NULL;
    return vram+(FRANK_GFX_INDEXED_ROWS+slot)*640u;
}
static inline __attribute__((always_inline)) void frank_indexed_row_done(unsigned y)
{
    if(y==0u) __atomic_store_n(&frank_scanout_next,FRANK_GFX_INDEXED_ROWS,__ATOMIC_RELEASE);
    if(y>=FRANK_GFX_INDEXED_ROWS && y<480u) {
        unsigned slot=(y-FRANK_GFX_INDEXED_ROWS)&(FRANK_GFX_INDEXED_CACHE_ROWS-1u);
        __atomic_store_n(&frank_scanout_tags[slot],0u,__ATOMIC_RELEASE);
        __atomic_store_n(&frank_scanout_next,y==479u?FRANK_GFX_INDEXED_ROWS:y+1u,__ATOMIC_RELEASE);
    }
}
/* Only the core1 thread calls this producer. The consumer sees a tag
 * after its SRAM copy is complete. */
static inline void frank_indexed_prefetch(uint8_t *vram)
{
    __atomic_store_n(&frank_scanout_reader,1u,__ATOMIC_SEQ_CST);
    const uint8_t *tail=__atomic_load_n(&frank_scanout_tail,__ATOMIC_SEQ_CST);
    if (tail) {
        unsigned first=__atomic_load_n(&frank_scanout_next,__ATOMIC_ACQUIRE);
        if (first>=FRANK_GFX_INDEXED_ROWS && first<480u) {
            for(unsigned y=first;y<480u && y<first+FRANK_GFX_INDEXED_CACHE_ROWS;++y) {
                unsigned slot=(y-FRANK_GFX_INDEXED_ROWS)&(FRANK_GFX_INDEXED_CACHE_ROWS-1u);
                if(__atomic_load_n(&frank_scanout_tags[slot],__ATOMIC_ACQUIRE)==y+1u)continue;
                __atomic_store_n(&frank_scanout_tags[slot],0u,__ATOMIC_RELEASE);
                memcpy(vram+(FRANK_GFX_INDEXED_ROWS+slot)*640u,
                       tail+(y-FRANK_GFX_INDEXED_ROWS)*640u,640u);
                __atomic_store_n(&frank_scanout_tags[slot],y+1u,__ATOMIC_RELEASE);
                break;
            }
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
