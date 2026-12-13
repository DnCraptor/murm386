#include <assert.h>
#include <stdio.h>
#include "../../apps/api/ez_import.h"

int main(void)
{
    uint8_t w[4] = {0}, t[4] = {0};
    const uint32_t target = 0x1234fff0u;
    ez_write16(w, 0xf240); ez_write16(w+2, 0x0300);
    ez_write16(t, 0xf2c0); ez_write16(t+2, 0x0300);
    ez_thumb_mov_set(w, 0x20); ez_thumb_mov_set(t, 0x20);
    assert(!ez_import_apply(w, 0x100, EZ_RELOC_NAMED_MOVW, target));
    assert(!ez_import_apply(t, 0x104, EZ_RELOC_NAMED_MOVT, target));
    assert(ez_thumb_mov_get(w) == 0x10 && ez_thumb_mov_get(t) == 0x1235);
    assert((ez_read16(w+2)&0x0f00) == 0x0300);
    assert((ez_read16(t+2)&0x0f00) == 0x0300);
    ez_thumb_mov_set(w, 0xffe0); ez_thumb_mov_set(t, 0xffe0);
    assert(!ez_import_apply(w, 0x100, EZ_RELOC_NAMED_MOVW, 0x12350010));
    assert(!ez_import_apply(t, 0x104, EZ_RELOC_NAMED_MOVT, 0x12350010));
    assert(ez_thumb_mov_get(w) == 0xfff0 && ez_thumb_mov_get(t) == 0x1234);
    assert(ez_import_apply(w, 0x101, EZ_RELOC_NAMED_MOVW, target));
    assert(ez_import_apply(t, 0x104, EZ_RELOC_NAMED_MOVW, target));
    assert(ez_import_apply(w, 0x100, EZ_RELOC_ABS32, target));
    ez_write32(w, 4);
    assert(!ez_import_apply(w, 0x100, EZ_RELOC_NAMED_ABS32, target));
    assert(ez_read32(w) == target + 4);
    struct ez_file_header h = {0};
    struct ez_reloc r = {0};
    uint32_t off, len;
    h.header_size = sizeof h; h.image_file_size = 64; h.image_mem_size = 64;
    h.reloc_offset = sizeof h + 64 + 16;
    r.rva = EZ_IMAGE_RVA + 4; r.type = EZ_RELOC_NAMED_MOVW;
    assert(!ez_import_name_window(&h, &r, &off, &len));
    assert(off == sizeof h + 64 && len == 16);
    r.type = EZ_RELOC_NAMED_MOVT;
    assert(!ez_import_name_window(&h, &r, &off, &len));
    h.flags = EZ_FLAG_XIP;
    assert(ez_import_name_window(&h, &r, &off, &len));
    puts("EZ named MOVW/MOVT: OK");
    return 0;
}
