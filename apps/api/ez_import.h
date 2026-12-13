#ifndef NATIVE_EZ_IMPORT_H
#define NATIVE_EZ_IMPORT_H

#include "ez_reloc.h"

/* Flat and XIP EZ named imports are an optional relocation kind, not a new ABI flag.
 * A NUL-terminated name lives in the file gap immediately following the
 * initialized image; the 24-bit relocation operand is relative to that gap.
 * ABS32 adds the resolved address to the word; MOVW/MOVT retain the
 * original signed REL addend. XIP resolves names before committing Flash sectors.
 * Names are file metadata and never occupy the loaded image. */
#define EZ_IMPORT_NAME_MAX 64u
#define EZ_IMPORT_TABLE_MAX 0x01000000u

static inline int ez_import_is_named(uint8_t type)
{
    return type == EZ_RELOC_NAMED_ABS32 || type == EZ_RELOC_NAMED_MOVW ||
           type == EZ_RELOC_NAMED_MOVT;
}

/* Called only after the import name and its relocation site are validated. */
static inline int ez_import_apply(uint8_t *place, uint32_t rva,
                                  uint8_t type, uint32_t target)
{
    if (type == EZ_RELOC_NAMED_ABS32) {
        ez_write32(place, ez_read32(place) + target);
        return 0;
    }
    if (type != EZ_RELOC_NAMED_MOVW && type != EZ_RELOC_NAMED_MOVT) return -1;
    const int high = type == EZ_RELOC_NAMED_MOVT;
    if ((rva & 1u) || (ez_read16(place) & 0xfbf0u) != (high ? 0xf2c0u : 0xf240u))
        return -1;
    const uint32_t value = target + (uint32_t)(int32_t)(int16_t)ez_thumb_mov_get(place);
    ez_thumb_mov_set(place, (uint16_t)(high ? value >> 16 : value));
    return 0;
}

static inline int ez_import_name_window(const struct ez_file_header *h,
                                        const struct ez_reloc *r,
                                        uint32_t *offset, uint32_t *length)
{
    if (!ez_import_is_named(r->type) ||
        h->image_file_size > h->image_mem_size ||
        h->image_file_size > UINT32_MAX - h->header_size ||
        r->rva < EZ_IMAGE_RVA)
        return -1;
    const uint32_t site = r->rva - EZ_IMAGE_RVA;
    if (site > h->image_file_size || h->image_file_size - site < 4u)
        return -1;
    /* A named fixup may cross a Flash erase sector, but never the
     * discontiguous Flash/RAM boundary. */
    if (h->flags & EZ_FLAG_XIP) {
        const uint32_t flash = h->reserved[0];
        if (!flash || flash > h->image_file_size ||
            (site < flash && flash - site < 4u)) return -1;
    }
    const uint32_t start = h->header_size + h->image_file_size;
    if (h->reloc_offset < start || h->reloc_offset - start > EZ_IMPORT_TABLE_MAX)
        return -1;
    const uint32_t n = (uint32_t)r->reserved[0] |
                       ((uint32_t)r->reserved[1] << 8) |
                       ((uint32_t)r->reserved[2] << 16);
    if (n >= h->reloc_offset - start)
        return -1;
    *offset = start + n;
    *length = h->reloc_offset - *offset;
    if (*length > EZ_IMPORT_NAME_MAX) *length = EZ_IMPORT_NAME_MAX;
    return 0;
}

static inline int ez_import_name_valid(const char *name, uint32_t length)
{
    if (!length || !name[0] || length > EZ_IMPORT_NAME_MAX) return 0;
    for (uint32_t i = 1; i < length; ++i)
        if (!name[i]) return 1;
    return 0;
}

#endif
