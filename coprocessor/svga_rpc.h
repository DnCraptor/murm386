#pragma once
#include "ext_rpc.h"
#include <stdbool.h>

/* Stable IDs shared by HOST and SLAVE. Future peripherals get other ranges. */
enum {
    EXT_FN_GET_INFO = 0x00,
    EXT_FN_VGA_IO_READ8 = 0x10, EXT_FN_VGA_IO_WRITE8 = 0x11,
    EXT_FN_VBE_READ16 = 0x12, EXT_FN_VBE_WRITE16 = 0x13,
    EXT_FN_VGA_MEM_READ = 0x14, EXT_FN_VGA_MEM_WRITE = 0x15,
    EXT_FN_VGA_MEM_WRITE16 = 0x16, EXT_FN_VGA_MEM_WRITE32 = 0x17,
    EXT_FN_VRAM_RAW_READ = 0x18, EXT_FN_VRAM_RAW_WRITE = 0x19,
    EXT_FN_OSD_SCANOUT = 0x1a
};
enum { EXT_VGA_PORT_BASE = 0x3b0, EXT_VGA_PORT_COUNT = 0x30 };
enum { EXT_CAP_SVGA = 1, EXT_CAP_VRAM_TAIL = 2, EXT_CAP_800X600 = 4,
       EXT_CAP_OSD_SCANOUT = 8 };
/* Temporary physical VRAM lease. Font slot 0 uses normal plane-2 layout
 * (MSB first, 32 rows per glyph, 4 bytes per row). Cells are 4 bytes each
 * (character, attribute, two ignored bytes), immediately after the font. */
enum { EXT_OSD_GUEST = 0, EXT_OSD_BLANK = 1, EXT_OSD_TEXT = 2,
       EXT_OSD_COLS = 80, EXT_OSD_ROWS = 25, EXT_OSD_CHAR_HEIGHT = 16,
       EXT_OSD_FONT_BYTES = 32768, EXT_OSD_CELLS_OFFSET = EXT_OSD_FONT_BYTES,
       EXT_OSD_CELL_BYTES = 4,
       EXT_OSD_CELLS_BYTES = EXT_OSD_COLS * EXT_OSD_ROWS * EXT_OSD_CELL_BYTES,
       EXT_OSD_LEASE_BYTES = EXT_OSD_CELLS_OFFSET + EXT_OSD_CELLS_BYTES };
struct VGAState;
typedef struct {
    struct VGAState *vga;
    bool display_dirty; /* consumer clears after applying registers */
    bool output_800x600; /* actual digital output, fixed at SLAVE boot */
    uint8_t osd_mode; /* scanout override only, never guest VGA state */
} svga_rpc_context;

ext_rpc_status svga_rpc_dispatch(svga_rpc_context *ctx,
    const uint8_t *request, size_t request_len, uint8_t *reply,
    size_t reply_capacity, size_t *reply_len);
/* On-target smoke test uses the real VGAState; changes registers/VRAM. */
bool svga_rpc_selftest(struct VGAState *vga);
