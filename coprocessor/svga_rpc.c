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
    UNUSED(opaque); UNUSED(in); UNUSED(len);
    ext_put16(out, EXT_RPC_VERSION); ext_put16(out + 2, EXT_RPC_PAYLOAD);
    ext_put32(out + 4, SVGA_VRAM_BYTES);
    ext_put32(out + 8, SVGA_VRAM_SRAM_BYTES);
    ext_put32(out + 12, EXT_CAP_SVGA | (svga_vram_has_tail() ? EXT_CAP_VRAM_TAIL : 0));
    *n = 16; return EXT_RPC_OK;
}
static bool vga_port(unsigned port) { return port >= 0x3b0 && port <= 0x3df; }
HANDLER(io_read) {
    UNUSED(len); unsigned port = ext_get16(in);
    if (!vga_port(port)) return EXT_RPC_BAD_ARGUMENT;
    out[0] = (uint8_t)vga_ioport_read(((Ctx *)opaque)->vga, port);
    *n = 1; return EXT_RPC_OK;
}
HANDLER(io_write) {
    UNUSED(len); UNUSED(out); UNUSED(n); Ctx *ctx = opaque;
    unsigned port = ext_get16(in);
    if (!vga_port(port)) return EXT_RPC_BAD_ARGUMENT;
    vga_ioport_write(ctx->vga, port, in[2]);
    ctx->display_dirty = true; return EXT_RPC_OK;
}
HANDLER(dispi_read) {
    UNUSED(len); unsigned port = ext_get16(in);
    if (port != 0x1ce && port != 0x1cf) return EXT_RPC_BAD_ARGUMENT;
    ext_put16(out, (uint16_t)vbe_read(((Ctx *)opaque)->vga, port - 0x1ce));
    *n = 2; return EXT_RPC_OK;
}
HANDLER(dispi_write) {
    UNUSED(len); UNUSED(out); UNUSED(n); Ctx *ctx = opaque;
    unsigned port = ext_get16(in);
    if (port != 0x1ce && port != 0x1cf) return EXT_RPC_BAD_ARGUMENT;
    vbe_write(ctx->vga, port - 0x1ce, ext_get16(in + 2));
    ctx->display_dirty = true; return EXT_RPC_OK;
}
static bool range_ok(uint32_t addr, size_t count) {
    return count && addr < APERTURE && count <= APERTURE - addr;
}
HANDLER(mem_read) {
    UNUSED(len); uint32_t addr = ext_get32(in); unsigned count = ext_get16(in + 4);
    if (count > EXT_RPC_PAYLOAD || !range_ok(addr, count)) return EXT_RPC_BAD_ARGUMENT;
    for (unsigned i = 0; i < count; ++i)
        out[i] = vga_mem_read(((Ctx *)opaque)->vga, addr + i);
    *n = count; return EXT_RPC_OK;
}
HANDLER(mem_write) {
    UNUSED(out); UNUSED(n); VGAState *s = ((Ctx *)opaque)->vga;
    uint32_t addr = ext_get32(in); size_t count = len - 4;
    if (!range_ok(addr, count)) return EXT_RPC_BAD_ARGUMENT;
    /* Fast only when the existing VGA helper guarantees a contiguous
     * all-planes-enabled chain4 aperture. Otherwise preserve latch semantics. */
    uint8_t *span = vga_chain4_write_span(s, addr, count);
    if (span) murm_native_memcpy(span, in + 4, count);
    else for (size_t i = 0; i < count; ++i) vga_mem_write(s, addr + i, in[4 + i]);
    return EXT_RPC_OK;
}
HANDLER(mem_write16) {
    UNUSED(len); UNUSED(out); UNUSED(n); uint32_t addr = ext_get32(in);
    if (!range_ok(addr, 2)) return EXT_RPC_BAD_ARGUMENT;
    vga_mem_write16(((Ctx *)opaque)->vga, addr, ext_get16(in + 4)); return EXT_RPC_OK;
}
HANDLER(mem_write32) {
    UNUSED(len); UNUSED(out); UNUSED(n); uint32_t addr = ext_get32(in);
    if (!range_ok(addr, 4)) return EXT_RPC_BAD_ARGUMENT;
    vga_mem_write32(((Ctx *)opaque)->vga, addr, ext_get32(in + 4)); return EXT_RPC_OK;
}
/* Const function table lives in FLASH. No per-command allocation. */
static const ext_rpc_entry functions[] = {
    {EXT_FN_GET_INFO,       0, 0, 16, info},
    {EXT_FN_VGA_IO_READ8,   2, 2, 1, io_read},
    {EXT_FN_VGA_IO_WRITE8,  3, 3, 0, io_write},
    {EXT_FN_VBE_READ16,     2, 2, 2, dispi_read},
    {EXT_FN_VBE_WRITE16,    4, 4, 0, dispi_write},
    {EXT_FN_VGA_MEM_READ,   6, 6, EXT_RPC_PAYLOAD, mem_read},
    {EXT_FN_VGA_MEM_WRITE,  5, EXT_RPC_PAYLOAD, 0, mem_write},
    {EXT_FN_VGA_MEM_WRITE16,6, 6, 0, mem_write16},
    {EXT_FN_VGA_MEM_WRITE32,8, 8, 0, mem_write32}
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

/* No permanent buffers. Run before video DMA is started. */
bool svga_rpc_selftest(VGAState *vga) {
    Ctx ctx = {vga, false};
    uint8_t req[EXT_RPC_HEADER + 8], reply[EXT_RPC_FRAME];
    size_t n;
    const uint16_t tag = 0x1234;
    ext_rpc_header(req, EXT_FN_GET_INFO, 0, tag, EXT_RPC_EXPECT, 0);
    if (svga_rpc_dispatch(&ctx, req, 8, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != 24 || ext_get16(reply) != EXT_FN_GET_INFO || ext_get16(reply + 2) != 16 ||
        ext_get16(reply + 4) != tag || reply[6] != EXT_RPC_RESPONSE || reply[7] ||
        ext_get32(reply + 12) != SVGA_VRAM_BYTES) return false;
    ext_rpc_header(req, EXT_FN_VBE_WRITE16, 4, tag, 0, 0);
    ext_put16(req + 8, 0x1ce); ext_put16(req + 10, VBE_DISPI_INDEX_VIDEO_MEMORY_64K);
    if (svga_rpc_dispatch(&ctx, req, 12, NULL, 0, &n) != EXT_RPC_OK || n || !ctx.display_dirty)
        return false;
    ext_rpc_header(req, EXT_FN_VBE_READ16, 2, tag, EXT_RPC_EXPECT, 0);
    ext_put16(req + 8, 0x1cf);
    if (svga_rpc_dispatch(&ctx, req, 10, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != 10 || ext_get16(reply + 8) != 8) return false;
    ext_rpc_header(req, EXT_FN_VGA_IO_WRITE8, 3, tag, EXT_RPC_EXPECT, 0);
    ext_put16(req + 8, 0x3c6); req[10] = 0x5a;
    if (svga_rpc_dispatch(&ctx, req, 11, reply, sizeof reply, &n) != EXT_RPC_OK || n != 8)
        return false;
    ext_rpc_header(req, EXT_FN_VGA_IO_READ8, 2, tag, EXT_RPC_EXPECT, 0);
    if (svga_rpc_dispatch(&ctx, req, 10, reply, sizeof reply, &n) != EXT_RPC_OK ||
        n != 9 || reply[8] != 0x5a) return false;
    // Reset text mode has B8000 odd/even mapping; enable planes 0 and 1.
    vga_ioport_write(vga, 0x3c4, 2); vga_ioport_write(vga, 0x3c5, 3);
    ext_rpc_header(req, EXT_FN_VGA_MEM_WRITE, 6, tag, 0, 0);
    ext_put32(req + 8, 0x18000); req[12] = 'R'; req[13] = 0x1f;
    if (svga_rpc_dispatch(&ctx, req, 14, NULL, 0, &n) != EXT_RPC_OK || n) return false;
    ext_rpc_header(req, EXT_FN_VGA_MEM_READ, 6, tag, EXT_RPC_EXPECT, 0);
    ext_put16(req + 12, 2);
    return svga_rpc_dispatch(&ctx, req, 14, reply, sizeof reply, &n) == EXT_RPC_OK &&
           n == 10 && reply[8] == 'R' && reply[9] == 0x1f;
}
