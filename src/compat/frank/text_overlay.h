#ifndef MURM386_FRANK_TEXT_OVERLAY_H
#define MURM386_FRANK_TEXT_OVERLAY_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <pico.h>

/* One active BIOS page, up to 80x50. The VGA character, attribute and
 * downloadable font remain guest-owned. Only FRANK output sets a tag.
 * The IRQ reads SRAM only, including when a DOS program is writing flash. */
#if PICO_RP2350 && !defined(MURM_EXT_SLAVE)
#define FRANK_TEXT_CELLS 4096u
#define FRANK_TAG_BLOCKS 64u
#define FRANK_TEXT_SLOTS 56u
/* Tags 80h..EFh address the resident Cyrillic and box-drawing glyphs.
 * 01h..38h address the additional bitmaps, 00h selects the guest font. */
extern const uint8_t font_8x16[4096];
typedef struct {
    uint32_t base;
    uint8_t block[FRANK_TEXT_CELLS/32]; /* one-based, 0 for plain DOS text */
    uint8_t tag[FRANK_TAG_BLOCKS][32];
    uint8_t rows[FRANK_TEXT_SLOTS][16];
    uint16_t glyph[FRANK_TEXT_SLOTS];
    uint8_t oem[FRANK_TEXT_SLOTS];
} FrankOverlay;
extern FrankOverlay frank_overlay;
void frank_overlay_span(unsigned base, unsigned offset, unsigned n, uint32_t cp, uint8_t oem);
void frank_overlay_copy(uint32_t dst, uint32_t src, unsigned bytes);
void frank_overlay_reset(void);

static inline __attribute__((always_inline)) uint8_t *frank_tag_ptr(unsigned i)
{
    if (i >= FRANK_TEXT_CELLS) return NULL;
    unsigned b = __atomic_load_n(&frank_overlay.block[i>>5], __ATOMIC_RELAXED);
    return b ? &frank_overlay.tag[b-1][i&31] : NULL;
}

/* Plane 0 writes invalidate even when the new byte is identical. A
 * recolour (plane 1) keeps the glyph. cell is a CRTC word address. */
static inline __attribute__((always_inline)) void frank_overlay_erase(unsigned cell)
{
    unsigned i = cell - frank_overlay.base;
    uint8_t *tag = frank_tag_ptr(i);
    if (tag) *tag = 0;
}

int frank_overlay_bits(unsigned cell, uint8_t ch, unsigned line, unsigned height);
static inline __attribute__((always_inline)) bool frank_overlay_row(
    unsigned cell, uint8_t ch, unsigned line, unsigned height, uint8_t *bits)
{
    /* Only '?' can stand for a non-OEM glyph in printable ASCII. */
    if (ch >= 32 && ch < 127 && ch != '?') return false;
    int row = frank_overlay_bits(cell, ch, line, height);
    if (row < 0) return false;
    *bits = (uint8_t)row;
    return true;
}
#else
#define frank_overlay_reset() ((void)0)
#define frank_overlay_copy(dst, src, bytes) ((void)0)
#define frank_overlay_erase(cell) ((void)0)
#define frank_overlay_row(cell, ch, line, height, bits) false
#endif
#endif
