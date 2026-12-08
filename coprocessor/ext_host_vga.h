#pragma once
#include "vga.h"

/* Stage 11.2: remote guest device with transitional local diagnostic mirror. */
uint32_t ext_host_vga_io_read(VGAState *s, uint32_t addr);
void ext_host_vga_io_write(VGAState *s, uint32_t addr, uint32_t value);
uint32_t ext_host_vbe_read(VGAState *s, uint32_t offset);
void ext_host_vbe_write(VGAState *s, uint32_t offset, uint32_t value);
uint8_t ext_host_vga_mem_read(VGAState *s, uint32_t addr);
void ext_host_vga_mem_write(VGAState *s, uint32_t addr, uint8_t value);
void ext_host_vga_mem_write16(VGAState *s, uint32_t addr, uint16_t value);
void ext_host_vga_mem_write32(VGAState *s, uint32_t addr, uint32_t value);
bool ext_host_vga_write_string(VGAState *s, uint32_t addr, uint8_t *buf, int len);
void ext_host_vga_default_palette(VGAState *s, VGADefaultPalette palette);
