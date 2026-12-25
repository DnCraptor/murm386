#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "hstx_packet.h"

/* Cold-path configuration writes only the requested state. The video core
 * latches its own active copy; no wait or acknowledgement to the writer. */
bool svga_scanout_indexed(const uint8_t *sram, const uint8_t *tail,
                          unsigned width, unsigned height, unsigned stride,
                          uint32_t start);
typedef enum {
    SVGA_LEGACY_MODEX, SVGA_LEGACY_EGA,
    SVGA_LEGACY_CGA4, SVGA_LEGACY_CGA2, SVGA_LEGACY_MONO
} svga_legacy_format_t;
/* CRTC start/stride are in plane words, except CGA uses its native
 * interleaved byte offsets. compare is the first source row after split. */
bool svga_scanout_legacy(const uint8_t *sram, svga_legacy_format_t format,
                         unsigned width, unsigned height, unsigned stride,
                         unsigned start, unsigned compare, unsigned panning);
/* VBE 102h: 800x600 planar, stride/start in interleaved plane words. */
bool svga_scanout_planar800(const uint8_t *sram, const uint8_t *tail,
                            unsigned stride, unsigned start, unsigned panning);
/* underline: glyph line of CR14h; char_height or more for none. */
bool svga_scanout_text(const uint8_t *sram, unsigned cols, unsigned rows,
                       unsigned char_height, unsigned underline, unsigned stride_cells,
                       unsigned start_cell, unsigned font_a, unsigned font_b,
                       bool blink, int cursor_x, int cursor_y,
                       unsigned cursor_start, unsigned cursor_end, bool cursor);
/* Select one output format; caller supplies the effective (PEL/AC-mapped)
 * RGB palette. Six-bit DAC samples are expanded here, not in the IRQ. */
void svga_scanout_color(unsigned index, uint8_t r, uint8_t g, uint8_t b,
                        bool dac8, bool analog);
/* Video core only. The caller checks the publication revision before using
 * the copy. Never call render with an uninitialised or rejected snapshot. */
void svga_scanout_latch(void);
/* Keep the old active snapshot when a concurrent publication changes. */
bool svga_scanout_latch_if(const volatile uint32_t *revision, uint32_t expected);
void svga_scanout_render(unsigned line, hstx_video_packet_t *packet,
                         bool analog, bool blink_phase);

/* Overlay selected from the video core's stable active snapshot. */
typedef enum {
    SVGA_OVL_NONE, SVGA_OVL_RGB565, SVGA_OVL_INDEXED, SVGA_OVL_TEXT,
    SVGA_OVL_MODEX, SVGA_OVL_EGA, SVGA_OVL_CGA4, SVGA_OVL_MONO
} svga_overlay_kind;
svga_overlay_kind svga_scanout_overlay_kind(void);
