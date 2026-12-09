#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/vreg.h"
#include "board_config.h"
#include "ext_sio.h"
#include "ext_wire.h"
#include "ext_discovery.h"
#include "svga_rpc.h"
#include "vga.h"
#include <stdio.h>
#include <string.h>

static ext_wire_buffers buffers;
static const ext_wire_io io = {ext_sio_send, ext_sio_receive,
                               ext_sio_finish_tx, ext_sio_finish_rx,
                               ext_sio_send16, ext_sio_receive16,
                               ext_sio_send_block_crc, ext_sio_receive_block};
static uint8_t tag;
static unsigned code;
static uint32_t payload_bytes, rate_errors, handshake_us, sessions, discovery_misses;
static unsigned session_offered, session_probe_mask;
static uint8_t failed_mask;
static uint32_t failed_baud;
static ext_link_config link;
static uint16_t slave_revision;
static uint16_t slave_cpu_mhz, slave_psram_mhz;
static uint8_t slave_options, failed_stage, failed_wire, failed_rx;
static uint8_t runtime_stage, runtime_wire, runtime_rx, work_stage;
static uint8_t slave_fault[4];
static uint32_t crc_fault60; /* first full-forward 60 MBd CRC report */
static uint8_t crc_xor60;
static bool awaiting_runtime_report;
static uint8_t *const p = buffers.request + EXT_RPC_HEADER;
static const uint8_t *const r = buffers.reply + EXT_RPC_HEADER;
/* No automatic retry of an individual write after a lost reply. */
static bool call(uint8_t fn, unsigned len, bool expect, unsigned result_len) {
    code = 4;
    size_t n;
    ext_rpc_header(buffers.request, fn, len, ++tag, expect ? EXT_RPC_EXPECT : 0, 0);
#if RPC_HOST_DMA_TX
    bool ok = ext_wire_host_tx(&io, NULL, &buffers, EXT_RPC_HEADER + len, &n, ext_sio_send_request) &&
#else
    bool ok = ext_wire_host(&io, NULL, &buffers, EXT_RPC_HEADER + len, &n) &&
#endif
        (expect ? n == EXT_RPC_HEADER + result_len && buffers.reply[3] == EXT_RPC_RESPONSE : n == 0);
    if (!ok && !crc_fault60 && link.baud == 60000000u && link.mask == 15u) {
        crc_fault60 = ext_wire_host_crc_fault();
        crc_xor60 = ext_wire_host_crc_xor();
    }
    if (ok) payload_bytes += len + result_len;
    return ok;
}

static bool read_build_config(void) {
    if (!call(EXT_WIRE_TEST_BUILD, 0, true, EXT_LINK_BUILD_BYTES)) return false;
    slave_revision = ext_get16(r);
    if (slave_revision != EXT_LINK_REVISION) return false;
    slave_cpu_mhz = ext_get16(r+2);
    slave_psram_mhz = ext_get16(r+4);
    slave_options = r[6];
    // Once a qualified link drops, preserve the first report from its
    // recovery, not reports from later unsuccessful training modes.
    if(awaiting_runtime_report || (!runtime_stage && r[7])) {
        for(unsigned i=0;i<4;++i) slave_fault[i]=r[7+i];
        awaiting_runtime_report=false;
    }
    return true;
}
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
    const uint32_t base = 104u * 320u + 96u;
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

/* Off-screen VRAM benchmark: real RPC writes and reads, not ECHO.
 * Exercise has already selected bank 0 and packed 320x200x8. */
static bool measure_vram(uint32_t *write_bps,uint32_t *read_bps) {
    enum { rounds=64, count=EXT_RPC_PAYLOAD-3, addr=64000+32 };
    uint32_t start=time_us_32();
    for(unsigned i=0;i<rounds;++i) {
        ext_put24(p,addr);
        for(unsigned j=0;j<count;++j) p[3+j]=(uint8_t)(i+j*73u);
        if(!call(EXT_FN_VGA_MEM_WRITE,count+3,false,0)) return false;
    }
    uint32_t elapsed=time_us_32()-start;
    *write_bps=elapsed?(uint32_t)((uint64_t)rounds*count*1000000u/elapsed):0;
    start=time_us_32();
    for(unsigned i=0;i<rounds;++i) {
        if(!read_mem(addr,count)) return false;
        for(unsigned j=0;j<count;++j)
            if(r[j]!=(uint8_t)(rounds-1+j*73u)) {code=6;return false;}
    }
    elapsed=time_us_32()-start;
    *read_bps=elapsed?(uint32_t)((uint64_t)rounds*count*1000000u/elapsed):0;
    return true;
}

/* Host-generated 5x7 text in the indexed framebuffer; no extra slave
 * font or buffer. All pixels go through the ordinary VGA_MEM_WRITE RPC. */
