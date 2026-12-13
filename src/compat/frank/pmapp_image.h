#ifndef MURM386_PMAPP_IMAGE_H
#define MURM386_PMAPP_IMAGE_H

/* PicoMite PICOIMG v1/v2 wire format, based on Peter Mather's MIT-licensed
 * pmimg.h and mkimage.py as vendored by frank-dev at ab53dbd5.
 * Independent decoder: never cast an untrusted file to a native structure.
 * The caller owns the storage and must discard it on any load error. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define PMAPP_HEADER_BYTES 64u
#define PMAPP_SRAM_BYTES 20u
#define PMAPP_FLAG_PSRAM 1u
#define PMAPP_FLAG_MOVT 4u
#define PMAPP_STACK_MARGIN 16384u
#define PMAPP_DEFAULT_STACK 32768u

typedef enum {
    PMAPP_OK = 0, PMAPP_IO, PMAPP_FORMAT, PMAPP_UNSUPPORTED,
    PMAPP_RANGE, PMAPP_MEMORY, PMAPP_CRC, PMAPP_RELOC
} pmapp_result;

/* Read exactly n bytes at offset, returning 0 on success. The loader never
 * requests more than 512 bytes; the backend may use a DOS/SRAM bounce buffer. */
typedef int (*pmapp_read_fn)(void *ctx, uint32_t offset, void *dst, size_t n);

typedef struct {
    uint32_t version, flags, link, image_size, bss_size, entry, heap_min;
    uint32_t stack_size, reloc_count, crc32, image_off, reloc_off;
    uint32_t image_align, image_mem, min_area;
    uint32_t sr_link, sr_off, sr_size, sr_bss, sr_align, sr_mem;
} pmapp_plan;

static inline uint16_t pmapp_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8);
}
static inline uint32_t pmapp_u32(const uint8_t *p)
{
    return (uint32_t)pmapp_u16(p) | (uint32_t)pmapp_u16(p+2) << 16;
}
static inline void pmapp_w16(uint8_t *p, uint16_t x)
{
    p[0] = (uint8_t)x; p[1] = (uint8_t)(x >> 8);
}
static inline void pmapp_w32(uint8_t *p, uint32_t x)
{
    pmapp_w16(p, (uint16_t)x); pmapp_w16(p+2, (uint16_t)(x >> 16));
}
static inline int pmapp_add(uint32_t a, uint32_t b, uint32_t *v)
{
    if (a > UINT32_MAX-b) return -1;
    *v = a+b; return 0;
}
static inline int pmapp_align(uint32_t a, uint32_t align, uint32_t *v)
{
    if (pmapp_add(a, align-1u, v)) return -1;
    *v &= ~(align-1u); return 0;
}

