#include "vga_tga.h"
#include <arm_acle.h>
#include "../../src/video_profile.h"
#include "../../src/compat/frank/text_overlay.h"
#include "vga_text_attr.h"

extern uint16_t frame_vram_offset;
extern int cursor_x, cursor_y, cursor_start, cursor_end, cursor_blink_state;
extern volatile unsigned vga_text_blink_state;

/* The character generator, bit 0 leftmost. The interrupt needs it in SRAM. */
static uint8_t TGA_DATA(tga_font)[256 * 8] = { 0 };

void vga_tga_load_font(const uint8_t *font)
{
    for (unsigned i = 0; i < sizeof(tga_font); ++i)
        tga_font[i] = (uint8_t)(__rbit(font[i]) >> 24);
}

unsigned TGA_CODE(vga_tga_lines)(const VGAState *s)
{
    const unsigned lines = s->cr[6] * ((s->cr[9] & 0x1fu) + 1u);
    return lines > 240u ? 240u : lines;
}

VGA_TEXT_INLINE void tga_clear(uint32_t *out, unsigned words)
{
    /* volatile: no call of memset() in flash */
    for (volatile uint32_t *p = out; words; --words)
        *p++ = 0;
}

/* COLS characters of 8 or 16 dots, FIRST in 6845 addresses */
VGA_TEXT_INLINE void tga_text(const uint8_t *vram, const uint8_t color[16],
                              uint32_t first, unsigned cols, bool wide,
                              unsigned scan, unsigned height, int cursor_col,
                              uint32_t *out)
{
    const uint16_t *cells = (const uint16_t *)vram;
    const uint8_t *font = tga_font + (scan & 7u);
    const unsigned blink = vga_text_blink_state;
    unsigned cached = 0x100u;
    uint32_t pairs[4] = { 0 };
    (void)height;                   /* EXT SLAVE has no overlay */

    for (unsigned col = 0; col < cols; ++col) {
        const unsigned index = (first + col) & 0x1fffu;
        const unsigned cell = cells[index];
        const uint8_t ch = (uint8_t)cell, attr = (uint8_t)(cell >> 8);
        uint8_t glyph;
        if ((int)col == cursor_col)
            glyph = 0xff;
        else if (vga_text_glyph_hidden(attr, blink))
            glyph = 0;
        else if (!frank_overlay_row(index, ch, scan, height, &glyph))
            glyph = font[ch * 8u];

        if (attr != cached) {
            const unsigned shown = vga_text_effective_attr(attr, blink);
            const unsigned fg = color[shown & 15u], bg = color[shown >> 4];
            cached = attr;
            pairs[0] = bg << 4 | bg;
            pairs[1] = fg << 4 | bg;
            pairs[2] = bg << 4 | fg;
            pairs[3] = fg << 4 | fg;
        }
        if (!wide) {
            *out++ = pairs[glyph & 3u] | pairs[(glyph >> 2) & 3u] << 8 |
                     pairs[(glyph >> 4) & 3u] << 16 | pairs[glyph >> 6] << 24;
        } else {
            /* A dot is a pair. Spread bits 0-3 to one byte each. */
            const uint32_t bg = pairs[0] * 0x01010101u, flip = pairs[0] ^ pairs[3];
            *out++ = bg ^ (((glyph & 15u) * 0x00204081u & 0x01010101u) * flip);
            *out++ = bg ^ (((glyph >> 4) * 0x00204081u & 0x01010101u) * flip);
        }
    }
}

/* 16 colours: BYTES from ADDR on, two dots each, the left one in the upper
 * half. A dot is one pair in 320x200 and two in 160x200. */
VGA_TEXT_INLINE void tga_16_colors(const uint8_t *bank, const uint8_t color[16],
                                   uint32_t addr, unsigned bytes, bool wide,
                                   uint32_t *out)
{
    for (unsigned i = 0; i < bytes; i += 2u) {
        const uint8_t *p = bank + ((addr + i) & 0x1ffeu);
        const uint32_t dots = color[p[0] >> 4] | (uint32_t)color[p[0] & 15u] << 8 |
                              (uint32_t)color[p[1] >> 4] << 16 |
                              (uint32_t)color[p[1] & 15u] << 24;
        const uint32_t pairs = dots | dots << 4;
        if (!wide) {
            *out++ = pairs;
        } else {
            *out++ = (pairs & 0xffu) * 0x0101u | ((pairs >> 8) & 0xffu) * 0x01010000u;
            *out++ = ((pairs >> 16) & 0xffu) * 0x0101u | (pairs >> 24) * 0x01010000u;
        }
    }
}

