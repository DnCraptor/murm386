#include "svga_scanout.h"
#include "svga_vram.h"

#if defined(MURM_EXT_SLAVE)
#define SCAN_HOT(name) __attribute__((noinline, section(".scratch_x." #name))) name
#define SCAN_WORK(name) __attribute__((noinline, section(".time_critical." #name))) name
#define SCAN_DATA(name) __attribute__((section(".scratch_x." #name)))
#define SCAN_OVERLAY(name, group) __attribute__((noinline, aligned(4), section(".svga_ovl." #group))) name
#else
#define SCAN_HOT(name) name
#define SCAN_WORK(name) name
#define SCAN_DATA(name)
#define SCAN_OVERLAY(name, group) name
#endif
#define INLINE static inline __attribute__((always_inline))
#define LEGACY_MASK 0x3ffffu
#define OUT_W 640u
#define OUT_H 480u

/* One output-specific palette, reused by both text and packed 8bpp. */
static volatile uint32_t palette[256] SCAN_DATA(svga_scan_palette);
typedef struct {
    const volatile uint8_t *sram, *tail;
    uint32_t start, stride;
    unsigned width, height, top, scale;
    unsigned cols, char_height, underline, font_a, font_b;
    unsigned cursor_start, cursor_end;
    int cursor_x, cursor_y;
    bool text, blink, cursor, legacy;
    svga_legacy_format_t format;
    unsigned compare, panning, plane_mask;
} scan_config;
/* Core 1 writes requested; Core 0 alone reads/writes its active copy.
 * Palette entries are naturally aligned individual shared words. */
static volatile scan_config requested;
static scan_config scan;

/* Copy into a temporary snapshot first: a torn request must not destroy
 * the active configuration. The producer marks its revision busy before
 * touching requested and publishes the final revision with a barrier. */
#define SCAN_FIELDS(F) \
    F(sram); F(tail); F(start); F(stride); \
    F(width); F(height); F(top); F(scale); \
    F(cols); F(char_height); F(underline); F(font_a); F(font_b); \
    F(cursor_start); F(cursor_end); F(cursor_x); F(cursor_y); \
    F(text); F(blink); F(cursor); F(legacy); \
    F(format); F(compare); F(panning); F(plane_mask)

bool SCAN_WORK(svga_scanout_latch_if)(const volatile uint32_t *revision,
                                      uint32_t expected) {
    scan_config snapshot;
#define READ_FIELD(f) snapshot.f = requested.f
    SCAN_FIELDS(READ_FIELD);
#undef READ_FIELD
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (revision && *revision != expected) return false;
    /* Explicit stores: do not call libc from the video IRQ. */
    volatile scan_config *dst = &scan;
#define WRITE_FIELD(f) dst->f = snapshot.f
    SCAN_FIELDS(WRITE_FIELD);
#undef WRITE_FIELD
    return true;
}
#undef SCAN_FIELDS

void SCAN_WORK(svga_scanout_latch)(void) {
    (void)svga_scanout_latch_if(NULL, 0);
}

bool svga_scanout_indexed(const uint8_t *sram, const uint8_t *tail,
                          unsigned width, unsigned height, unsigned stride,
                          uint32_t start) {
    const bool svga = width == 800 && height == 600;
    if (!sram || (!svga && width != 320 && width != 640) || !height ||
        height > (svga ? 600u : OUT_H) || stride < width) return false;
    unsigned scale = height <= 200 ? 2 : 1;
    if ((uint64_t)start + (uint64_t)(height - 1u) * stride + width > SVGA_VRAM_BYTES)
        return false;
    requested.sram = sram; requested.tail = tail;
    requested.start = start; requested.stride = stride;
    requested.width = width; requested.height = height;
    requested.top = ((svga ? 600u : OUT_H) - height * scale) / 2u; requested.scale = scale;
    requested.text = false; requested.legacy = false;
    return true;
}

