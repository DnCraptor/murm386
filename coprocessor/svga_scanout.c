#include "svga_scanout.h"
#include "svga_vram.h"

#if defined(MURM_EXT_SLAVE)
#define SCAN_HOT(name) __attribute__((noinline, section(".scratch_x." #name))) name
#define SCAN_DATA(name) __attribute__((section(".scratch_x." #name)))
#else
#define SCAN_HOT(name) name
#define SCAN_DATA(name)
#endif
#define INLINE static inline __attribute__((always_inline))
#define LEGACY_MASK 0x3ffffu
#define OUT_W 640u
#define OUT_H 480u

/* One output-specific palette, reused by both text and packed 8bpp. */
static uint32_t palette[256] SCAN_DATA(svga_scan_palette);
static struct {
    const uint8_t *sram, *tail;
    uint32_t start, stride;
    unsigned width, height, top, scale;
    unsigned cols, char_height, font_a, font_b;
    unsigned cursor_start, cursor_end;
    int cursor_x, cursor_y;
    bool text, blink, cursor;
} scan;

bool svga_scanout_indexed(const uint8_t *sram, const uint8_t *tail,
                          unsigned width, unsigned height, unsigned stride,
                          uint32_t start) {
    if (!sram || (width != 320 && width != 640) || !height ||
        height > OUT_H || stride < width) return false;
    unsigned scale = height <= 200 ? 2 : 1;
    if ((uint64_t)start + (uint64_t)(height - 1u) * stride + width > SVGA_VRAM_BYTES)
        return false;
    scan.sram = sram; scan.tail = tail;
    scan.start = start; scan.stride = stride;
    scan.width = width; scan.height = height;
    scan.top = (OUT_H - height * scale) / 2u; scan.scale = scale;
    scan.text = false;
    return true;
}

bool svga_scanout_text(const uint8_t *sram, unsigned cols, unsigned rows,
                       unsigned char_height, unsigned stride_cells,
                       unsigned start_cell, unsigned font_a, unsigned font_b,
                       bool blink, int cursor_x, int cursor_y,
                       unsigned cursor_start, unsigned cursor_end, bool cursor) {
    if (!sram || (cols != 40 && cols != 80) || !rows ||
        !char_height || char_height > 32 || rows > OUT_H / char_height ||
        stride_cells < cols || stride_cells > 0xffffu || font_a > 7 || font_b > 7)
        return false;
    scan.sram = sram;
    scan.start = (start_cell & 0xffffu) * 4u;
    scan.stride = stride_cells * 4u;
    scan.width = cols * 8u; scan.height = rows * char_height;
    scan.scale = scan.height <= 200 ? 2 : 1;
    scan.top = (OUT_H - scan.height * scan.scale) / 2u;
    scan.cols = cols; scan.char_height = char_height;
    scan.font_a = font_a * 32768u + 2u; scan.font_b = font_b * 32768u + 2u;
    scan.blink = blink; scan.cursor = cursor;
    scan.cursor_x = cursor_x; scan.cursor_y = cursor_y;
    scan.cursor_start = cursor_start; scan.cursor_end = cursor_end;
    scan.text = true;
    return true;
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
static void SCAN_HOT(render_indexed)(unsigned y, hstx_video_packet_t *packet, bool analog) {
    uint32_t off = scan.start + y * scan.stride;
    unsigned w = scan.width;
    const uint8_t *src = NULL;
    if (off < SVGA_VRAM_SRAM_BYTES && w <= SVGA_VRAM_SRAM_BYTES - off)
        src = scan.sram + off;
    else if (off >= SVGA_VRAM_SRAM_BYTES && scan.tail)
        src = scan.tail + (off - SVGA_VRAM_SRAM_BYTES);
    if (analog) {
        uint32_t *out = packet->payload.vga;
        if (w == OUT_W) {
            for (unsigned x = 0; x < w; ++x) *out++ = palette[src ? src[x] : indexed_byte(off + x)];
        } else {
            for (unsigned x = 0; x < w; ++x) {
                uint32_t c = palette[src ? src[x] : indexed_byte(off + x)];
                *out++ = c; *out++ = c;
            }
        }
    } else {
        uint32_t *out = packet->payload.pairs;
        if (w == OUT_W) {
            for (unsigned x = 0; x < w; x += 2) {
                unsigned a = src ? src[x] : indexed_byte(off + x);
                unsigned b = src ? src[x + 1] : indexed_byte(off + x + 1);
                *out++ = palette[a] | (palette[b] << 16);
            }
        } else {
            for (unsigned x = 0; x < w; ++x) {
                uint32_t c = palette[src ? src[x] : indexed_byte(off + x)];
                *out++ = c | (c << 16);
            }
        }
    }
}

/* Same plane-2 glyph format and character-pair expansion as hdmi.c.
 * Each legacy cell occupies four bytes (planes 0..3). */
static void SCAN_HOT(render_text)(unsigned y, hstx_video_packet_t *packet,
                                   bool analog, bool blink_phase) {
    unsigned row = y / scan.char_height, glyph_line = y % scan.char_height;
    uint32_t off = scan.start + row * scan.stride;
    uint32_t *out = analog ? packet->payload.vga : packet->payload.pairs;
    for (unsigned col = 0; col < scan.cols; ++col, off += 4) {
        const uint8_t *cell = scan.sram + (off & LEGACY_MASK);
        unsigned ch = cell[0], attr = cell[1];
        unsigned font = attr & 8u ? scan.font_b : scan.font_a;
        unsigned glyph = scan.sram[font + (ch * 32u + glyph_line) * 4u];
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
    if (line < scan.top || line >= scan.top + scan.height * scan.scale) {
        // DVI active packet has already been zeroed; VGA has not.
        if (analog) {
            volatile uint32_t *out = packet->payload.vga;
            for (unsigned x = 0; x < OUT_W; ++x) out[x] = 0;
        }
        return;
    }
    unsigned y = (line - scan.top) / scan.scale;
    if (scan.text) render_text(y, packet, analog, blink_phase);
    else render_indexed(y, packet, analog);
}