void TGA_CODE(vga_tga_render_line)(const VGAState *s, uint32_t line, uint8_t *pairs)
{
    uint32_t *out = (uint32_t *)pairs;
    const unsigned mode = s->cga_mode_control;
    const unsigned height = (s->cr[9] & 0x1fu) + 1u;
    const unsigned row = line / height, scan = line % height;
    const unsigned stride = s->cr[1];           /* 6845 characters */
    const bool fast = (mode & TGA_MODE_FAST) != 0;
    const bool graphics = (mode & TGA_MODE_GRAPHICS) != 0;
    const bool colors16 = graphics && (s->tga_mode & TGA_MODE2_16_COLORS);
    const bool hires4 = graphics && !colors16 && fast && (s->tga_mode & TGA_MODE2_HIRES_4);
    /* The 16-dot characters of the slow clock: 40 of them are the width. */
    const unsigned most = fast && (!graphics || colors16 || hires4) ? 80u : 40u;
    const unsigned cols = stride > most ? most : stride;

    if (!(mode & TGA_MODE_VIDEO) || row >= s->cr[6]) {
        tga_clear(out, TGA_PAIRS / 4u);
        return;
    }
    if (cols < most) {
        tga_clear(out, TGA_PAIRS / 4u);
        out += (most - cols) / 2u * (80u / most);
    }

    uint8_t color[16];
    for (unsigned i = 0; i < 16u; ++i)
        color[i] = s->ar[i & s->ar[0x12]] & 15u;

    const uint32_t first = frame_vram_offset + row * stride;
    const uint8_t *vram = s->vga_ram + vga_tga_page(s, s->tga_pages);

    if (!graphics) {
        const bool cursor = cursor_blink_state && row == (unsigned)cursor_y &&
                            scan >= (unsigned)cursor_start && scan <= (unsigned)cursor_end;
        tga_text(vram, color, first, cols, !fast, scan, height,
                 cursor ? cursor_x : -1, out);
        return;
    }

    /* The low row addresses select a bank of 8 KiB: bit 0 always, as on the
     * CGA, and bit 1 with 32 KiB pages. */
    const uint8_t *bank = vram + ((scan & (s->tga_pages >> 6 | 1u)) << 13);
    const uint32_t addr = first * 2u;
    const unsigned bytes = cols * 2u;
    if (colors16) {
        tga_16_colors(bank, color, addr, bytes, !fast, out);
        return;
    }

    /* The rest is a few pairs of dots, made for this line. */
    uint8_t pair[16];
    const unsigned select = s->cga_color_select;
    if (hires4 || !(mode & TGA_MODE_640)) {
        unsigned c[4];
        if (hires4) {
            for (unsigned i = 0; i < 4u; ++i) c[i] = color[i];
        } else {
            const unsigned bright = select & 0x10u ? 8u : 0u;
            /* 2, 4, 6 or 3, 5, 7; without the colour burst 3, 4, 7 */
            const unsigned odd = select & 0x20u || mode & TGA_MODE_NO_BURST ? 1u : 0u;
            c[0] = color[select & 15u];
            c[1] = color[2u | odd | bright];
            c[2] = color[4u | (mode & TGA_MODE_NO_BURST ? 0u : odd) | bright];
            c[3] = color[6u | odd | bright];
        }
        for (unsigned i = 0; i < 16u; ++i)
            pair[i] = (uint8_t)(hires4 ?
                /* i: two dots of the odd byte (bit 1), two of the even one */
                c[(i >> 2 & 2u) | (i >> 1 & 1u)] << 4 | c[(i >> 1 & 2u) | (i & 1u)] :
                c[i & 3u] * 0x11u);
    } else {
        const unsigned fg = color[select & 15u], bg = color[0];
        for (unsigned i = 0; i < 4u; ++i)
            pair[i] = (uint8_t)((i & 2u ? fg : bg) << 4 | (i & 1u ? fg : bg));
    }
    for (unsigned i = 0; i < bytes; i += 2u) {
        const uint8_t *p = bank + ((addr + i) & 0x1ffeu);
        unsigned a = p[0], b = p[1];
        if (hires4) {
            b <<= 2;
            *out++ = pair[(b >> 6 & 12u) | (a >> 6)] |
                     (uint32_t)pair[(b >> 4 & 12u) | (a >> 4 & 3u)] << 8 |
                     (uint32_t)pair[(b >> 2 & 12u) | (a >> 2 & 3u)] << 16 |
                     (uint32_t)pair[(b & 12u) | (a & 3u)] << 24;
        } else {
            *out++ = pair[a >> 6] | (uint32_t)pair[a >> 4 & 3u] << 8 |
                     (uint32_t)pair[a >> 2 & 3u] << 16 | (uint32_t)pair[a & 3u] << 24;
            *out++ = pair[b >> 6] | (uint32_t)pair[b >> 4 & 3u] << 8 |
                     (uint32_t)pair[b >> 2 & 3u] << 16 | (uint32_t)pair[b & 3u] << 24;
        }
    }
}
