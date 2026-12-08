#include "svga_rpc.h"
#include "svga_vram.h"
#include "vga.h"
#include "native_mem.h"

typedef svga_rpc_context Ctx;
#define HANDLER(name) static ext_rpc_status name(void *opaque, const uint8_t *in, \
    size_t len, uint8_t *out, size_t *n)
#define UNUSED(x) (void)(x)
#define APERTURE 0x20000u

HANDLER(info) {
    UNUSED(in); UNUSED(len);
    out[0] = EXT_RPC_VERSION; out[1] = EXT_RPC_PAYLOAD;
    ext_put16(out + 2, SVGA_VRAM_BYTES / 1024u);
    ext_put16(out + 4, SVGA_VRAM_SRAM_BYTES / 1024u);
    out[6] = EXT_CAP_SVGA | EXT_CAP_OSD_SCANOUT |
             (svga_vram_has_tail() ? EXT_CAP_VRAM_TAIL : 0) |
             (((Ctx *)opaque)->output_800x600 ? EXT_CAP_800X600 : 0);
    *n = 7; return EXT_RPC_OK;
}
HANDLER(io_read) {
    UNUSED(len); unsigned port = in[0];
    if (port >= EXT_VGA_PORT_COUNT) return EXT_RPC_BAD_ARGUMENT;
    out[0] = (uint8_t)vga_ioport_read(((Ctx *)opaque)->vga, EXT_VGA_PORT_BASE + port);
    *n = 1; return EXT_RPC_OK;
}
HANDLER(io_write) {
    UNUSED(len); UNUSED(out); UNUSED(n); Ctx *ctx = opaque;
    unsigned port = in[0];
    if (port >= EXT_VGA_PORT_COUNT) return EXT_RPC_BAD_ARGUMENT;
    VGAState *s = ctx->vga;
    unsigned addr = EXT_VGA_PORT_BASE + port;
    const unsigned old_mask = s->sr[2], old_shift = s->gr[5] & 0x60u;
    vga_ioport_write(s, addr, in[1]);
    /* Index selection and memory-access registers do not change scanout.
     * Preserve the SR2==1 monochrome detection outside Mode X. */
    bool dirty = true;
    switch (addr) {
    case 0x3b4: case 0x3d4: case 0x3c4: case 0x3ce:
    case 0x3c7: case 0x3c8: case 0x3ba: case 0x3da:
        dirty = false; break;
    case 0x3c5:
        if (s->sr_index == 0) dirty = false;
        else if (s->sr_index == 2) {
            const bool modex = (s->sr[4] & 12u) == 4u && (s->ar[0x10] & 0x40u);
            dirty = !modex && ((old_mask == 1u) != (s->sr[2] == 1u));
        }
        break;
    case 0x3cf:
        if (s->gr_index <= 4 || s->gr_index >= 7) dirty = false;
        else if (s->gr_index == 5) dirty = old_shift != (s->gr[5] & 0x60u);
        break;
    case 0x3c9:
        dirty = s->dac_sub_index == 0; break;
    }
    ctx->display_dirty |= dirty;
    return EXT_RPC_OK;
}
HANDLER(dispi_read) {
    UNUSED(len); unsigned port = in[0];
    if (port > 1) return EXT_RPC_BAD_ARGUMENT;
    ext_put16(out, (uint16_t)vbe_read(((Ctx *)opaque)->vga, port));
    *n = 2; return EXT_RPC_OK;
}
HANDLER(dispi_write) {
    UNUSED(len); UNUSED(out); UNUSED(n); Ctx *ctx = opaque;
    unsigned port = in[0];
    if (port > 1) return EXT_RPC_BAD_ARGUMENT;
    vbe_write(ctx->vga, port, ext_get16(in + 1));
    if (port == 1 && ctx->vga->vbe_index != VBE_DISPI_INDEX_BANK)
        ctx->display_dirty = true;
    return EXT_RPC_OK;
}
static bool range_ok(uint32_t addr, size_t count) {
    return count && addr < APERTURE && count <= APERTURE - addr;
}
HANDLER(mem_read) {
    UNUSED(len); uint32_t addr = ext_get24(in); unsigned count = in[3];
    if (count > EXT_RPC_PAYLOAD || !range_ok(addr, count)) return EXT_RPC_BAD_ARGUMENT;
    VGAState *s = ((Ctx *)opaque)->vga;
    const uint8_t *span = vga_chain4_read_span(s, addr, count);
    if (span) murm_native_memcpy(out, span, count);
    else for (unsigned i = 0; i < count; ++i) out[i] = vga_mem_read(s, addr + i);
    *n = count; return EXT_RPC_OK;
}
HANDLER(mem_write) {
    UNUSED(out); UNUSED(n); VGAState *s = ((Ctx *)opaque)->vga;
    uint32_t addr = ext_get24(in); size_t count = len - 3;
    if (!range_ok(addr, count)) return EXT_RPC_BAD_ARGUMENT;
    /* Fast only when the existing VGA helper guarantees a contiguous
     * all-planes-enabled chain4 aperture. Otherwise preserve latch semantics. */
    uint8_t *span = vga_chain4_write_span(s, addr, count);
    if (span) murm_native_memcpy(span, in + 3, count);
    else for (size_t i = 0; i < count; ++i) vga_mem_write(s, addr + i, in[3 + i]);
    return EXT_RPC_OK;
}
HANDLER(mem_write16) {
    UNUSED(len); UNUSED(out); UNUSED(n); uint32_t addr = ext_get24(in);
    if (!range_ok(addr, 2)) return EXT_RPC_BAD_ARGUMENT;
    vga_mem_write16(((Ctx *)opaque)->vga, addr, ext_get16(in + 3)); return EXT_RPC_OK;
}
HANDLER(mem_write32) {
    UNUSED(len); UNUSED(out); UNUSED(n); uint32_t addr = ext_get24(in);
    if (!range_ok(addr, 4)) return EXT_RPC_BAD_ARGUMENT;
    vga_mem_write32(((Ctx *)opaque)->vga, addr, ext_get32(in + 3)); return EXT_RPC_OK;
}
/* Native physical offsets, independent of VGA registers and latch. The
 * entire logical range is checked before touching memory. The existing
 * backing layer handles the optional PSRAM tail (FF reads, ignored writes). */