static inline pmapp_result pmapp_probe(pmapp_read_fn read_at, void *ctx,
                                       uint32_t file_size, pmapp_plan *out)
{
    uint8_t h[PMAPP_HEADER_BYTES];
    pmapp_plan p = {0};
    uint32_t end, stack;
    if (file_size < sizeof h) return PMAPP_FORMAT;
    if (read_at(ctx, 0, h, sizeof h)) return PMAPP_IO;
    if (memcmp(h, "PICOIMG", 8)) return PMAPP_FORMAT;
    p.version = pmapp_u16(h+8);
    p.flags = h[13];
    if ((p.version != 1 && p.version != 2) || pmapp_u16(h+10) > 1 ||
        h[12] != 1 || pmapp_u16(h+14) != 0x2350u ||
        (p.flags & ~(PMAPP_FLAG_PSRAM | PMAPP_FLAG_MOVT))) return PMAPP_UNSUPPORTED;
    if (h[63] > 16) return PMAPP_RANGE;
    p.link = pmapp_u32(h+16); p.image_size = pmapp_u32(h+20);
    p.bss_size = pmapp_u32(h+24); p.entry = pmapp_u32(h+28);
    stack = pmapp_u32(h+32); p.heap_min = pmapp_u32(h+36);
    p.reloc_count = pmapp_u32(h+40); p.crc32 = pmapp_u32(h+44);
    p.image_align = (p.flags & PMAPP_FLAG_MOVT) ? 65536u : 1u << h[63];
    if (p.image_align < 8) p.image_align = 8;
    if ((p.link & (p.image_align-1u)) || p.image_size < 2 || !(p.entry & 1u) ||
        (p.entry & ~1u) > p.image_size-2u) return PMAPP_RANGE;
    if (pmapp_add(p.image_size, p.bss_size, &p.image_mem) ||
        pmapp_add(p.link, p.image_mem, &end) ||
        pmapp_align(p.image_mem, 8, &p.min_area) ||
        pmapp_add(p.min_area, p.heap_min, &p.min_area) ||
        pmapp_align(p.min_area, 8, &p.min_area) ||
        pmapp_add(p.link, p.min_area, &end)) return PMAPP_RANGE;
    if (pmapp_align(stack ? stack : PMAPP_DEFAULT_STACK, 8, &stack) ||
        pmapp_add(stack, PMAPP_STACK_MARGIN, &p.stack_size)) return PMAPP_RANGE;
    p.image_off = PMAPP_HEADER_BYTES;
    if (p.version == 2) {
        uint8_t sr[PMAPP_SRAM_BYTES];
        if (p.flags & PMAPP_FLAG_MOVT) return PMAPP_UNSUPPORTED;
        if (file_size < PMAPP_HEADER_BYTES + PMAPP_SRAM_BYTES) return PMAPP_FORMAT;
        if (read_at(ctx, PMAPP_HEADER_BYTES, sr, sizeof sr)) return PMAPP_IO;
        p.image_off += PMAPP_SRAM_BYTES;
        p.sr_link = pmapp_u32(sr); p.sr_off = pmapp_u32(sr+4);
        p.sr_size = pmapp_u32(sr+8); p.sr_bss = pmapp_u32(sr+12);
        if (sr[16] > 12 || (p.sr_off & 7u)) return PMAPP_RANGE;
        p.sr_align = 1u << sr[16];
        if ((p.sr_link & (p.sr_align-1u)) || p.sr_off > p.image_size ||
            p.sr_size > p.image_size-p.sr_off ||
            pmapp_add(p.sr_size, p.sr_bss, &p.sr_mem) ||
            pmapp_add(p.sr_link, p.sr_mem, &end)) return PMAPP_RANGE;
        if (!p.sr_mem || !p.reloc_count ||
            (p.sr_size && (p.entry & ~1u) >= p.sr_off &&
             (p.entry & ~1u) - p.sr_off < p.sr_size)) return PMAPP_UNSUPPORTED;
        /* The two link-time address ranges must not alias. */
        if (p.sr_link <= p.link+p.image_mem && p.link <= end) return PMAPP_RANGE;
    }
    if (pmapp_add(p.image_off, p.image_size, &p.reloc_off) ||
        p.reloc_count > (UINT32_MAX-p.reloc_off)/4u) return PMAPP_RANGE;
    end = p.reloc_off + 4u*p.reloc_count;
    if (end != file_size) return PMAPP_FORMAT;
    *out = p;
    return PMAPP_OK;
}

/* Incremental zlib-compatible CRC-32; a small table-free implementation
 * avoids permanent SRAM and computes CRC on the original file bytes. */
static inline uint32_t pmapp_crc(uint32_t crc, const uint8_t *p, size_t n)
{
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (unsigned i=0; i<8; ++i)
            crc = (crc >> 1) ^ (0xedb88320u & (0u-(crc & 1u)));
    }
    return ~crc;
}

/* CPU addresses are separate from host pointers, allowing identical tests
 * on a 64-bit host. Both destination blocks must have their planned alignment;
 * caller allocates at least min_area (+ alignment slack before aligning) and
 * sr_mem bytes, and a separate stack. No code executes in this routine. */