bool svga_scanout_legacy(const uint8_t *sram, svga_legacy_format_t format,
                         unsigned width, unsigned height, unsigned stride,
                         unsigned start, unsigned compare, unsigned panning) {
    if (!sram || !height || height > OUT_H || !stride || stride > 0xffffu ||
        panning > 7u || (unsigned)format > SVGA_LEGACY_MONO) return false;
    if (format == SVGA_LEGACY_MODEX || format == SVGA_LEGACY_CGA4) {
        if (width != 320) return false;
    } else if (format == SVGA_LEGACY_EGA) {
        if (width != 320 && width != 640) return false;
    } else if (width != 640) return false;
    if ((format == SVGA_LEGACY_CGA4 || format == SVGA_LEGACY_CGA2) &&
        (height != 200 || stride != 80 || panning)) return false;
    if (format == SVGA_LEGACY_MONO && panning) return false;
    requested.sram = sram; requested.tail = NULL;
    requested.start = start & 0xffffu; requested.stride = stride;
    requested.width = width; requested.height = height;
    requested.scale = height <= 240 ? 2 : 1;
    requested.top = (OUT_H - height * requested.scale) / 2u;
    requested.compare = compare; requested.panning = panning;
    requested.plane_mask = LEGACY_MASK >> 2;
    requested.format = format; requested.legacy = true; requested.text = false;
    return true;
}

/* The 800x600 VBE planar mode uses the same four-plane words as EGA,
 * but its display address wraps at the full 512 KiB logical VRAM. */
bool svga_scanout_planar800(const uint8_t *sram, const uint8_t *tail,
                            unsigned stride, unsigned start, unsigned panning) {
    if (!sram || stride < 100u || stride > SVGA_VRAM_BYTES / 4u ||
        panning > 7u || start >= SVGA_VRAM_BYTES / 4u) return false;
    requested.sram = sram; requested.tail = tail;
    requested.start = start; requested.stride = stride;
    requested.width = 800; requested.height = 600; requested.scale = 1; requested.top = 0;
    requested.compare = UINT32_MAX; requested.panning = panning;
    requested.plane_mask = (SVGA_VRAM_BYTES / 4u) - 1u;
    requested.format = SVGA_LEGACY_EGA; requested.legacy = true; requested.text = false;
    return true;
}

bool svga_scanout_text(const uint8_t *sram, unsigned cols, unsigned rows,
                       unsigned char_height, unsigned underline, unsigned stride_cells,
                       unsigned start_cell, unsigned font_a, unsigned font_b,
                       bool blink, int cursor_x, int cursor_y,
                       unsigned cursor_start, unsigned cursor_end, bool cursor) {
    if (!sram || (cols != 40 && cols != 80) || !rows ||
        !char_height || char_height > 32 || rows > OUT_H / char_height ||
        stride_cells < cols || stride_cells > 0xffffu || font_a > 7 || font_b > 7)
        return false;
    requested.sram = sram;
    requested.start = (start_cell & 0xffffu) * 4u;
    requested.stride = stride_cells * 4u;
    requested.width = cols * 8u; requested.height = rows * char_height;
    requested.scale = requested.height <= 200 ? 2 : 1;
    requested.top = (OUT_H - requested.height * requested.scale) / 2u;
    requested.cols = cols; requested.char_height = char_height;
    requested.underline = underline;
    requested.font_a = font_a * 32768u + 2u; requested.font_b = font_b * 32768u + 2u;
    requested.blink = blink; requested.cursor = cursor;
    requested.cursor_x = cursor_x; requested.cursor_y = cursor_y;
    requested.cursor_start = cursor_start; requested.cursor_end = cursor_end;
    requested.text = true; requested.legacy = false;
    return true;
}

svga_overlay_kind SCAN_WORK(svga_scanout_overlay_kind)(void) {
    if (scan.text) return SVGA_OVL_TEXT;
    if (!scan.legacy) return SVGA_OVL_INDEXED;
    // Both enums have the same order for MODEX/EGA/CGA4. Avoid a
    // compiler-generated FLASH jump table on the resident video path.
    _Static_assert(SVGA_LEGACY_MODEX == 0 && SVGA_LEGACY_EGA == 1 &&
                   SVGA_LEGACY_CGA4 == 2 && SVGA_LEGACY_CGA2 == 3,
                   "legacy overlay order");
    return scan.format < SVGA_LEGACY_CGA2 ?
        (svga_overlay_kind)(SVGA_OVL_MODEX + scan.format) : SVGA_OVL_MONO;
}

/* Same analog encoding as hdmi.c and the validated RGB565 path. */
static uint32_t vga_steps(unsigned value) {
    unsigned level = (value * 13u + 6u) >> 8;
    return level / 4u * 0x01010101u +
        (level % 4u == 1u ? 0x1u : level % 4u == 2u ? 0x10001u : level % 4u == 3u ? 0x10101u : 0u);
}

