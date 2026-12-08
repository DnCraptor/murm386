#pragma once
#include "vga.h"
#include <stddef.h>

/* Stage 11.2: remote guest device with transitional local diagnostic mirror. */
/* Core 0 ordering boundary: request and wait for staged publication. */
void ext_host_vga_flush(void);
/* Native BIOS complete cursor update; false selects the normal port path. */
bool ext_host_vga_text_cursor(VGAState *s,uint16_t crtc,uint16_t pos);
uint32_t ext_host_vga_io_read(VGAState *s, uint32_t addr);
void ext_host_vga_io_write(VGAState *s, uint32_t addr, uint32_t value);
uint32_t ext_host_vbe_read(VGAState *s, uint32_t offset);
void ext_host_vbe_write(VGAState *s, uint32_t offset, uint32_t value);
uint8_t ext_host_vga_mem_read(VGAState *s, uint32_t addr);
void ext_host_vga_mem_write(VGAState *s, uint32_t addr, uint8_t value);
void ext_host_vga_mem_write16(VGAState *s, uint32_t addr, uint16_t value);
void ext_host_vga_mem_write32(VGAState *s, uint32_t addr, uint32_t value);
bool ext_host_vga_write_string(VGAState *s, uint32_t addr, uint8_t *buf, int len);
/* Explicit byte-semantics blocks, not chain4-only wide stores. False
 * means rejected before any transfer. Writes queue; reads drain the FIFO. */
bool ext_host_vga_read_bytes(VGAState *s, uint32_t addr, uint8_t *buf, size_t len);
bool ext_host_vga_write_bytes(VGAState *s, uint32_t addr, const uint8_t *buf, size_t len);
bool ext_host_vga_fill(VGAState *s, uint32_t addr, size_t len, uint8_t lo, uint8_t hi);
bool ext_host_vga_text_copy(VGAState *s, uint32_t dst, uint32_t src, size_t len);
void ext_host_vga_default_palette(VGAState *s, VGADefaultPalette palette);
/* Physical VRAM access, not aperture semantics. Core 0/thread only.
 * Writes copy into the ordered FIFO. Reads drain it. No local mirror update. */
bool ext_host_vram_read(uint32_t offset, void *buf, size_t len);
bool ext_host_vram_write(uint32_t offset, const void *buf, size_t len);
