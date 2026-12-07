#include "pico/stdlib.h"
#include "board_config.h"
#include "ext_sio.h"
#include "ext_wire.h"
#include "svga_rpc.h"
#include "vga.h"

static ext_wire_buffers buffers;
static const ext_wire_io io = {ext_sio_send, ext_sio_receive};
static uint8_t tag;
static unsigned code;
static uint8_t *const p = buffers.request + EXT_RPC_HEADER;
static const uint8_t *const r = buffers.reply + EXT_RPC_HEADER;

/* Keep the proven discovery handshake before every RPC. No automatic
 * retry of an individual write after a lost reply. */
static bool call(uint8_t fn, unsigned len, bool expect, unsigned result_len) {
    ext_level_result level = ext_sio_probe_host();
    code = level == EXT_LEVEL_NONE ? 1u : 2u;
    if (level != EXT_LEVEL_OK) return false;
    code = 3;
    if (!ext_wire_hello(&io, NULL)) return false;
    code = 4;
    size_t n;
    ext_rpc_header(buffers.request, fn, len, ++tag, expect ? EXT_RPC_EXPECT : 0, 0);
    return ext_wire_host(&io, NULL, &buffers, EXT_RPC_HEADER + len, &n) &&
        (expect ? n == EXT_RPC_HEADER + result_len && buffers.reply[3] == EXT_RPC_RESPONSE : n == 0);
}
static bool io_write(unsigned port, uint8_t val) {
    p[0] = port - EXT_VGA_PORT_BASE; p[1] = val;
    return call(EXT_FN_VGA_IO_WRITE8, 2, true, 0);
}
static bool io_check(unsigned port, uint8_t val) {
    p[0] = port - EXT_VGA_PORT_BASE;
    if (!call(EXT_FN_VGA_IO_READ8, 1, true, 1)) return false;
    if (r[0] != val) { code = 5; return false; }
    return true;
}
static bool vbe_port_write(unsigned port, uint16_t value) {
    p[0] = port; ext_put16(p + 1, value);
    return call(EXT_FN_VBE_WRITE16, 3, true, 0);
}
static bool dispi(unsigned index, uint16_t value) {
    return vbe_port_write(0, index) && vbe_port_write(1, value);
}
static bool dispi_check(unsigned index, uint16_t value) {
    if (!vbe_port_write(0, index)) return false;
    p[0] = 1;
    if (!call(EXT_FN_VBE_READ16, 1, true, 2)) return false;
    if (ext_get16(r) != value) { code = 5; return false; }
    return true;
}
static bool dac(unsigned index, uint8_t red, uint8_t green, uint8_t blue) {
    return io_write(0x3c8, index) && io_write(0x3c9, red) &&
        io_write(0x3c9, green) && io_write(0x3c9, blue);
}
static bool read_mem(uint32_t addr, unsigned count) {
    ext_put24(p, addr); p[3] = count;
    return call(EXT_FN_VGA_MEM_READ, 4, true, count);
}
static bool write16(uint32_t addr, uint16_t value) {
    ext_put24(p, addr); ext_put16(p + 3, value);
    return call(EXT_FN_VGA_MEM_WRITE16, 5, true, 0);
}
static bool write32(uint32_t addr, uint32_t value) {
    ext_put24(p, addr); ext_put32(p + 3, value);
    return call(EXT_FN_VGA_MEM_WRITE32, 7, true, 0);
}
static uint8_t stripe(unsigned x) { return (x & 8u) ? 12 : 15; }

