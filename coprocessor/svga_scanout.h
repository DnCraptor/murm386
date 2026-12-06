#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "hstx_packet.h"

/* Cold-path configuration, published by the caller only while scanout is
 * blank. All active-line reads use bounded native SRAM/PSRAM addresses. */
bool svga_scanout_indexed(const uint8_t *sram, const uint8_t *tail,
                          unsigned width, unsigned height, unsigned stride,
                          uint32_t start);
bool svga_scanout_text(const uint8_t *sram, unsigned cols, unsigned rows,
                       unsigned char_height, unsigned stride_cells,
                       unsigned start_cell, unsigned font_a, unsigned font_b,
                       bool blink, int cursor_x, int cursor_y,
                       unsigned cursor_start, unsigned cursor_end, bool cursor);
/* Select one output format; caller supplies the effective (PEL/AC-mapped)
 * RGB palette. Six-bit DAC samples are expanded here, not in the IRQ. */
void svga_scanout_color(unsigned index, uint8_t r, uint8_t g, uint8_t b,
                        bool dac8, bool analog);
void svga_scanout_render(unsigned line, hstx_video_packet_t *packet,
                         bool analog, bool blink_phase);
