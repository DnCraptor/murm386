#ifndef VGA_TEXT_ATTR_H
#define VGA_TEXT_ATTR_H

#include <stdbool.h>
#include <stdint.h>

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