void svga_scanout_color(unsigned index, uint8_t r, uint8_t g, uint8_t b,
                        bool dac8, bool analog) {
    if (index >= 256) return;
    if (!dac8) {
        r &= 63u; g &= 63u; b &= 63u;
        r = (r << 2) | (r >> 4); g = (g << 2) | (g >> 4); b = (b << 2) | (b >> 4);
    }
    palette[index] = analog ? vga_steps(b) | (vga_steps(g) << 2) | (vga_steps(r) << 4)
                           : (r >> 3) | ((uint32_t)(g >> 3) << 5) | ((uint32_t)(b >> 3) << 10);
}

INLINE uint8_t indexed_byte(uint32_t off) {
    if (off < SVGA_VRAM_SRAM_BYTES) return scan.sram[off];
    return scan.tail && off < SVGA_VRAM_BYTES ? scan.tail[off - SVGA_VRAM_SRAM_BYTES] : 0xff;
}

/* Four hot cases; no palette conversion, allocation or temporary row. */
static void SCAN_OVERLAY(render_indexed, indexed)(unsigned y, hstx_video_packet_t *packet, bool analog) {
    uint32_t off = scan.start + y * scan.stride;
    unsigned w = scan.width;
    const volatile uint8_t *src = NULL;
    if (off < SVGA_VRAM_SRAM_BYTES && w <= SVGA_VRAM_SRAM_BYTES - off)
        src = scan.sram + off;
    else if (off >= SVGA_VRAM_SRAM_BYTES && scan.tail)
        src = scan.tail + (off - SVGA_VRAM_SRAM_BYTES);
    if (analog) {
        uint32_t *out = packet->payload.vga;
        if (w != 320u) {
            for (unsigned x = 0; x < w; ++x) *out++ = palette[src ? src[x] : indexed_byte(off + x)];
        } else {
            for (unsigned x = 0; x < w; ++x) {
                uint32_t c = palette[src ? src[x] : indexed_byte(off + x)];
                *out++ = c; *out++ = c;
            }
        }
    } else {
        uint32_t *out = packet->payload.pairs;
        if (w != 320u) {
            if (src) {
                for (unsigned x = 0; x < w; x += 2)
                    *out++ = palette[src[x]] | (palette[src[x + 1u]] << 16);
            } else {
                for (unsigned x = 0; x < w; x += 2)
                    *out++ = palette[indexed_byte(off + x)] |
                             (palette[indexed_byte(off + x + 1u)] << 16);
            }
        } else {
            for (unsigned x = 0; x < w; ++x) {
                uint32_t c = palette[src ? src[x] : indexed_byte(off + x)];
                *out++ = c | (c << 16);
            }
        }
    }
}

/* Transpose the four plane bytes into eight palette nibbles. This is
 * the same plane ordering as hdmi.c's spread8_lut, without the 1 KiB LUT.
 * MSB-first pixel nibbles are at shifts 28,20,12,4,24,16,8,0. */
INLINE uint32_t ega_transpose(uint32_t p) {
    uint32_t t = (p ^ (p >> 7)) & 0x00aa00aau;
    p ^= t ^ (t << 7);
    t = (p ^ (p >> 14)) & 0x0000ccccu;
    return p ^ t ^ (t << 14);
}
INLINE uint32_t plane_word(unsigned addr) {
    const unsigned off = (addr & scan.plane_mask) * 4u;
    const volatile uint8_t *p;
    if (off < SVGA_VRAM_SRAM_BYTES) p = scan.sram + off;
    else if (scan.tail) p = scan.tail + (off - SVGA_VRAM_SRAM_BYTES);
    else return UINT32_MAX;
    // The device's two backing regions and split are word-aligned.
#if defined(MURM_EXT_SLAVE) && defined(__arm__)
    return *(const volatile uint32_t *)p;
#else
    // Native tests may supply unaligned byte arrays.
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
#endif
}
INLINE uint8_t cga_byte(unsigned addr) {
    addr &= 0xffffu;
    return scan.sram[((addr & ~1u) << 1) | (addr & 1u)];
}
INLINE uint32_t ega_group(unsigned addr, unsigned pan, uint32_t low) {
    uint32_t p = plane_word(addr);
    if (pan)
        p = ((p << pan) & ~low) | ((plane_word(addr + 1u) >> (8u - pan)) & low);
    return ega_transpose(p);
}
INLINE uint32_t ega_pair_color(uint32_t p, unsigned a, unsigned b) {
    return palette[(p >> a) & 15u] | (palette[(p >> b) & 15u] << 16);
}