static uint8_t glyph(char c, unsigned col) {
    static const char chars[] = "0123456789HS>BDRPC/EOWAFTMUX";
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
        {0x3e,0x41,0x41,0x41,0x3e}, {0x3f,0x40,0x38,0x40,0x3f},
        {0x7e,9,9,9,0x7e}, {0x7f,9,9,9,1}, {1,1,0x7f,1,1}, {0x7f,2,0x0c,2,0x7f}, {0x3f,0x40,0x40,0x40,0x3f},
        {0x63,0x14,0x08,0x14,0x63}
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
static bool show_rates(uint32_t useful_bps, uint32_t echo_bps,uint32_t write_bps,uint32_t read_bps) {
    char label[24];
    snprintf(label,sizeof label,"H%u S%u SM1/3 T%u",(unsigned)EXT_LINK_REVISION,(unsigned)slave_revision,(unsigned)RPC_HOST_DMA_TX);
    if(!draw_label(8,label)) return false;
    snprintf(label,sizeof label,"H>S %uB %lu BD",ext_width(link.mask),(unsigned long)link.baud);
    if(!draw_label(24,label)) return false;
    snprintf(label,sizeof label,"S>H %uB %lu BD",ext_width(link.return_mask),(unsigned long)link.baud);
    if(!draw_label(36,label)) return false;
    snprintf(label,sizeof label,"RPC %lu B/S",(unsigned long)useful_bps);
    if(!draw_label(48,label)) return false;
    snprintf(label,sizeof label,"ECHO %lu B/S",(unsigned long)echo_bps);
    if(!draw_label(60,label)) return false;
    snprintf(label,sizeof label,"ERR %lu",(unsigned long)rate_errors);
    if(!draw_label(72,label)) return false;
    snprintf(label,sizeof label,"M60%X 48%X 32%X A%X B%X",link.masks[0],link.masks[1],link.masks[2],link.mask,link.return_mask);
    if(!draw_label(84,label)) return false;
    snprintf(label,sizeof label,"W%lu R%lu",(unsigned long)write_bps,(unsigned long)read_bps);
    if(!draw_label(94,label)) return false;
    snprintf(label,sizeof label,"HS %lu US",(unsigned long)handshake_us);
    if(!draw_label(112,label)) return false;
    snprintf(label,sizeof label,"C %lu R%u E%u%u",(unsigned long)sessions,
             (unsigned)runtime_stage,(unsigned)runtime_wire,(unsigned)runtime_rx);
    if(!draw_label(124,label)) return false;
    snprintf(label,sizeof label,"F%u E%u%u M%X %lu",failed_stage,failed_wire,failed_rx,
             (unsigned)failed_mask,(unsigned long)(failed_baud/1000000u));
    if(!draw_label(136,label)) return false;
    snprintf(label,sizeof label,"O%X P%X D%lu",session_offered,session_probe_mask,
             (unsigned long)discovery_misses);
    if(!draw_label(148,label)) return false;
#if EXT_WIDE_TRAIN_TEST
    snprintf(label,sizeof label,"W%03X A%03X C%03X",(unsigned)link.wide_offered,
             (unsigned)link.wide_accepted,(unsigned)link.wide_conflict);
#else
    snprintf(label,sizeof label,"H%u 60/48/32",(unsigned)CPU_CLOCK_MHZ);
#endif
    if(!draw_label(160,label)) return false;
#if EXT_WIDE_TRAIN_TEST
    snprintf(label,sizeof label,"TRAIN H%02X S%02X",(unsigned)link.wide_stage,
             (unsigned)(slave_options >> 3));
#else
    snprintf(label,sizeof label,"S%u P%u A%u",slave_cpu_mhz,slave_psram_mhz,slave_options);
#endif
    if(!draw_label(172,label)) return false;
    snprintf(label,sizeof label,"S%u%u M%X %u",(unsigned)slave_fault[0],
             (unsigned)slave_fault[1],(unsigned)slave_fault[2],(unsigned)slave_fault[3]);
    if(!draw_label(184,label)) return false;
    snprintf(label,sizeof label,"D%02X A%02X B%02X C%03u X%02X",
             (unsigned)(crc_fault60 >> 24), (unsigned)((crc_fault60 >> 16) & 255u),
             (unsigned)((crc_fault60 >> 8) & 255u), (unsigned)(crc_fault60 & 255u),
             (unsigned)crc_xor60);
    return draw_label(193,label);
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
/* One negotiated configuration, many RPC rounds. HOST owns retry policy;
 * SLAVE only listens and selects from received valid patterns. */
static bool work_round(bool green) {
    uint32_t echo_bps;
    work_stage=4;
    if (!measure_echo(&echo_bps)) return false;
    work_stage=7;
    payload_bytes=0;
    uint32_t start=time_us_32();
    if (!exercise(green)) return false;
    uint32_t elapsed=time_us_32()-start;
    uint32_t useful=elapsed ? (uint32_t)((uint64_t)payload_bytes*1000000u/elapsed):0;
    uint32_t write_bps,read_bps;
    work_stage=7;
    if(!measure_vram(&write_bps,&read_bps)) return false;
    work_stage=8;
    return show_rates(useful,echo_bps,write_bps,read_bps);
}
static void remember_failure(unsigned stage, bool runtime) {
    ++rate_errors;
    unsigned wire=stage==6 ? 0u : ext_wire_host_error();
    unsigned rx=ext_sio_rx_error();
    if(runtime) {
        runtime_stage=stage;
        runtime_wire=wire;
        runtime_rx=rx;
        awaiting_runtime_report=true;
        for(unsigned i=0;i<4;++i) slave_fault[i]=0;
    } else {
        failed_stage=stage;
        failed_wire=wire;
        failed_rx=rx;
        failed_mask=link.mask;
        failed_baud=link.baud;
    }
    ext_sio_idle();
    ext_sio_led(4);
}
/* First exclude widened return data, without changing the offer. Only
 * a failed narrow-return trial may reject the forward rate/mask. */
static void reject_trial(unsigned *offered,unsigned *probe_mask,unsigned *return_limit,
                         bool *resuming,unsigned selected) {
    if(link.return_mask!=1) {
        *return_limit=1;
        return;
    }
    *return_limit=15;
    ext_discovery_reject_trial(offered,probe_mask,resuming,selected);
}
int main(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN,GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN,1);
    if(!host_clock_init() || !ext_sio_init()) for(;;) ext_sio_led(4);
    bool green=false;
    unsigned offered=7, probe_mask=15, return_limit=15;
    bool resuming=false;
    uint32_t resume_start=0;
    for(;;) {
        uint32_t start=time_us_32();
        link=(ext_link_config){0};
        if(!ext_sio_discover_host(offered,probe_mask,return_limit,&link)) {
            // The peer may still be booting or timing out an old RPC session.
            // No valid selection was received: preserve both offer masks.
            ++discovery_misses;
            if(resuming && (uint32_t)(time_us_32()-resume_start)>=EXT_DISCOVERY_RESUME_US) {
                // The previous topology may no longer exist. A missing
                // peer is not evidence against any rate on the new sweep.
                resuming=false; offered=7; probe_mask=15; return_limit=15;
            }
            ext_sio_led(1);
            busy_wait_us_32(EXT_DISCOVERY_RETRY_US);
            continue;
        }
        unsigned selected=ext_discovery_best(link.masks);
        session_offered=offered; session_probe_mask=probe_mask;
        if(!ext_wire_hello(&io,NULL)) {
            remember_failure(6,false);
            reject_trial(&offered,&probe_mask,&return_limit,&resuming,selected);
            busy_wait_us_32(EXT_DISCOVERY_RETRY_US);
            continue;
        }
        handshake_us=time_us_32()-start;
        // Collect the peer's latched fault before starting long trials.
        if(!read_build_config()) {
            remember_failure(3,false);
            reject_trial(&offered,&probe_mask,&return_limit,&resuming,selected);
            busy_wait_us_32(EXT_DISCOVERY_RETRY_US);
            continue;
        }
        p[0]=0; /* Disable guest sequencing for the standalone benchmark. */
        bool ready=call(EXT_WIRE_SESSION_BEGIN,1,true,0);
        for(unsigned i=0;i<3 && ready;++i) ready=echo(i);
        if(!ready) {
            remember_failure(2,false);
            reject_trial(&offered,&probe_mask,&return_limit,&resuming,selected);
            busy_wait_us_32(EXT_DISCOVERY_RETRY_US);
            continue;
        }
        ++sessions;
        // Qualify the entire first benchmark and VGA round before committing
        // to this configuration. A failed long ECHO must not restart at 60.
        if(!work_round(green)) {
            --sessions;
            remember_failure(work_stage,false);
            reject_trial(&offered,&probe_mask,&return_limit,&resuming,selected);
            busy_wait_us_32(EXT_DISCOVERY_RETRY_US);
            continue;
        }
        resuming=false;
        // Leave the session open. Keepalive fits well inside the existing
        // 100 ms receive timeout; no CLOSE or artificial reconnect pause.
        for(;;) {
            green=!green;
            code=0; ext_sio_led(0);
            bool ok=true;
            for(unsigned i=0;i<50;++i) {
                busy_wait_us_32(20000);
                if(!echo(i%3u)) {ok=false;break;}
            }
            if(!ok) {remember_failure(5,true);break;}
            if(!work_round(green)) {remember_failure(work_stage,true);break;}
        }
        // First reconnect at the qualified mode, not at rejected fast
        // rates. If it cannot be qualified, resume the full-width search.
        ext_discovery_resume(&offered,&probe_mask,selected,link.mask);
        return_limit=link.return_mask;
        resuming=true; resume_start=time_us_32();
        busy_wait_us_32(EXT_DISCOVERY_RETRY_US);
    }
}