static bool raw_range_ok(uint32_t addr, size_t count) {
    return count && addr < SVGA_VRAM_BYTES && count <= SVGA_VRAM_BYTES - addr;
}
HANDLER(raw_read) {
    UNUSED(opaque); UNUSED(len);
    uint32_t addr = ext_get24(in); unsigned count = in[3];
    if (count > EXT_RPC_PAYLOAD || !raw_range_ok(addr, count))
        return EXT_RPC_BAD_ARGUMENT;
    svga_vram_read(addr, out, count);
    *n = count; return EXT_RPC_OK;
}
HANDLER(raw_write) {
    UNUSED(opaque); UNUSED(out); UNUSED(n);
    uint32_t addr = ext_get24(in); size_t count = len - 3;
    if (!raw_range_ok(addr, count)) return EXT_RPC_BAD_ARGUMENT;
    svga_vram_write(addr, in + 3, count);
    return EXT_RPC_OK;
}
/* Enter/leave text through BLANK, allowing the HOST to transfer the
 * leased physical bytes without changing VGA registers, DAC or latches. */
HANDLER(osd_scanout) {
    UNUSED(len); UNUSED(out); UNUSED(n); Ctx *ctx = opaque;
    unsigned mode = in[0];
    if (mode > EXT_OSD_TEXT ||
        (mode != ctx->osd_mode && mode != EXT_OSD_BLANK &&
         ctx->osd_mode != EXT_OSD_BLANK)) return EXT_RPC_BAD_ARGUMENT;
    if (mode != ctx->osd_mode) {
        ctx->osd_mode = (uint8_t)mode;
        ctx->display_dirty = true;
    }
    return EXT_RPC_OK;
}
/* Const function table lives in FLASH. No per-command allocation. */
static const ext_rpc_entry functions[] = {
    {EXT_FN_GET_INFO,       0, 0, 7, info},
    {EXT_FN_VGA_IO_READ8,   1, 1, 1, io_read},
    {EXT_FN_VGA_IO_WRITE8,  2, 2, 0, io_write},
    {EXT_FN_VBE_READ16,     1, 1, 2, dispi_read},
    {EXT_FN_VBE_WRITE16,    3, 3, 0, dispi_write},
    {EXT_FN_VGA_MEM_READ,   4, 4, EXT_RPC_PAYLOAD, mem_read},
    {EXT_FN_VGA_MEM_WRITE,  4, EXT_RPC_PAYLOAD, 0, mem_write},
    {EXT_FN_VGA_MEM_WRITE16,5, 5, 0, mem_write16},
    {EXT_FN_VGA_MEM_WRITE32,7, 7, 0, mem_write32},
    {EXT_FN_VRAM_RAW_READ,  4, 4, EXT_RPC_PAYLOAD, raw_read},
    {EXT_FN_VRAM_RAW_WRITE, 4, EXT_RPC_PAYLOAD, 0, raw_write},
    {EXT_FN_OSD_SCANOUT,    1, 1, 0, osd_scanout}
};
ext_rpc_status svga_rpc_dispatch(Ctx *ctx, const uint8_t *request, size_t request_len,
    uint8_t *reply, size_t reply_capacity, size_t *reply_len) {
    if (!ctx || !ctx->vga) {
        if (reply_len) *reply_len = 0;
        return EXT_RPC_BAD_ARGUMENT;
    }
    return ext_rpc_dispatch(functions, sizeof functions / sizeof functions[0], ctx,
                            request, request_len, reply, reply_capacity, reply_len);
}

