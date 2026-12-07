#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/vreg.h"
#include "board_config.h"
#include "ext_sio.h"
#include "ext_wire.h"
#include "ext_rate_search.h"
#include "svga_rpc.h"
#include "vga.h"
#include <stdio.h>
#include <string.h>

static ext_wire_buffers buffers;
static const ext_wire_io io = {ext_sio_send, ext_sio_receive};
static uint8_t tag;
static unsigned code;
#ifndef RPC_FIXED_BOD
static uint8_t h2s_period = EXT_WIRE_BASE_BIT_US, s2h_period = EXT_WIRE_BASE_BIT_US;
#endif
static uint32_t payload_bytes, rate_errors;
static bool rate_trial_started;
static uint8_t *const p = buffers.request + EXT_RPC_HEADER;
static const uint8_t *const r = buffers.reply + EXT_RPC_HEADER;

/* Discovery and rate negotiation run once per session. */
static bool open_link(void) {
    rate_trial_started = false;
    ext_level_result level = ext_sio_probe_host();
    code = level == EXT_LEVEL_NONE ? 1u : 2u;
    if (level != EXT_LEVEL_OK) return false;
    code = 3;
#ifdef RPC_FIXED_BOD
    // Both peers already know the baud. Do HELLO/READY directly in PIO;
    // no SIO serial exchange, rate packet, or adaptive search.
    rate_trial_started = true;
    return ext_sio_set_baud(RPC_FIXED_BOD, RPC_FIXED_BOD) && ext_wire_hello(&io, NULL);
#else
    if (!ext_wire_hello(&io, NULL)) return false;
    code = 4;
    if (!ext_wire_rate_host(&io, NULL, h2s_period, s2h_period)) return false;
    // Only a confirmed rate echo enters the trial. Discovery failures
    // are not evidence that this candidate is too fast.
    rate_trial_started = true;
    return ext_sio_set_rate(h2s_period, s2h_period);
#endif
}
/* No automatic retry of an individual write after a lost reply. */
static bool call(uint8_t fn, unsigned len, bool expect, unsigned result_len) {
    code = 4;
    size_t n;
    ext_rpc_header(buffers.request, fn, len, ++tag, expect ? EXT_RPC_EXPECT : 0, 0);
    bool ok = ext_wire_host(&io, NULL, &buffers, EXT_RPC_HEADER + len, &n) &&
        (expect ? n == EXT_RPC_HEADER + result_len && buffers.reply[3] == EXT_RPC_RESPONSE : n == 0);
    if (ok) payload_bytes += len + result_len;
    return ok;
}

#ifndef RPC_FIXED_BOD
/* Start at the fastest PIO candidate, descend only the
 * coordinate being tested. The other direction stays at a verified rate.
 * Failed training commands are safe to retry: ECHO has no side effects. */
