#include "svga_vram.h"
#include "../src/native_mem.h"

/* Keep the bulk transfer loops out of XIP and in unused scratch SRAM.
 * The native test build uses the same code without a Pico linker script. */
#if defined(MURM_EXT_SLAVE)
#define SVGA_MEM_FUNC(name) __attribute__((noinline, section(".scratch_x." #name))) name
#else
#define SVGA_MEM_FUNC(name) name
#endif

static void SVGA_MEM_FUNC(svga_memset)(void *dst, int value, size_t len) {
    murm_native_memset(dst, value, len);
}

static void SVGA_MEM_FUNC(svga_memcpy)(void *dst, const void *src, size_t len) {
    murm_native_memcpy(dst, src, len);
}

static uint8_t *main_vram;
static uint8_t *tail_vram;

void svga_vram_init(void *sram, void *tail) {
    main_vram = sram;
    tail_vram = tail;
}

bool svga_vram_has_tail(void) { return tail_vram != NULL; }

uint8_t *svga_vram_span(uint32_t offset, size_t len) {
    if (!len || offset >= SVGA_VRAM_BYTES) return NULL;
    if (offset < SVGA_VRAM_SRAM_BYTES)
        return len <= SVGA_VRAM_SRAM_BYTES - offset ? main_vram + offset : NULL;
    if (!tail_vram || len > SVGA_VRAM_BYTES - offset) return NULL;
    return tail_vram + (offset - SVGA_VRAM_SRAM_BYTES);
}

/* Return the number of bytes to the next physical boundary. Once past the
 * logical VRAM end the entire remainder is an unmapped access. */
static size_t chunk_size(uint32_t offset, size_t len) {
    if (offset >= SVGA_VRAM_BYTES) return len;
    size_t n = (offset < SVGA_VRAM_SRAM_BYTES ? SVGA_VRAM_SRAM_BYTES : SVGA_VRAM_BYTES) - offset;
    return n < len ? n : len;
}

void svga_vram_read(uint32_t offset, void *dst, size_t len) {
    uint8_t *out = dst;
    while (len) {
        if (offset >= SVGA_VRAM_BYTES) { svga_memset(out, 0xff, len); return; }
        size_t n = chunk_size(offset, len);
        const uint8_t *p = svga_vram_span(offset, n);
        if (p) svga_memcpy(out, p, n); else svga_memset(out, 0xff, n);
        out += n; offset += (uint32_t)n; len -= n;
    }
}

void svga_vram_write(uint32_t offset, const void *src, size_t len) {
    const uint8_t *in = src;
    while (len && offset < SVGA_VRAM_BYTES) {
        size_t n = chunk_size(offset, len);
        uint8_t *p = svga_vram_span(offset, n);
        if (p) svga_memcpy(p, in, n);
        in += n; offset += (uint32_t)n; len -= n;
    }
}

void svga_vram_fill(uint32_t offset, uint8_t value, size_t len) {
    while (len && offset < SVGA_VRAM_BYTES) {
        size_t n = chunk_size(offset, len);
        uint8_t *p = svga_vram_span(offset, n);
        if (p) svga_memset(p, value, n);
        offset += (uint32_t)n; len -= n;
    }
}

uint8_t svga_vram_read8(uint32_t offset) {
    uint8_t *p = svga_vram_span(offset, 1);
    return p ? *p : 0xff;
}
uint16_t svga_vram_read16(uint32_t offset) {
    uint8_t b[2]; svga_vram_read(offset, b, sizeof b);
    return (uint16_t)b[0] | (uint16_t)b[1] << 8;
}
uint32_t svga_vram_read32(uint32_t offset) {
    uint8_t b[4]; svga_vram_read(offset, b, sizeof b);
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
void svga_vram_write8(uint32_t offset, uint8_t value) {
    uint8_t *p = svga_vram_span(offset, 1);
    if (p) *p = value;
}
void svga_vram_write16(uint32_t offset, uint16_t value) {
    const uint8_t b[2] = {value, value >> 8};
    svga_vram_write(offset, b, sizeof b);
}
void svga_vram_write32(uint32_t offset, uint32_t value) {
    const uint8_t b[4] = {value, value >> 8, value >> 16, value >> 24};
    svga_vram_write(offset, b, sizeof b);
}