static inline pmapp_result pmapp_load(const pmapp_plan *p, pmapp_read_fn read_at,
    void *ctx, uint8_t *image, uint32_t area_size, uint32_t image_addr,
    uint8_t *sram, uint32_t sram_size, uint32_t sram_addr,
    uint32_t *heap_off, uint32_t *heap_size)
{
    uint8_t buf[512];
    uint32_t crc = 0, end, sr_end = 0, heap, previous_end = 0;
    if (!image || area_size < p->min_area || (image_addr & (p->image_align-1u)) ||
        pmapp_add(image_addr, area_size, &end) ||
        pmapp_align(p->image_mem, 8, &heap)) return PMAPP_MEMORY;
    if (p->sr_mem && (!sram || sram_size < p->sr_mem ||
        (sram_addr & (p->sr_align-1u)) || pmapp_add(sram_addr, p->sr_mem, &sr_end) ||
        (sram_addr < end && image_addr < sr_end))) return PMAPP_MEMORY;
    /* A no-relocation image may have been produced with mkimage --fixed.
     * The file has no separate fixed flag: do not move it speculatively. */
    if (!p->reloc_count && image_addr != p->link) return PMAPP_UNSUPPORTED;
    for (uint32_t off=0; off<p->image_size;) {
        uint32_t n = p->image_size-off;
        if (n > sizeof buf) n = sizeof buf;
        if (read_at(ctx, p->image_off+off, buf, n)) return PMAPP_IO;
        crc = pmapp_crc(crc, buf, n);
        memcpy(image+off, buf, n); off += n;
    }
    for (uint32_t i=0; i<p->reloc_count;) {
        uint32_t n = p->reloc_count-i;
        if (n > sizeof buf/4u) n = sizeof buf/4u;
        if (read_at(ctx, p->reloc_off+i*4u, buf, n*4u)) return PMAPP_IO;
        crc = pmapp_crc(crc, buf, n*4u);
        for (uint32_t j=0; j<n; ++j) {
            uint32_t r = pmapp_u32(buf+j*4u), off = r & 0x0fffffffu;
            uint32_t kind = r >> 28;
            /* mkimage emits sorted unique locations. Reject overlapping
             * fixups and prevent writes outside initialized image. */
            if (off < previous_end || off > p->image_size ||
                p->image_size-off < 4) return PMAPP_RELOC;
            previous_end = off+4;
            if (p->sr_mem && off < p->sr_off+p->sr_size &&
                off+4 > p->sr_off && (off < p->sr_off ||
                off+4 > p->sr_off+p->sr_size)) return PMAPP_RELOC;
            uint8_t *at = image+off;
            if (kind == 0) {
                uint32_t v = pmapp_u32(at);
                /* SRAM end is a legal address (e.g. stack top). */
                if (p->sr_mem && v-p->sr_link <= p->sr_mem)
                    v += sram_addr-p->sr_link;
                else v += image_addr-p->link;
                pmapp_w32(at, v);
            } else if (kind == 1 && (p->flags & PMAPP_FLAG_MOVT)) {
                uint16_t a = pmapp_u16(at), b = pmapp_u16(at+2);
                if ((off & 1u) || (a & 0xfbf0u) != 0xf2c0u || (b & 0x8000u))
                    return PMAPP_RELOC;
                uint32_t v = ((uint32_t)(a & 15u)<<12) | ((uint32_t)(a & 0x400u)<<1) |
                             ((uint32_t)(b & 0x7000u)>>4) | (b & 255u);
                v = (v + ((image_addr-p->link)>>16)) & 0xffffu;
                pmapp_w16(at, (uint16_t)((a & ~0x040fu) | (v>>12) | ((v & 0x800u)>>1)));
                pmapp_w16(at+2, (uint16_t)((b & ~0x70ffu) | ((v & 0x700u)<<4) | (v & 255u)));
            } else return PMAPP_RELOC;
        }
        i += n;
    }
    if (crc != p->crc32) return PMAPP_CRC;
    memset(image+p->image_size, 0, p->image_mem-p->image_size);
    if (p->sr_mem) {
        memcpy(sram, image+p->sr_off, p->sr_size);
        memset(sram+p->sr_size, 0, p->sr_bss);
    }
    *heap_off = heap;
    *heap_size = (area_size-heap) & ~7u;
    return PMAPP_OK;
}
#endif
