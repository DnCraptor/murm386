/* Protocol/service unit test with a mock VGA backend. Real VGAState is
 * exercised separately by svga_rpc_selftest() on the device.
 * cc -std=c11 -O2 -Wall -Wextra -Werror -Isrc -Icoprocessor \
 *   coprocessor/ext_rpc.c coprocessor/svga_rpc.c coprocessor/svga_vram.c \
 *   coprocessor/tests/test_svga_rpc.c -o test_svga_rpc
 */
#include "../svga_rpc.h"
#include "../svga_vram.h"
#include "vga.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static VGAState device;
static uint8_t aperture[0x20000], ports[0x30];
static uint8_t main_vram[SVGA_VRAM_SRAM_BYTES], tail_vram[SVGA_VRAM_TAIL_BYTES];
static uint16_t vbe_index, vbe_regs[11] = {[10] = 8};
static unsigned reads, writes, wide_writes, read_spans;
static bool direct;
static uint8_t req[EXT_RPC_FRAME], reply[EXT_RPC_FRAME];
static size_t reply_len;
static svga_rpc_context ctx = {.vga = &device};

void vga_ioport_write(VGAState *s, uint32_t port, uint32_t val) {
    assert(s == &device); ++writes; ports[port - 0x3b0] = val;
}
uint32_t vga_ioport_read(VGAState *s, uint32_t port) {
    assert(s == &device); ++reads; return ports[port - 0x3b0];
}
void vbe_write(VGAState *s, uint32_t off, uint32_t val) {
    assert(s == &device); ++writes;
    if (!off) vbe_index = val; else if (vbe_index < 11) vbe_regs[vbe_index] = val;
}
uint32_t vbe_read(VGAState *s, uint32_t off) {
    assert(s == &device); ++reads;
    return !off ? vbe_index : vbe_index < 11 ? vbe_regs[vbe_index] : 0;
}
uint8_t vga_mem_read(VGAState *s, uint32_t addr) {
    assert(s == &device && addr < sizeof aperture); ++reads; return aperture[addr];
}
void vga_mem_write(VGAState *s, uint32_t addr, uint8_t val) {
    assert(s == &device && addr < sizeof aperture); ++writes; aperture[addr] = val;
}
void vga_mem_write16(VGAState *s, uint32_t addr, uint16_t val) {
    ++wide_writes; vga_mem_write(s, addr, val); vga_mem_write(s, addr + 1, val >> 8);
}
void vga_mem_write32(VGAState *s, uint32_t addr, uint32_t val) {
    ++wide_writes;
    for (unsigned i = 0; i < 4; ++i) vga_mem_write(s, addr + i, val >> (8 * i));
}
uint8_t *vga_chain4_write_span(VGAState *s, uint32_t addr, uint32_t len) {
    assert(s == &device && addr < sizeof aperture && len <= sizeof aperture - addr);
    return direct ? aperture + addr : NULL;
}
const uint8_t *vga_chain4_read_span(VGAState *s, uint32_t addr, uint32_t len) {
    assert(s == &device && addr < sizeof aperture && len <= sizeof aperture - addr);
    ++read_spans;
    return direct ? aperture + addr : NULL;
}
static ext_rpc_status call(uint8_t fn, unsigned len, unsigned flags) {
    ext_rpc_header(req, fn, len, 0xcd, flags, 0);
    memset(reply, 0x99, sizeof reply);
    ext_rpc_status st = svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + len,
                                          reply, sizeof reply, &reply_len);
    if (flags == EXT_RPC_EXPECT) {
        assert(reply_len >= EXT_RPC_HEADER && reply_len <= sizeof reply);
        assert(reply[0] == fn && reply[2] == 0xcd);
        assert(reply[1] == reply_len - EXT_RPC_HEADER);
        assert(reply[3] == (EXT_RPC_RESPONSE | (st << EXT_RPC_STATUS_SHIFT)));
        if (st != EXT_RPC_OK) assert(reply_len == EXT_RPC_HEADER);
    } else assert(reply_len == 0);
    return st;
}
int main(void) {
    uint8_t *p = req + EXT_RPC_HEADER, *r = reply + EXT_RPC_HEADER;
    assert(sizeof req == 132);
    svga_vram_init(main_vram, NULL);
    assert(svga_rpc_selftest(&device));
    assert(call(EXT_FN_GET_INFO, 0, EXT_RPC_EXPECT) == EXT_RPC_OK);
    assert(r[0] == EXT_RPC_VERSION && r[1] == EXT_RPC_PAYLOAD);
    assert(ext_get16(r + 2) == SVGA_VRAM_BYTES / 1024u);
    assert(ext_get16(r + 4) == SVGA_VRAM_SRAM_BYTES / 1024u);
    assert(r[6] == (EXT_CAP_SVGA | EXT_CAP_OSD_SCANOUT));
    svga_vram_init(main_vram, tail_vram);
    assert(call(EXT_FN_GET_INFO, 0, EXT_RPC_EXPECT) == EXT_RPC_OK);
    assert(r[6] == (EXT_CAP_SVGA | EXT_CAP_VRAM_TAIL | EXT_CAP_OSD_SCANOUT));
    ctx.output_800x600 = true;
    assert(call(EXT_FN_GET_INFO, 0, EXT_RPC_EXPECT) == EXT_RPC_OK);
    assert(r[6] == (EXT_CAP_SVGA | EXT_CAP_VRAM_TAIL | EXT_CAP_800X600 | EXT_CAP_OSD_SCANOUT));
    ctx.output_800x600 = false;
    /* No guest register, aperture or physical backing changes by the
     * override command. Test all transitions, including repeats. */
    unsigned before_reads = reads, before_writes = writes;
    memset(main_vram, 0x5a, EXT_OSD_LEASE_BYTES);
    for (unsigned from = EXT_OSD_GUEST; from <= EXT_OSD_TEXT; ++from) {
        for (unsigned to = EXT_OSD_GUEST; to <= EXT_OSD_TEXT + 1; ++to) {
            ctx.osd_mode = (uint8_t)from;
            ctx.display_dirty = false;
            p[0] = (uint8_t)to;
            bool valid = to <= EXT_OSD_TEXT &&
                         (from == to || from == EXT_OSD_BLANK || to == EXT_OSD_BLANK);
            assert(call(EXT_FN_OSD_SCANOUT, 1, EXT_RPC_EXPECT) ==
                   (valid ? EXT_RPC_OK : EXT_RPC_BAD_ARGUMENT));
            assert(ctx.osd_mode == (valid ? to : from));
            assert(ctx.display_dirty == (valid && from != to));
        }
    }
    assert(call(EXT_FN_OSD_SCANOUT, 0, EXT_RPC_EXPECT) == EXT_RPC_BAD_LENGTH);
    assert(call(EXT_FN_OSD_SCANOUT, 2, EXT_RPC_EXPECT) == EXT_RPC_BAD_LENGTH);
    assert(reads == before_reads && writes == before_writes);
    for (unsigned i = 0; i < EXT_OSD_LEASE_BYTES; ++i) assert(main_vram[i] == 0x5a);
    ctx.osd_mode = EXT_OSD_GUEST;
    ctx.display_dirty = false;
    assert(call(0xff, 0, EXT_RPC_EXPECT) == EXT_RPC_NO_FUNCTION);
    assert(call(0xff, 0, 0) == EXT_RPC_NO_FUNCTION);
    assert(call(EXT_FN_GET_INFO, 1, EXT_RPC_EXPECT) == EXT_RPC_BAD_LENGTH);
    unsigned old = reads;
    p[0] = 0x3c6 - EXT_VGA_PORT_BASE;
    assert(call(EXT_FN_VGA_IO_READ8, 1, 0) == EXT_RPC_REPLY_REQUIRED && reads == old);
    ext_rpc_header(req, EXT_FN_VGA_IO_READ8, 1, 7, EXT_RPC_EXPECT, 0);
    assert(svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 1, reply, EXT_RPC_HEADER, &reply_len) == EXT_RPC_NO_SPACE);
    assert(!reply_len && reads == old);
    for (unsigned len = 0; len < EXT_RPC_HEADER + 1; ++len) {
        assert(svga_rpc_dispatch(&ctx, req, len, reply, sizeof reply, &reply_len) == EXT_RPC_BAD_FRAME);
        assert(!reply_len && reads == old);
    }
    for (unsigned control = 2; control < 256; ++control) {
        req[3] = control;
        assert(svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 1, reply, sizeof reply, &reply_len) == EXT_RPC_BAD_FRAME);
        assert(!reply_len && reads == old);
    }
    req[3] = EXT_RPC_EXPECT;
    for (unsigned len = 0; len < 256; ++len) {
        if (len == 1) continue;
        req[1] = len;
        assert(svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER + 1, reply, sizeof reply, &reply_len) == EXT_RPC_BAD_FRAME);
        assert(!reply_len && reads == old);
    }
    p[0] = EXT_VGA_PORT_COUNT;
    assert(call(EXT_FN_VGA_IO_READ8, 1, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT);
    assert(reads == old);
    p[0] = 2;
    assert(call(EXT_FN_VBE_READ16, 1, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT);
    assert(reads == old);
    for (unsigned tag = 0; tag < 256; ++tag) {
        ext_rpc_header(req, EXT_FN_GET_INFO, 0, tag, EXT_RPC_EXPECT, 0);
        assert(svga_rpc_dispatch(&ctx, req, EXT_RPC_HEADER, reply, sizeof reply, &reply_len) == EXT_RPC_OK);
        assert(reply[2] == tag);
    }
    for (unsigned fast = 0; fast < 2; ++fast) {
        direct = fast != 0; old = writes;
        ext_put24(p, 0x1234);
        for (unsigned i = 0; i < 125; ++i) p[3 + i] = i ^ 0xa5;
        assert(call(EXT_FN_VGA_MEM_WRITE, 128, fast ? EXT_RPC_EXPECT : 0) == EXT_RPC_OK);
        assert(writes - old == (fast ? 0 : 125));
        unsigned before = reads, spans = read_spans;
        p[3] = 128;
        assert(call(EXT_FN_VGA_MEM_READ, 4, EXT_RPC_EXPECT) == EXT_RPC_OK);
        assert(read_spans == spans + 1 && reads - before == (fast ? 0 : 128));
        assert(reply_len == EXT_RPC_FRAME);
        for (unsigned i = 0; i < 125; ++i) assert(r[i] == (i ^ 0xa5));
        for (unsigned i = 0; i < 3; ++i) assert(r[125+i] == aperture[0x1234+125+i]);
    }
    ext_put24(p, 0x1fffe); p[3] = 3;
    old = reads;
    assert(call(EXT_FN_VGA_MEM_READ, 4, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT && reads == old);
    p[3] = 0;
    assert(call(EXT_FN_VGA_MEM_READ, 4, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT);
    p[3] = 129;
    assert(call(EXT_FN_VGA_MEM_READ, 4, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT);
    old = writes;
    assert(call(EXT_FN_VGA_MEM_WRITE, 6, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT && writes == old);
    ext_put24(p, 0xffffff);
    assert(call(EXT_FN_VGA_MEM_WRITE32, 7, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT);
    ext_put24(p, 0x20000);
    assert(call(EXT_FN_VGA_MEM_WRITE32, 7, EXT_RPC_EXPECT) == EXT_RPC_BAD_ARGUMENT);
    ext_put24(p, 0x1fffc); ext_put32(p + 3, 0x78563412);
    assert(call(EXT_FN_VGA_MEM_WRITE32, 7, 0) == EXT_RPC_OK);
    assert(wide_writes == 1 && ext_get32(aperture + 0x1fffc) == 0x78563412);
    ext_put24(p, 0x1fffe); ext_put16(p + 3, 0x1122);
    assert(call(EXT_FN_VGA_MEM_WRITE16, 5, EXT_RPC_EXPECT) == EXT_RPC_OK);
    assert(wide_writes == 2 && ext_get16(aperture + 0x1fffe) == 0x1122);
    p[3] = 2;
    assert(call(EXT_FN_VGA_MEM_READ, 4, EXT_RPC_EXPECT) == EXT_RPC_OK);
    assert(reply_len == EXT_RPC_HEADER + 2 && ext_get16(r) == 0x1122);
    /* Cross the physical SRAM/tail boundary with and without PSRAM. */
    unsigned reads_before=reads, writes_before=writes;
    ctx.display_dirty=false;
    for (unsigned present=0;present<2;++present) {
        svga_vram_init(main_vram, present?tail_vram:NULL);
        ext_put24(p, SVGA_VRAM_SRAM_BYTES-3u);
        for (unsigned i=0;i<125;++i) p[3+i]=(uint8_t)(i+1u);
        assert(call(EXT_FN_VRAM_RAW_WRITE,128,EXT_RPC_EXPECT)==EXT_RPC_OK);
        p[3]=125;
        assert(call(EXT_FN_VRAM_RAW_READ,4,EXT_RPC_EXPECT)==EXT_RPC_OK);
        for (unsigned i=0;i<125;++i)
            assert(r[i]==(present||i<3 ? i+1u : 255u));
    }
    tail_vram[SVGA_VRAM_TAIL_BYTES-1]=0x5a;
    ext_put24(p, SVGA_VRAM_BYTES-1u); p[3]=2; p[4]=0;
    assert(call(EXT_FN_VRAM_RAW_WRITE,5,EXT_RPC_EXPECT)==EXT_RPC_BAD_ARGUMENT);
    assert(tail_vram[SVGA_VRAM_TAIL_BYTES-1]==0x5a);
    assert(call(EXT_FN_VRAM_RAW_READ,4,EXT_RPC_EXPECT)==EXT_RPC_BAD_ARGUMENT);
    p[3]=0;
    assert(call(EXT_FN_VRAM_RAW_READ,4,EXT_RPC_EXPECT)==EXT_RPC_BAD_ARGUMENT);
    p[3]=129;
    assert(call(EXT_FN_VRAM_RAW_READ,4,EXT_RPC_EXPECT)==EXT_RPC_BAD_ARGUMENT);
    ext_put24(p,0xffffffu); p[3]=1;
    assert(call(EXT_FN_VRAM_RAW_WRITE,4,EXT_RPC_EXPECT)==EXT_RPC_BAD_ARGUMENT);
    assert(call(EXT_FN_VRAM_RAW_READ,4,EXT_RPC_EXPECT)==EXT_RPC_BAD_ARGUMENT);
    assert(reads==reads_before && writes==writes_before && !ctx.display_dirty);
    puts("EXT RPC v2 tests PASS"); return 0;
}