static const uint8_t periods[] = {
    EXT_WIRE_63M, EXT_WIRE_60M, EXT_WIRE_56M, EXT_WIRE_48M,
    EXT_WIRE_42M, EXT_WIRE_36M, EXT_WIRE_32M, EXT_WIRE_28M,
    EXT_WIRE_24M, EXT_WIRE_20M, EXT_WIRE_18M,
    EXT_WIRE_16M, EXT_WIRE_12M, EXT_WIRE_8M, EXT_WIRE_6M,
    EXT_WIRE_4M, EXT_WIRE_2M, EXT_WIRE_1M,
    2, 3, 4, 5, 6, 8, 10, 12, 16, 24, 32, 48, 64, 104
};
#endif
static uint8_t training_byte(unsigned pattern, unsigned i) {
    if (pattern == 0) return (i & 1u) ? 0xff : 0;
    if (pattern == 1) return (i & 1u) ? 0x55 : 0xaa;
    return (uint8_t)(i * 73u + 19u);
}
static bool echo(unsigned pattern) {
    for (unsigned i = 0; i < EXT_RPC_PAYLOAD; ++i) p[i] = training_byte(pattern, i);
    if (!call(EXT_WIRE_TEST_ECHO, EXT_RPC_PAYLOAD, true, EXT_RPC_PAYLOAD)) return false;
    for (unsigned i = 0; i < EXT_RPC_PAYLOAD; ++i)
        if (r[i] != training_byte(pattern, i)) return false;
    return true;
}
#ifndef RPC_FIXED_BOD
static unsigned first_candidate(void) {
    // Both SMs need eight cycles/bit; SLAVE is fixed at 504 MHz.
    uint32_t ceiling = clock_get_hz(clk_sys) / 8u;
    if (ceiling > 63000000u) ceiling = 63000000u;
    unsigned first = 0;
    while (first < sizeof periods && ext_wire_baud(periods[first]) > ceiling) ++first;
    return first;
}
#endif
static bool measure_echo(uint32_t *bps) {
    const unsigned rounds = 64;
    uint32_t start = time_us_32();
    for (unsigned i = 0; i < rounds; ++i)
        if (!echo(i % 3u)) return false;
    uint32_t elapsed = time_us_32() - start;
    *bps = elapsed ? (uint32_t)((uint64_t)rounds * 2u * EXT_RPC_PAYLOAD * 1000000u / elapsed) : 0;
    return true;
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

/* Host-generated 5x7 text in the indexed framebuffer; no extra slave
 * font or buffer. All pixels go through the ordinary VGA_MEM_WRITE RPC. */
static uint8_t glyph(char c, unsigned col) {
    static const char chars[] = "0123456789HS>BDRPC/EO";
    static const uint8_t font[][5] = {
        {0x3e,0x51,0x49,0x45,0x3e}, {0,0x42,0x7f,0x40,0},
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4b,0x31},
        {0x18,0x14,0x12,0x7f,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3c,0x4a,0x49,0x49,0x30}, {1,0x71,9,5,3},
        {0x36,0x49,0x49,0x49,0x36}, {6,0x49,0x49,0x29,0x1e},
        {0x7f,8,8,8,0x7f}, {0x46,0x49,0x49,0x49,0x31},
        {0,0x41,0x22,0x14,8}, {0x7f,0x49,0x49,0x49,0x36},
        {0x7f,0x41,0x41,0x22,0x1c}, {0x7f,9,0x19,0x29,0x46},
        {0x7f,9,9,9,6}, {0x3e,0x41,0x41,0x41,0x22},
        {0x20,0x10,8,4,2}, {0x7f,0x49,0x49,0x49,0x41},
        {0x3e,0x41,0x41,0x41,0x3e}
    };
    if (col >= 5 || c == ' ') return 0;
    for (unsigned i = 0; chars[i]; ++i) if (chars[i] == c) return font[i][col];
    return 0;
}
static bool draw_label(unsigned y, const char *text) {
    const size_t chars = strlen(text);
    if (chars > (EXT_RPC_PAYLOAD - 3u) / 6u || y + 7u > 200u) return false;
    for (unsigned row = 0; row < 7; ++row) {
        ext_put24(p, (y + row) * 320u + 16u);
        for (unsigned x = 0; x < chars * 6u; ++x)
            p[3 + x] = glyph(text[x / 6u], x % 6u) & (1u << row) ? 15 : 0;
        if (!call(EXT_FN_VGA_MEM_WRITE, 3u + chars * 6u, true, 0)) return false;
    }
    return true;
}
static bool show_rates(uint32_t useful_bps, uint32_t echo_bps) {
    char label[24];
#ifdef RPC_FIXED_BOD
    const unsigned long h2s = RPC_FIXED_BOD, s2h = RPC_FIXED_BOD;
#else
    const unsigned long h2s = ext_wire_baud(h2s_period), s2h = ext_wire_baud(s2h_period);
#endif
    snprintf(label, sizeof label, "H>S %lu BD", h2s);
    if (!draw_label(24, label)) return false;
    snprintf(label, sizeof label, "S>H %lu BD", s2h);
    if (!draw_label(36, label)) return false;
    snprintf(label, sizeof label, "RPC %lu B/S", (unsigned long)useful_bps);
    if (!draw_label(48, label)) return false;
    snprintf(label, sizeof label, "ECHO %lu B/S", (unsigned long)echo_bps);
    if (!draw_label(60, label)) return false;
    snprintf(label, sizeof label, "ERR %lu", (unsigned long)rate_errors);
    return draw_label(72, label);
}
/* Same QMI timing as the tested 504 MHz SLAVE. Execute from SRAM
 * while changing the flash timing; the default 150 MHz test needs no OC. */
