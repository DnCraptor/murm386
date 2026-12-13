#ifndef MURM386_FRANK_GFX_H
#define MURM386_FRANK_GFX_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

uintptr_t frank_gfx_lookup(const char *name);
int frank_gfx_run(int (*body)(void *), void *opaque);
bool frank_gfx_active(void);

/* Stage 4a: the existing 320x240 Mode X renderer consumes four adjacent
 * pixels in each physical VRAM word. These are not VGA aperture addresses. */
#define FRANK_GFX_W 320
#define FRANK_GFX_H 240
/* Each half-frame ends in a band sharing the same 72 SRAM rows. */
#define FRANK_GFX_HALF_ROWS 240u
#define FRANK_GFX_BAND_ROWS 72u
#define FRANK_GFX_BAND_START (FRANK_GFX_HALF_ROWS - FRANK_GFX_BAND_ROWS)
#define FRANK_GFX_BAND_BYTES (FRANK_GFX_BAND_ROWS * 640u)
#define FRANK_GFX_INDEXED_SRAM ((480u - FRANK_GFX_BAND_ROWS) * 640u)
static inline bool frank_indexed_cached(unsigned y)
{
    return y - FRANK_GFX_BAND_START < FRANK_GFX_BAND_ROWS ||
           y >= FRANK_GFX_HALF_ROWS + FRANK_GFX_BAND_START;
}
#define FRANK_GFX_BYTES (FRANK_GFX_W * FRANK_GFX_H)
typedef struct {
    uint8_t misc, seq[5], crtc[25], gc[9], ac[21];
    uint8_t palette[768], pel_mask, bda[28];
    uint16_t dispi[10], dispi_index;
    bool dispi_used;
#ifndef MURM_EXT_HOST
    uint32_t dispi_start, dispi_stride;
    int32_t dispi_bank_offset;
#endif
} FrankGfxVideo;
uint8_t *frank_bios_gfx_buffer(size_t *capacity);
bool frank_bios_gfx_enter(FrankGfxVideo *saved, int w, int h, int bpp);
void frank_bios_gfx_leave(const FrankGfxVideo *saved);
void frank_bios_gfx_page(unsigned page);
void frank_bios_gfx_palette(unsigned index, unsigned rgb);
unsigned frank_bios_gfx_palette_get(unsigned index);
void *frank_gfx_psram_alloc(size_t size);
void frank_gfx_service(void);
#ifndef MURM_EXT_HOST
void frank_bios_gfx_set_bands(const uint8_t *bands);
void frank_bios_gfx_prefetch(void);
#endif
#ifdef MURM_EXT_HOST
bool frank_bios_gfx_remote_read(size_t offset, void *dst, size_t n);
bool frank_bios_gfx_remote_write(size_t offset, const void *src, size_t n);
unsigned frank_bios_gfx_remote_status(void);
#endif
extern volatile uint32_t frank_video_frame_count;
#endif
