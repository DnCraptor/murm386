#ifndef VGA_HERCULES_H
#define VGA_HERCULES_H

/*
 * Scanlines of the Hercules adapter in the 720x480 output, for the VGA, PIO
 * HDMI and HSTX renderers. The geometry is read from the 6845 for each line,
 * and only the start address and the cursor are latched once a frame: the
 * card has no mode to wait for, and programs turn the video off while they
 * reprogram it.
 *
 * Included by the scanout drivers after their declarations of gfx_buffer,
 * vga_state, frame_vram_offset, the cursor and vga_text_blink_state.
 */

#include "../../src/compat/frank/text_overlay.h"
#include "vga_text_attr.h"

#define HERC_PHYS_MODE 3u   /* video_phys_target */
#define HERC_SUBMODE   11   /* vga_get_graphics_mode() */
#define HERC_WIDTH   720u
#define HERC_LINES   480u
#define HERC_BLACK   0u
#define HERC_WHITE   15u

typedef struct {
    int mode;           /* 1 = text, 2 = graphics */
    unsigned cols;      /* characters, or words of 16 dots */
    unsigned width;     /* in dots */
    unsigned height;    /* scanlines of a 6845 row */
    unsigned scan;      /* this line within the row */
    uint32_t first;     /* 6845 address of the first character or word */
} herc_line_t;

/* False for a black line. */
VGA_TEXT_INLINE bool herc_line(uint32_t line, herc_line_t *at)
{
    if (!vga_state || !(at->mode = vga_get_mode(vga_state)))
        return false;
    const unsigned dots = at->mode == 1 ? 9u : 16u;
    at->height = (unsigned)vga_get_char_height(vga_state);
    unsigned lines = vga_state->cr[6] * at->height;
    if (lines > HERC_LINES) lines = HERC_LINES;
    line -= (HERC_LINES - lines) / 2u;      /* above the picture: a huge number */
    if (line >= lines) return false;
    const unsigned stride = (unsigned)vga_hercules_columns(vga_state);
    at->cols = stride * dots > HERC_WIDTH ? HERC_WIDTH / dots : stride;
    at->width = at->cols * dots;
    at->scan = line % at->height;
    at->first = frame_vram_offset + line / at->height * stride;
    return true;
}

/* 16 dots, bit 0 leftmost. The low two row address lines of the 6845 select
 * one of four banks of 8 KiB, bit 7 of 3B8h the page. */
VGA_TEXT_INLINE uint32_t herc_graphics_bank(const herc_line_t *at)
{
    return vga_hercules_page(vga_state) + ((at->scan & 3u) << 12);
}

VGA_TEXT_INLINE unsigned herc_graphics_dots(const herc_line_t *at, uint32_t bank, unsigned col)
{
    const uint32_t cell = ((const uint32_t *)gfx_buffer)[bank + ((at->first + col) & 0xfffu)];
    return __rbit(__builtin_bswap32(cell)) & 0xffffu;
}

/* 9 dots of a character, bit 0 leftmost. The ninth repeats the eighth in the
 * line drawing characters. */
VGA_TEXT_INLINE unsigned herc_text_dots(const herc_line_t *at, const uint8_t *font,
                                        int cursor_col, bool underline,
                                        unsigned col, unsigned *attr)
{
    const unsigned index = (at->first + col) & 0x3fffu;
    const unsigned cell = ((const uint32_t *)gfx_buffer)[index] & 0xffffu;
    const uint8_t ch = (uint8_t)cell;
    uint8_t glyph;
    *attr = cell >> 8;
    if ((int)col == cursor_col)
        return 0x1ffu;
    if (vga_text_glyph_hidden((uint8_t)*attr, vga_text_blink_state))
        return 0;
    if (underline && (*attr & 7u) == 1u)
        return 0x1ffu;
    if (!frank_overlay_row(index, ch, at->scan, at->height, &glyph))
        glyph = __rbit(font[ch * 32u * VGA_FONT_ROW_STRIDE]) >> 24;
    return glyph | ((ch & 0xe0u) == 0xc0u ? (glyph & 0x80u) << 1 : 0u);
}

/* The line of the character generator for herc_text_dots() */
VGA_TEXT_INLINE const uint8_t *herc_text_font(const herc_line_t *at)
{
    return vga_get_font_ptr(vga_state, 0, 0) + at->scan * VGA_FONT_ROW_STRIDE;
}

VGA_TEXT_INLINE int herc_text_cursor(const herc_line_t *at)
{
    if (!cursor_blink_state || at->scan < (unsigned)cursor_start ||
        at->scan > (unsigned)cursor_end)
        return -1;
    /* cursor_y counts rows from the start address */
    const uint32_t row = frame_vram_offset +
        (uint32_t)(cursor_y * vga_hercules_columns(vga_state));
    return cursor_y >= 0 && row == at->first ? cursor_x : -1;
}

VGA_TEXT_INLINE bool herc_text_underline(const herc_line_t *at)
{
    return at->scan == (vga_state->cr[0x14] & 0x1fu);
}

/* The colours of an MDA attribute, foreground in bits 0-3 and background in
 * bits 4-7. The card decodes four of them: 00h shows nothing and 70h is
 * reversed, both also with bit 3; the rest is normal or bright on black.
 * Without blinking, bit 7 brightens the reversed background. */
VGA_TEXT_INLINE unsigned herc_text_colors(unsigned attr)
{
    switch (attr & 0x77u) {
    case 0x00u:
        return 0;
    case 0x70u:
        return (attr & 8u) | 0x70u |
               (vga_text_blink_state == VGA_TEXT_INTENSITY ? attr & 0x80u : 0u);
    default:
        return 7u | (attr & 8u);
    }
}

#endif