/* Specialise by output format before the pixel loop. The 640-wide paths
 * must fit one DMA line, not execute the old per-pixel format dispatcher. */
static void SCAN_OVERLAY(render_ega, ega)(unsigned base, unsigned pan, uint32_t *out, bool analog) {
    const uint32_t low = (0xffu >> (8u - pan)) * 0x01010101u;
    const unsigned groups = scan.width / 8u;
    if (!analog && scan.width != 320) {
        for (unsigned i = 0; i < groups; ++i) {
            uint32_t p = ega_group(base + i, pan, low);
            *out++ = ega_pair_color(p, 28, 20);
            *out++ = ega_pair_color(p, 12, 4);
            *out++ = ega_pair_color(p, 24, 16);
            *out++ = ega_pair_color(p, 8, 0);
        }
    } else if (analog && scan.width == 640) {
        for (unsigned i = 0; i < groups; ++i) {
            uint32_t p = ega_group(base + i, pan, low);
            *out++ = palette[p >> 28];
            *out++ = palette[(p >> 20) & 15u];
            *out++ = palette[(p >> 12) & 15u];
            *out++ = palette[(p >> 4) & 15u];
            *out++ = palette[(p >> 24) & 15u];
            *out++ = palette[(p >> 16) & 15u];
            *out++ = palette[(p >> 8) & 15u];
            *out++ = palette[p & 15u];
        }
    } else {
        // The 320-wide path only needs half as many source pixels.
        for (unsigned i = 0; i < groups; ++i) {
            uint32_t p = ega_group(base + i, pan, low);
            for (unsigned n = 0; n < 8; ++n) {
                unsigned shift = 28u - (n & 3u) * 8u - (n >> 2) * 4u;
                uint32_t c = palette[(p >> shift) & 15u];
                if (analog) { *out++ = c; *out++ = c; }
                else *out++ = c | (c << 16);
            }
        }
    }
}

/* Both 640-pixel monochrome modes have the same plane-0 layout. CGA
 * bank interleave has already been applied by the caller. */
static void SCAN_OVERLAY(render_mono, mono)(unsigned base, uint32_t *out, bool analog) {
    if (analog) {
        for (unsigned i = 0; i < 80; ++i) {
            unsigned p = scan.sram[((base + i) & 0xffffu) * 4u];
            *out++ = palette[p >> 7];
            *out++ = palette[(p >> 6) & 1u];
            *out++ = palette[(p >> 5) & 1u];
            *out++ = palette[(p >> 4) & 1u];
            *out++ = palette[(p >> 3) & 1u];
            *out++ = palette[(p >> 2) & 1u];
            *out++ = palette[(p >> 1) & 1u];
            *out++ = palette[p & 1u];
        }
    } else {
        const uint32_t a = palette[0], b = palette[1];
        const uint32_t pairs[4] = {a | (a << 16), a | (b << 16),
                                   b | (a << 16), b | (b << 16)};
        for (unsigned i = 0; i < 80; ++i) {
            unsigned p = scan.sram[((base + i) & 0xffffu) * 4u];
            *out++ = pairs[p >> 6];
            *out++ = pairs[(p >> 4) & 3u];
            *out++ = pairs[(p >> 2) & 3u];
            *out++ = pairs[p & 3u];
        }
    }
}

/* Address generation is inlined into each overlay. Never call another
 * overlay: only one group exists in SRAM at a time. */
