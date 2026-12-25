#ifndef VGA_TEXT_ATTR_H
#define VGA_TEXT_ATTR_H

#include <stdbool.h>
#include <stdint.h>

/* The scanline interrupt uses these: never a copy of its own in flash. */
#define VGA_TEXT_INLINE static inline __attribute__((always_inline))

enum {
    VGA_TEXT_INTENSITY = 0,
    VGA_TEXT_BLINK_VISIBLE,
    VGA_TEXT_BLINK_HIDDEN
};

/* One approximately 524 ms half-period, independent of cursor blink.
 * The phase wraps naturally with the 32-bit microsecond timer. */
static inline unsigned vga_text_attr_state(uint8_t ac10, uint32_t now)
{
    if (!(ac10 & 8u)) return VGA_TEXT_INTENSITY;
    return (now & (1u << 19)) ? VGA_TEXT_BLINK_HIDDEN : VGA_TEXT_BLINK_VISIBLE;
}

static inline bool vga_text_glyph_hidden(uint8_t attr, unsigned state)
{
    return state == VGA_TEXT_BLINK_HIDDEN && (attr & 0x80u);
}

static inline uint8_t vga_text_effective_attr(uint8_t attr, unsigned state)
{
    return state == VGA_TEXT_INTENSITY ? attr : attr & 0x7fu;
}

/* Underline of the monochrome adapter: foreground 1 on background 0, in the
 * glyph line of CR14h. The colour modes keep that line below the character.
 * The key is per glyph line; 100h matches no cell. */
VGA_TEXT_INLINE unsigned vga_text_underline_key(uint8_t cr14, uint32_t glyph_line)
{
    return glyph_line == (cr14 & 0x1fu) ? 0x01u : 0x100u;
}

VGA_TEXT_INLINE bool vga_text_underlined(uint8_t attr, unsigned key)
{
    return (attr & 0x77u) == key;
}

/* The text renderers have the 16 CGA colours fixed, whatever the guest has in
 * its palette. With monochrome emulation (AC10h bit 1, mode 07h) only black,
 * normal and bright are left of them, and dim for intensity on black: 78h
 * stays legible. The same levels as VGA_DEFAULT_PALETTE_MONO. */
VGA_TEXT_INLINE bool vga_text_is_mono(uint8_t ac10)
{
    return (ac10 & 2u) != 0;
}

VGA_TEXT_INLINE unsigned vga_text_mono_color(unsigned color)
{
    return (color & 7u) ? 7u | (color & 8u) : color;
}

VGA_TEXT_INLINE uint8_t vga_text_mono_attr(uint8_t attr)
{
    return (uint8_t)(vga_text_mono_color(attr & 15u) |
                     vga_text_mono_color(attr >> 4) << 4);
}

/* The existing 128-entry RGB pair table includes all 16 foreground colors.
 * A bright background can use the foreground byte of another entry. */
static inline uint16_t vga_text_color_pair(const uint16_t table[128], uint8_t attr)
{
    uint16_t pair = table[attr & 0x7fu];
    if (attr & 0x80u)
        pair = (pair & 0xffu) | ((table[attr >> 4] & 0xffu) << 8);
    return pair;
}

#endif
