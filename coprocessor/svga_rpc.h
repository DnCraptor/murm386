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
    EXT_FN_VRAM_RAW_READ = 0x18, EXT_FN_VRAM_RAW_WRITE = 0x19
};
enum { EXT_VGA_PORT_BASE = 0x3b0, EXT_VGA_PORT_COUNT = 0x30 };
enum { EXT_CAP_SVGA = 1, EXT_CAP_VRAM_TAIL = 2, EXT_CAP_800X600 = 4 };
struct VGAState;
typedef struct {
    struct VGAState *vga;
    bool display_dirty; /* consumer clears after applying registers */
    bool output_800x600; /* actual digital output, fixed at SLAVE boot */
} svga_rpc_context;

ext_rpc_status svga_rpc_dispatch(svga_rpc_context *ctx,
    const uint8_t *request, size_t request_len, uint8_t *reply,
    size_t reply_capacity, size_t *reply_len);
/* On-target smoke test uses the real VGAState; changes registers/VRAM. */
bool svga_rpc_selftest(struct VGAState *vga);
