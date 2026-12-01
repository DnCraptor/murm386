#ifndef SB16_DMA_ORDER_H
#define SB16_DMA_ORDER_H
#include <stdint.h>

/* Core0 only. Zero upper bound means no watched DMA source. */
extern uint32_t pc_sb16_dma_lo, pc_sb16_dma_hi;
void pc_sb16_sync_write(uint32_t addr, uint32_t len);

static inline void pc_sb16_prewrite(uint32_t addr, uint32_t len)
{
    if (addr < pc_sb16_dma_hi &&
        (addr >= pc_sb16_dma_lo || len > pc_sb16_dma_lo - addr))
        pc_sb16_sync_write(addr, len);
}

#endif