static bool exercise(bool green) {
    if (!call(EXT_FN_GET_INFO, 0, true, 7)) return false;
    const unsigned sram_kib = ext_get16(r + 4);
    const bool tail = (r[6] & EXT_CAP_VRAM_TAIL) != 0;
    if (r[0] != EXT_RPC_VERSION || r[1] != EXT_RPC_PAYLOAD ||
        ext_get16(r + 2) != 512 || sram_kib <= 448 || sram_kib > 512 ||
        !(r[6] & EXT_CAP_SVGA)) return false;

    // Re-establish the entire mode each round, including after either reset.
    if (!dispi_check(VBE_DISPI_INDEX_VIDEO_MEMORY_64K, 8) ||
        !dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED | VBE_DISPI_NOCLEARMEM) ||
        !dispi(VBE_DISPI_INDEX_XRES, 320) || !dispi(VBE_DISPI_INDEX_YRES, 200) ||
        !dispi(VBE_DISPI_INDEX_BPP, 8) || !dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_ENABLED) ||
        !dispi_check(VBE_DISPI_INDEX_XRES, 320) || !dispi_check(VBE_DISPI_INDEX_YRES, 200) ||
        !dispi_check(VBE_DISPI_INDEX_BPP, 8) || !dispi(VBE_DISPI_INDEX_BANK, 0) ||
        !io_write(0x3c6, 0x5a) || !io_check(0x3c6, 0x5a) || !io_write(0x3c6, 0xff) ||
        !dac(0, 0, green ? 40 : 0, green ? 0 : 40) ||
        !dac(12, 63, 0, 0) || !dac(15, 63, 63, 63)) return false;

    // Eight rows of a visible stripe, max-size write payload. The first
    // write has no RPC reply, but the existing wire status still confirms it.
    const uint32_t base = 96u * 320u + 96u;
    for (unsigned y = 0; y < 8; ++y) {
        ext_put24(p, base + y * 320u);
        for (unsigned x = 0; x < EXT_RPC_PAYLOAD - 3; ++x) p[3 + x] = stripe(x);
        if (!call(EXT_FN_VGA_MEM_WRITE, EXT_RPC_PAYLOAD, y != 0, 0)) return false;
    }
    if (!read_mem(base, EXT_RPC_PAYLOAD)) return false;
    for (unsigned x = 0; x < EXT_RPC_PAYLOAD; ++x) {
        if (r[x] != (x < EXT_RPC_PAYLOAD - 3 ? stripe(x) : 0)) { code = 6; return false; }
    }
    // Test wide writes beyond the visible 64000 bytes, still in bank 0.
    // VBE clears only the visible frame, so initialise the guard bytes first.
    const uint32_t probe = 320u * 200u;
    ext_put24(p, probe);
    for (unsigned i = 0; i < 12; ++i) p[3 + i] = 0xa5;
    if (!call(EXT_FN_VGA_MEM_WRITE, 3 + 12, true, 0) ||
        !write16(probe, 0x0c0f) || !write32(probe + 4, 0x0f0c0f0c) ||
        !read_mem(probe, 12)) return false;
    if (ext_get16(r) != 0x0c0f || ext_get16(r + 2) != 0xa5a5 ||
        ext_get32(r + 4) != 0x0f0c0f0c ||
        ext_get32(r + 8) != 0xa5a5a5a5u) { code = 6; return false; }

    // Probe across the actual SRAM/PSRAM split reported by GET_INFO.
    // The visible 320x200 frame is wholly in bank zero.
    if (sram_kib < 512) {
        uint32_t split = (sram_kib - 448u) * 1024u;
        if (!dispi(VBE_DISPI_INDEX_BANK, 7) || !dispi_check(VBE_DISPI_INDEX_BANK, 7) ||
            !write32(split - 2, 0x12345678u) || !read_mem(split - 2, 4)) return false;
        if (ext_get32(r) != (tail ? 0x12345678u : 0xffff5678u)) { code = 6; return false; }
        if (!dispi(VBE_DISPI_INDEX_BANK, 0) || !read_mem(base, 1)) return false;
        if (r[0] != stripe(0)) { code = 6; return false; }
    }
    return true;
}

int main(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, 1);
    busy_wait_us_32(300000);
    if (!ext_sio_init()) for (;;) ext_sio_led(4);
    bool green = false;
    for (;;) {
        if (exercise(green)) { code = 0; green = !green; }
        ext_sio_idle();
        // Keep the complete result visible before starting the next round.
        uint32_t start = time_us_32();
        do {
            ext_sio_led(code);
            busy_wait_us_32(1000);
        } while ((uint32_t)(time_us_32() - start) < 2000000u);
    }
}
