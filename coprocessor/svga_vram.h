#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SVGA_VRAM_BYTES (512u * 1024u)
#define SVGA_VRAM_SRAM_BYTES (500u * 1024u)
#define SVGA_VRAM_TAIL_BYTES (SVGA_VRAM_BYTES - SVGA_VRAM_SRAM_BYTES)

/* Main SRAM is required. Pass NULL for an absent or failed PSRAM tail. */
void svga_vram_init(void *sram, void *tail);
bool svga_vram_has_tail(void);
/* Offsets are already translated physical VRAM offsets (not x86 addresses).
 * The VGA device handles its own planar/banked address wrapping separately. */
void svga_vram_read(uint32_t offset, void *dst, size_t len);
void svga_vram_write(uint32_t offset, const void *src, size_t len);
void svga_vram_fill(uint32_t offset, uint8_t value, size_t len);
uint8_t svga_vram_read8(uint32_t offset);
uint16_t svga_vram_read16(uint32_t offset);
uint32_t svga_vram_read32(uint32_t offset);
void svga_vram_write8(uint32_t offset, uint8_t value);
void svga_vram_write16(uint32_t offset, uint16_t value);
void svga_vram_write32(uint32_t offset, uint32_t value);
/* A direct DMA span is valid only if the entire request is backed by one
 * physical region. NULL means split the operation or discard/fill it. */
uint8_t *svga_vram_span(uint32_t offset, size_t len);