/* No permanent buffers. Run with scanout blank, in the RPC context. */
bool svga_rpc_selftest(VGAState *vga) {
    Ctx ctx = {.vga = vga};
    uint8_t req[EXT_RPC_HEADER + 7], reply[EXT_RPC_FRAME];
    uint8_t *p = req + EXT_RPC_HEADER, *r = reply + EXT_RPC_HEADER;
    size_t n;
    const uint8_t tag = 0x34;
    ext_rpc_header(req, EXT_FN_GET_INFO, 0, tag, EXT_RPC_EXPECT, 0);
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != EXT_RPC_HEADER + 7 || reply[0] != EXT_FN_GET_INFO || reply[1] != 7 ||
        reply[2] != tag || reply[3] != EXT_RPC_RESPONSE ||
        r[0] != EXT_RPC_VERSION || ext_get16(r + 2) != SVGA_VRAM_BYTES / 1024u) return false;
    ext_rpc_header(req, EXT_FN_VBE_WRITE16, 3, tag, 0, 0);
    p[0] = 0; ext_put16(p + 1, VBE_DISPI_INDEX_VIDEO_MEMORY_64K);
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 3, NULL, 0, &n) != EXT_RPC_OK || n || ctx.display_dirty)
        return false;
    ext_rpc_header(req, EXT_FN_VBE_READ16, 1, tag, EXT_RPC_EXPECT, 0);
    p[0] = 1;
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 1, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != EXT_RPC_HEADER + 2 || ext_get16(r) != 8) return false;
    ext_rpc_header(req, EXT_FN_VGA_IO_WRITE8, 2, tag, EXT_RPC_EXPECT, 0);
    p[0] = 0x3c6 - EXT_VGA_PORT_BASE; p[1] = 0x5a;
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 2, reply, sizeof reply, &n) != EXT_RPC_OK || n != EXT_RPC_HEADER)
        return false;
    ext_rpc_header(req, EXT_FN_VGA_IO_READ8, 1, tag, EXT_RPC_EXPECT, 0);
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 1, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != EXT_RPC_HEADER + 1 || r[0] != 0x5a) return false;
    // Reset text mode has B8000 odd/even mapping; enable planes 0 and 1.
    vga_ioport_write(vga, 0x3c4, 2); vga_ioport_write(vga, 0x3c5, 3);
    ext_rpc_header(req, EXT_FN_VGA_MEM_WRITE, 5, tag, 0, 0);
    ext_put24(p, 0x18000); p[3] = 'R'; p[4] = 0x1f;
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 5, NULL, 0, &n) != EXT_RPC_OK || n) return false;
    ext_rpc_header(req, EXT_FN_VGA_MEM_READ, 4, tag, EXT_RPC_EXPECT, 0);
    p[3] = 2;
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 4, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != EXT_RPC_HEADER + 2 || r[0] != 'R' || r[1] != 0x1f) return false;
    /* A physical address beyond legacy VGA: no bank or plane setup. */
    ext_rpc_header(req, EXT_FN_VRAM_RAW_WRITE, 7, tag, EXT_RPC_EXPECT, 0);
    ext_put24(p, 0x40000u); ext_put32(p + 3, 0x1234abcd);
    if (svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 7, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != EXT_RPC_HEADER) return false;
    ext_rpc_header(req, EXT_FN_VRAM_RAW_READ, 4, tag, EXT_RPC_EXPECT, 0);
    p[3] = 4;
    return svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 4, reply, sizeof reply, &n) == EXT_RPC_OK &&
           n == EXT_RPC_HEADER + 4 && ext_get32(r) == 0x1234abcd;
}
