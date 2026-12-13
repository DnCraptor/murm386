#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../apps/api/ez_import.h"
#include "../../apps/api/ez_frank_runtime.h"

int main(void)
{
    struct ez_file_header h = {0};
    struct ez_reloc r = {0};
    uint32_t off, len;
    h.magic = EZ_MAGIC;
    h.version = EZ_FORMAT_VERSION;
    h.flags = EZ_FLAG_THUMB | EZ_FLAG_THUMB2 | EZ_FLAG_SOFT_FLOAT;
    h.header_size = sizeof(h);
    h.image_file_size = 128;
    h.image_mem_size = 192;
    h.reloc_offset = sizeof(h) + 128 + 24;
    h.reloc_entry_size = sizeof(r);
    r.type = EZ_RELOC_NAMED_ABS32;
    r.rva = EZ_IMAGE_RVA + 124;
    assert(!ez_import_name_window(&h, &r, &off, &len));
    assert(off == sizeof(h) + 128 && len == 24);
    r.reserved[0] = 23;
    assert(!ez_import_name_window(&h, &r, &off, &len) && len == 1);
    assert(!ez_import_name_valid("x", len));
    r.reserved[0] = 24;
    assert(ez_import_name_window(&h, &r, &off, &len));
    r.reserved[0] = 0;
    r.rva++;
    assert(ez_import_name_window(&h, &r, &off, &len));
    r.rva = EZ_IMAGE_RVA - 1;
    assert(ez_import_name_window(&h, &r, &off, &len));
    r.rva = EZ_IMAGE_RVA + 124;
    h.flags |= EZ_FLAG_XIP;
    assert(ez_import_name_window(&h, &r, &off, &len)); /* no Flash prefix */
    h.reserved[0] = 64;
    for (uint8_t type = EZ_RELOC_NAMED_ABS32; type <= EZ_RELOC_NAMED_MOVT; ++type) {
        r.type = type;
        r.rva = EZ_IMAGE_RVA + 60;
        assert(!ez_import_name_window(&h, &r, &off, &len)); /* Flash */
        r.rva = EZ_IMAGE_RVA + 62;
        assert(ez_import_name_window(&h, &r, &off, &len)); /* split site */
        r.rva = EZ_IMAGE_RVA + 64;
        assert(!ez_import_name_window(&h, &r, &off, &len)); /* RAM */
        r.rva = EZ_IMAGE_RVA + 124;
        assert(!ez_import_name_window(&h, &r, &off, &len)); /* last word */
    }
    r.type = EZ_RELOC_NAMED_ABS32;
    h.reserved[0] = 129;
    assert(ez_import_name_window(&h, &r, &off, &len)); /* invalid prefix */
    h.reserved[0] = 0;
    h.flags &= ~EZ_FLAG_XIP;
    h.reloc_offset = sizeof(h) + 127;
    assert(ez_import_name_window(&h, &r, &off, &len));
    h.reloc_offset = sizeof(h) + 128 + EZ_IMPORT_TABLE_MAX;
    r.reserved[0] = r.reserved[1] = r.reserved[2] = 255;
    assert(!ez_import_name_window(&h, &r, &off, &len) && len == 1);
    ++h.reloc_offset;
    assert(ez_import_name_window(&h, &r, &off, &len));
    h.image_file_size = UINT32_MAX;
    h.image_mem_size = UINT32_MAX;
    assert(ez_import_name_window(&h, &r, &off, &len));
    char name[EZ_IMPORT_NAME_MAX];
    memset(name, 'a', sizeof(name));
    assert(!ez_import_name_valid(name, sizeof(name)));
    name[sizeof(name)-1] = 0;
    assert(ez_import_name_valid(name, sizeof(name)));
    assert(ez_import_name_valid(EZ_FRANK_START_SYMBOL, sizeof(EZ_FRANK_START_SYMBOL)));
    assert(!ez_import_name_valid("", 1));
    /* The pre-existing relocation engine must not silently accept the new kind. */
    uint8_t image[EZ_IMAGE_RVA + 128] = {0};
    r.rva = EZ_IMAGE_RVA;
    memset(r.reserved, 0, sizeof(r.reserved));
    assert(ez_apply_reloc(image, sizeof(image), &r) != 0);
    assert(ez_apply_xip_reloc(image, 0, 0, 0, &r) != 0);
    puts("EZ named import format: OK");
    return 0;
}
