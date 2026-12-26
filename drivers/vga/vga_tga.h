#ifndef VGA_TGA_H
#define VGA_TGA_H

/*
 * Scanlines of the Tandy adapter, for the VGA, PIO HDMI and HSTX renderers.
 *
 * All of its modes are 640 dots wide or repeat a dot 2 or 4 times, and show 16
 * fixed colours, so the outputs get every one of them, text and graphics, as
 * a line of the pair palette that text and the OSD use. The palette registers
 * of the adapter are applied here: a change needs no new output palette. The
 * 200 lines are doubled in the middle of 640x480.
 *
 * The geometry is read from the 6845 for each line. Only the start address and
 * the cursor are latched once a frame.
 */

#include <stdint.h>
#include "../../src/vga.h"

#define TGA_PAIRS 320u          /* bytes of a line: (left << 4) | right */

/* LINE counts from the top of the picture; black below and with video off.
 * PAIRS is word-aligned. */
void vga_tga_render_line(const VGAState *s, uint32_t line, uint8_t *pairs);
/* Lines of the picture, before they are doubled: at most 240. */
unsigned vga_tga_lines(const VGAState *s);
/* 256 characters of 8 lines, bit 7 leftmost. */
void vga_tga_load_font(const uint8_t *font);

#endif