static void __no_inline_not_in_flash_func(host_flash_clock)(void) {
    qmi_hw->m[0].timing = 0x60007000u |
        (6u << QMI_M0_TIMING_RXDELAY_LSB) | (6u << QMI_M0_TIMING_CLKDIV_LSB);
}
static bool host_clock_init(void) {
    if (CPU_CLOCK_MHZ > 150) {
        vreg_disable_voltage_limit();
        vreg_set_voltage(CPU_VOLTAGE);
        sleep_ms(100);
        host_flash_clock();
    }
    return (clock_get_hz(clk_sys) == CPU_CLOCK_MHZ * 1000000u ||
            set_sys_clock_khz(CPU_CLOCK_MHZ * 1000u, false)) &&
           clock_get_hz(clk_sys) == CPU_CLOCK_MHZ * 1000000u;
}
/* One attempt per iteration, with the candidate state kept across failures.
 * The directional probe is short, but a working pair must pass the full
 * ECHO benchmark, VGA/VRAM checks, labels and CLOSE in the SAME session. */
static bool run_round(ext_rate_search *search, bool *green) {
#ifdef RPC_FIXED_BOD
    (void)search;
#else
    h2s_period = periods[search->h];
    s2h_period = periods[search->s];
#endif
    uint32_t start = time_us_32();
    if (!open_link()) goto failed;
    uint32_t discovery_us = time_us_32() - start;
#ifndef RPC_FIXED_BOD
    if (search->phase == EXT_RATE_FORWARD) {
        for (unsigned pattern = 0; pattern < 3; ++pattern)
            if (!echo(pattern)) goto failed;
        if (!call(EXT_WIRE_TEST_CLOSE, 0, true, 0)) goto failed;
        ext_sio_idle();
        ext_rate_search_pass(search);
        // Intermediate directional success is not yet a complete test.
        return false;
    }
#endif

    // In fixed mode ECHO is a benchmark only, not rate training.
    uint32_t echo_bps;
    if (!measure_echo(&echo_bps)) goto failed;
    payload_bytes = 0;
    start = time_us_32();
    if (!exercise(*green)) goto failed;
    uint32_t elapsed = discovery_us + (uint32_t)(time_us_32() - start);
    uint32_t useful_bps = elapsed ? (uint32_t)((uint64_t)payload_bytes * 1000000u / elapsed) : 0;
    if (!show_rates(useful_bps, echo_bps) || !call(EXT_WIRE_TEST_CLOSE, 0, true, 0)) goto failed;
    ext_sio_idle();
#ifndef RPC_FIXED_BOD
    ext_rate_search_pass(search);
#endif
    code = 0;
    *green = !*green;
    return true;
failed:
    ext_sio_idle();
    if (rate_trial_started) {
        ++rate_errors;
#ifndef RPC_FIXED_BOD
        ext_rate_search_fail(search);
#endif
    }
    // Pre-trial discovery failure leaves the candidate unchanged, including
    // after reconnect. Never throw away a previous failed-rate decision.
    busy_wait_us_32(500000);
    return true;
}
int main(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, 1);
    busy_wait_us_32(300000);
    if (!host_clock_init() || !ext_sio_init()) for (;;) ext_sio_led(4);
#ifdef RPC_FIXED_BOD
    ext_rate_search *search = NULL;
#else
    unsigned first = first_candidate();
    if (first == sizeof periods) for (;;) ext_sio_led(4);
    ext_rate_search state = ext_rate_search_init(first, sizeof periods - 1u);
    ext_rate_search *search = &state;
#endif
    bool green = false;
    for (;;) {
        if (!run_round(search, &green)) continue;
        // Keep the complete result/error visible before the next attempt.
        uint32_t start = time_us_32();
        do {
            ext_sio_led(code);
            busy_wait_us_32(1000);
        } while ((uint32_t)(time_us_32() - start) < 2000000u);
    }
}