INLINE unsigned legacy_base(unsigned y, unsigned *pan) {
    unsigned row = y, base = scan.start;
    *pan = scan.panning;
    if (y >= scan.compare) { row -= scan.compare; base = 0; *pan = 0; }
    if (scan.format == SVGA_LEGACY_CGA4 || scan.format == SVGA_LEGACY_CGA2)
        base += ((row & 1u) ? 0x2000u : 0u) + (row >> 1) * scan.stride;
    else base += row * scan.stride;
    return base;
}
static void SCAN_OVERLAY(render_modex, modex)(unsigned y, hstx_video_packet_t *packet, bool analog) {
    unsigned pan;
    unsigned base = legacy_base(y, &pan);
    unsigned off = base * 4u + pan;
    uint32_t *out = analog ? packet->payload.vga : packet->payload.pairs;
    for (unsigned x = 0; x < 320; ++x) {
        uint32_t c = palette[scan.sram[(off + x) & LEGACY_MASK]];
        if (analog) { *out++ = c; *out++ = c; }
        else *out++ = c | (c << 16);
    }
}
static void SCAN_OVERLAY(render_cga4, cga4)(unsigned y, hstx_video_packet_t *packet, bool analog) {
    unsigned pan;
    unsigned base = legacy_base(y, &pan);
    uint32_t *out = analog ? packet->payload.vga : packet->payload.pairs;
    for (unsigned i = 0; i < 80; ++i) {
        unsigned p = cga_byte(base + i);
        for (unsigned j = 0; j < 4; ++j, p <<= 2) {
            uint32_t c = palette[(p >> 6) & 3u];
            if (analog) { *out++ = c; *out++ = c; }
            else *out++ = c | (c << 16);
        }
    }
}

/* Same plane-2 glyph format and character-pair expansion as hdmi.c.
 * Each legacy cell occupies four bytes (planes 0..3). */
static void SCAN_OVERLAY(render_text, text)(unsigned y, hstx_video_packet_t *packet,
                                   bool analog, bool blink_phase) {
    unsigned row = y / scan.char_height, glyph_line = y % scan.char_height;
    uint32_t off = scan.start + row * scan.stride;
    uint32_t *out = analog ? packet->payload.vga : packet->payload.pairs;
    for (unsigned col = 0; col < scan.cols; ++col, off += 4) {
        const volatile uint8_t *cell = scan.sram + (off & LEGACY_MASK);
        unsigned ch = cell[0], attr = cell[1];
        unsigned font = attr & 8u ? scan.font_b : scan.font_a;
        unsigned glyph = scan.sram[font + (ch * 32u + glyph_line) * 4u];
        if (glyph_line == scan.underline && (attr & 0x77u) == 1u) glyph = 0xff;
        if (scan.blink && (attr & 0x80u) && !blink_phase) glyph = 0;
        if (scan.cursor && blink_phase && (int)col == scan.cursor_x &&
            (int)row == scan.cursor_y && glyph_line >= scan.cursor_start &&
            glyph_line <= scan.cursor_end) glyph = 0xff;
        uint32_t fg = palette[attr & 15u], bg = palette[(attr >> 4) & (scan.blink ? 7u : 15u)];
        if (analog) {
            for (unsigned bit = 0x80; bit; bit >>= 1) {
                uint32_t c = glyph & bit ? fg : bg;
                *out++ = c;
                if (scan.cols == 40) *out++ = c;
            }
        } else if (scan.cols == 40) {
            for (unsigned bit = 0x80; bit; bit >>= 1) {
                uint32_t c = glyph & bit ? fg : bg;
                *out++ = c | (c << 16);
            }
        } else {
            for (unsigned bit = 0x80; bit; bit >>= 2) {
                uint32_t a = glyph & bit ? fg : bg;
                uint32_t b = glyph & (bit >> 1) ? fg : bg;
                *out++ = a | (b << 16);
            }
        }
    }
}

void SCAN_HOT(svga_scanout_render)(unsigned line, hstx_video_packet_t *packet,
                                   bool analog, bool blink_phase) {
    // Analog DMA packets still contain exactly 640 pixels. Never run an
    // 800-pixel renderer against that physical output.
    if ((analog && scan.width > OUT_W) ||
        line < scan.top || line >= scan.top + scan.height * scan.scale) {
        // DVI active packet has already been zeroed; VGA has not.
        if (analog) {
            volatile uint32_t *out = packet->payload.vga;
            for (unsigned x = 0; x < OUT_W; ++x) out[x] = 0;
        }
        return;
    }
    unsigned y = (line - scan.top) / scan.scale;
    if (scan.text) render_text(y, packet, analog, blink_phase);
    else if (scan.legacy) {
        if (scan.format == SVGA_LEGACY_MODEX) render_modex(y, packet, analog);
        else if (scan.format == SVGA_LEGACY_CGA4) render_cga4(y, packet, analog);
        else {
            unsigned pan;
            unsigned base = legacy_base(y, &pan);
            uint32_t *out = analog ? packet->payload.vga : packet->payload.pairs;
            if (scan.format == SVGA_LEGACY_EGA) render_ega(base, pan, out, analog);
            else render_mono(base, out, analog);
        }
    } else render_indexed(y, packet, analog);
}
