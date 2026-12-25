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
/* 640x480x8 takes 300 KiB, more than the SRAM VRAM. The last row of every band
 * of six lives in PSRAM. The other five are packed at the start of VRAM,
 * followed by a ring into which core 1 copies the PSRAM rows ahead of the
 * scanout. That is 80 PSRAM rows per frame, spread evenly over it. */
#define FRANK_GFX_BAND_ROWS 6u
#define FRANK_GFX_BANDS (480u / FRANK_GFX_BAND_ROWS)
#define FRANK_GFX_SRAM_ROWS (480u - FRANK_GFX_BANDS)
#define FRANK_GFX_RING_ROWS 9u
#define FRANK_GFX_FAR_BYTES (FRANK_GFX_BANDS * 640u)
#define FRANK_GFX_INDEXED_SRAM ((FRANK_GFX_SRAM_ROWS + FRANK_GFX_RING_ROWS) * 640u)
/* Row y is stored in PSRAM. */
static inline __attribute__((always_inline)) bool frank_indexed_far(unsigned y)
{
    return y % FRANK_GFX_BAND_ROWS == FRANK_GFX_BAND_ROWS - 1u;
}
/* Offset of row y in the memory that holds it. */
static inline __attribute__((always_inline)) uint32_t frank_indexed_offset(unsigned y)
{
    const unsigned band = y / FRANK_GFX_BAND_ROWS;
    return (frank_indexed_far(y) ? band : y - band) * 640u;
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
