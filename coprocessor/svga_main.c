/* Autonomous SVGA512 bring-up: no x86, filesystem, USB or EXT link yet. */
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/sync.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"
#include "board_config.h"
#include "hstx_video.h"
#include "svga_vram.h"
#include "svga_scanout.h"
#include "svga_rpc.h"
#if EXT_LINK_TEST
#include "ext_sio.h"
#include "ext_wire.h"
#include "ext_session.h"
#endif
#include "vga.h"
#include "video_profile.h"
#if SLAVE_PSRAM
#include "psram_init.h"
#endif

extern uint8_t __svga_vram_start[];
extern uint8_t __svga_vram_end[];
int psram_cs_override = -1;
volatile uint8_t video_phys_target, video_phys_cur;
volatile uint8_t svga_live_status;
static VGAState *vga_state;
/* Fixed legacy VGA256 profile; VBE exposes 512 KiB through VGAState. */
VideoAdapterProfile video_adapter_profile = VIDEO_ADAPTER_VGA256;
uint32_t get_uticks(void) { return time_us_32(); }

#define WIDTH 640u
#define HEIGHT 400u
#define TOP ((HSTX_VIDEO_HEIGHT - HEIGHT) / 2u)
_Static_assert(WIDTH * HEIGHT * 2u <= SVGA_VRAM_SRAM_BYTES, "RGB565 must fit SRAM VRAM");

/* Cold path: use the same flash timing scheme as the existing C2 slave.
 * At 504 MHz divider 6 -> 84 MHz, RX delay 6 fits the QMI field. */
static void __no_inline_not_in_flash_func(svga_flash_clock)(void) {
    qmi_hw->m[0].timing = 0x60007000u |
        (6u << QMI_M0_TIMING_RXDELAY_LSB) | (6u << QMI_M0_TIMING_CLKDIV_LSB);
}

static void fail(unsigned count) {
    for (;;) {
        for (unsigned i = 0; i < count; ++i) {
            gpio_put(PICO_DEFAULT_LED_PIN, 1); sleep_ms(120);
            gpio_put(PICO_DEFAULT_LED_PIN, 0); sleep_ms(120);
        }
        sleep_ms(1000);
    }
}

static uint32_t test_word(uint32_t off) { return 0x5a23c9f1u ^ (off * 0x9e3779b9u); }

#if SLAVE_PSRAM
/* Boot-only destructive test: no guest data exists yet. Test the entire
 * detected device, not just the 11 KiB VRAM tail. The uncached alias and
 * separate write/read sweeps expose data and address aliasing faults. */
static bool psram_boot_test(size_t size) {
    volatile uint32_t *const ram = (volatile uint32_t *)0x15000000u;
    const size_t words = size / sizeof(*ram);
    if (size < SVGA_VRAM_TAIL_BYTES || (size & 3u)) return false;
    for (unsigned pass = 0; pass < 2; ++pass) {
        const uint32_t invert = pass ? UINT32_MAX : 0;
        for (size_t i = 0; i < words; ++i)
            ram[i] = test_word((uint32_t)(i * sizeof(*ram))) ^ invert;
        __dmb();
        for (size_t i = 0; i < words; ++i)
            if (ram[i] != (test_word((uint32_t)(i * sizeof(*ram))) ^ invert))
                return false;
    }
    return true;
}

#ifdef BOARD_C0
/* Distinguish a failed size probe from a failed full-device POST. A valid
 * KGD is expected for APS6404-compatible parts, not a universal PSRAM ID.
 * Try the normal clock first, then cap QMI at 33 MHz and reset again.
 * No guest data exists yet; both reset and test may be destructive. */
static bool c0_psram_retry(uint cs, size_t *size, unsigned *detail) {
    const bool was_detected = *size >= SVGA_VRAM_TAIL_BYTES;
    psram_set_freq_cap(33);
    psram_reset_init(cs);
    uint8_t mfid, kgd;
    psram_get_id(&mfid, &kgd);
    *size = psram_detect_size();
    if (psram_boot_test(*size)) {
        *detail = 1; /* success at reduced clock */
        return true;
    }
    *detail = was_detected || *size >= SVGA_VRAM_TAIL_BYTES ? 3u :
              kgd == 0x5du ? 2u : 1u;
    return false;
}
#endif

/* Once per boot, before HSTX/EXT can use the LED. Not the fatal blink loop. */
static void psram_boot_signal(bool ok, unsigned detail) {
    if (ok) {
        for (unsigned i = 0; i < 6; ++i) {
            gpio_put(PICO_DEFAULT_LED_PIN, 1); sleep_ms(80);
            gpio_put(PICO_DEFAULT_LED_PIN, 0); sleep_ms(80);
        }
    } else {
        gpio_put(PICO_DEFAULT_LED_PIN, 1); sleep_ms(3000);
        gpio_put(PICO_DEFAULT_LED_PIN, 0);
    }
    sleep_ms(400); /* Separate POST from normal EXT LED signalling. */
#ifdef BOARD_C0
    if (detail) {
        sleep_ms(600);
        for (unsigned i = 0; i < detail; ++i) {
            gpio_put(PICO_DEFAULT_LED_PIN, 1); sleep_ms(250);
            gpio_put(PICO_DEFAULT_LED_PIN, 0); sleep_ms(250);
        }
        sleep_ms(1000);
    }
#else
    (void)detail;
#endif
}
#endif

static bool vram_test(void) {
    const bool tail = svga_vram_has_tail();
    for (unsigned pass = 0; pass < 2; ++pass) {
        uint32_t invert = pass ? UINT32_MAX : 0;
        for (uint32_t off = 0; off < SVGA_VRAM_BYTES; off += 4)
            svga_vram_write32(off, test_word(off) ^ invert);
        for (uint32_t off = 0; off < SVGA_VRAM_BYTES; off += 4) {
            uint32_t want = (tail || off < SVGA_VRAM_SRAM_BYTES) ? test_word(off) ^ invert : UINT32_MAX;
            if (svga_vram_read32(off) != want) return false;
        }
    }
    svga_vram_write32(SVGA_VRAM_SRAM_BYTES - 2, 0x12345678u);
    if (svga_vram_read32(SVGA_VRAM_SRAM_BYTES - 2) != (tail ? 0x12345678u : 0xffff5678u)) return false;
    svga_vram_write32(SVGA_VRAM_BYTES - 2, 0x13572468u);
    if (svga_vram_read32(SVGA_VRAM_BYTES - 2) != (tail ? 0xffff2468u : UINT32_MAX)) return false;
    return svga_vram_read8(UINT32_MAX) == 0xff &&
           svga_vram_span(SVGA_VRAM_SRAM_BYTES - 2, 4) == NULL;
}

static void dispi(unsigned index, uint16_t value) {
    vbe_write(vga_state, 0, index);
    vbe_write(vga_state, 1, value);
}

static uint32_t dispi_read(unsigned index) {
    vbe_write(vga_state, 0, index);
    return vbe_read(vga_state, 1);
}

static void packed_mode(void) {
    dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED | VBE_DISPI_NOCLEARMEM);
    dispi(VBE_DISPI_INDEX_XRES, WIDTH);
    dispi(VBE_DISPI_INDEX_YRES, HEIGHT);
    dispi(VBE_DISPI_INDEX_BPP, 16);
    dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_ENABLED);
}

static void indexed_write(unsigned port, unsigned index, unsigned value) {
    vga_ioport_write(vga_state, port, index);
    vga_ioport_write(vga_state, port + 1, value);
}

static bool vga_state_test(void) {
    if (dispi_read(VBE_DISPI_INDEX_VIDEO_MEMORY_64K) != 8 ||
        svga_vram_read16(0) != 0x0720) return false;

    // DAC register round trip through the real VGA I/O implementation.
    vga_ioport_write(vga_state, 0x3c8, 42);
    vga_ioport_write(vga_state, 0x3c9, 1);
    vga_ioport_write(vga_state, 0x3c9, 17);
    vga_ioport_write(vga_state, 0x3c9, 63);
    vga_ioport_write(vga_state, 0x3c7, 42);
    if (vga_ioport_read(vga_state, 0x3c9) != 1 ||
        vga_ioport_read(vga_state, 0x3c9) != 17 ||
        vga_ioport_read(vga_state, 0x3c9) != 63) return false;

    packed_mode();
    if (vga_state->vbe_line_offset != WIDTH * 2 ||
        svga_vram_read16(0) != 0) return false;
    for (unsigned bank = 0; bank < 8; ++bank) {
        dispi(VBE_DISPI_INDEX_BANK, bank);
        vga_mem_write(vga_state, 0x100, 0xa0 + bank);
    }
    for (unsigned bank = 0; bank < 8; ++bank) {
        dispi(VBE_DISPI_INDEX_BANK, bank);
        if (vga_mem_read(vga_state, 0x100) != 0xa0 + bank) return false;
    }

    // Derive the bank 7 split from the physical SRAM reservation.
    const uint32_t split = SVGA_VRAM_SRAM_BYTES - 7u * 65536u;
    const bool tail = svga_vram_has_tail();
    uint8_t bytes[4] = {0x78, 0x56, 0x34, 0x12};
    if (!vga_mem_write_string(vga_state, split - 2u, bytes, sizeof bytes) ||
        svga_vram_read32(SVGA_VRAM_SRAM_BYTES - 2u) != (tail ? 0x12345678u : 0xffff5678u) ||
        vga_chain4_write_span(vga_state, split - 2u, 4) != NULL ||
        (vga_chain4_write_span(vga_state, split, 4) != NULL) != tail)
        return false;
    vga_mem_write32(vga_state, split - 2u, 0x89abcdefu);
    if (svga_vram_read32(SVGA_VRAM_SRAM_BYTES - 2u) != (tail ? 0x89abcdefu : 0xffffcdefu))
        return false;
    vga_mem_write16(vga_state, split - 1u, 0x1234);
    if (vga_mem_read(vga_state, split - 1u) != 0x34 ||
        vga_mem_read(vga_state, split) != (tail ? 0x12 : 0xff))
        return false;

    // Leaving DISPI restores the 256 KiB legacy physical-address mask.
    dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED | VBE_DISPI_NOCLEARMEM);
    dispi(VBE_DISPI_INDEX_BANK, 4);
    vga_mem_write(vga_state, 0x100, 0x55);
    if (svga_vram_read8(0x100) != 0x55 ||
        svga_vram_read8(0x40100) != 0xa4) return false;
    dispi(VBE_DISPI_INDEX_BANK, 0);

    // Legacy planar write mode 0 and latch-copy write mode 1.
    indexed_write(0x3c4, 4, 0x06);
    indexed_write(0x3c4, 2, 0x0f);
    indexed_write(0x3ce, 6, 0x05);
    indexed_write(0x3ce, 5, 0);
    indexed_write(0x3ce, 1, 0);
    indexed_write(0x3ce, 3, 0);
    indexed_write(0x3ce, 4, 0);
    indexed_write(0x3ce, 8, 0xff);
    vga_mem_write(vga_state, 0x200, 0xa5);
    if (vga_mem_read(vga_state, 0x200) != 0xa5 ||
        vga_state->latch != 0xa5a5a5a5u) return false;
    indexed_write(0x3ce, 5, 1);
    vga_mem_write(vga_state, 0x201, 0);
    return svga_vram_read32(0x201 * 4u) == 0xa5a5a5a5u;
}

/* HSTX's BGR555 layout has red in the low five bits, unlike guest RGB565.
 * Process two pixels at once, no palette lookup or intermediate line. */
static inline __attribute__((always_inline)) uint32_t bgr555_pair(uint32_t rgb) {
    return ((rgb & 0xf800f800u) >> 11) |
           ((rgb & 0x07c007c0u) >> 1) |
           ((rgb & 0x001f001fu) << 10);
}

/* Same 13-level analog PWM encoding as the existing hdmi.c HSTX renderer. */
static uint32_t vga5[32] __scratch_x("svga_vga5");
static uint32_t vga6[64] __scratch_x("svga_vga6");
static uint32_t vga_steps(unsigned value) {
    unsigned level = (value * 13u + 6u) >> 8;
    return level / 4u * 0x01010101u +
        (level % 4u == 1u ? 0x1u : level % 4u == 2u ? 0x10001u : level % 4u == 3u ? 0x10101u : 0u);
}
static void init_vga_lut(void) {
    for (unsigned i = 0; i < 32; ++i) vga5[i] = vga_steps((i << 3) | (i >> 2));
    for (unsigned i = 0; i < 64; ++i) vga6[i] = vga_steps((i << 2) | (i >> 4));
}

static bool analog_output __scratch_x("svga_analog");
/* One writer (RPC core), one independent video consumer. The low byte is
 * the requested mode; high 24 bits change on each publication. No mailbox,
 * lock, acknowledgement or wait for the consumer. A changed or busy
 * revision keeps the previous stable snapshot until a later vblank. */
enum { SCAN_BLANK, SCAN_RGB565, SCAN_INDEXED, SCAN_TEXT, SCAN_LEGACY, SCAN_RGB565_320,
       SCAN_UPDATING = 0x80 };
static volatile uint32_t scan_request;
static uint32_t active_request;
static uint8_t scan_mode; // Core 0 only
static svga_overlay_kind overlay_loaded, overlay_requested; // Core 0 only

/* Linker assigns each overlay the same SRAM execution address and a
 * distinct FLASH load address. Copy only with the video DMA stopped. */
extern uint8_t __svga_overlay_run[];
#define OVL_SYMBOLS(group) \
    extern const uint8_t __svga_load_##group[], __svga_end_##group[]
OVL_SYMBOLS(rgb565); OVL_SYMBOLS(indexed); OVL_SYMBOLS(text);
OVL_SYMBOLS(ega); OVL_SYMBOLS(mono); OVL_SYMBOLS(modex); OVL_SYMBOLS(cga4);
#undef OVL_SYMBOLS

void hdmi_hstx_overlay_apply(void) {
    const uint8_t *src, *end;
#define OVL_CASE(kind, group) \
    case kind: src = __svga_load_##group; end = __svga_end_##group; break
    switch (overlay_requested) {
    OVL_CASE(SVGA_OVL_RGB565, rgb565);
    OVL_CASE(SVGA_OVL_INDEXED, indexed);
    OVL_CASE(SVGA_OVL_TEXT, text);
    OVL_CASE(SVGA_OVL_EGA, ega);
    OVL_CASE(SVGA_OVL_MONO, mono);
    OVL_CASE(SVGA_OVL_MODEX, modex);
    OVL_CASE(SVGA_OVL_CGA4, cga4);
    default: return;
    }
#undef OVL_CASE
    scan_mode = SCAN_BLANK;
    volatile uint8_t *dst = __svga_overlay_run;
    // GNU ld packs overlay LMAs consecutively; the first need not be
    // word-aligned. A byte copy is safe even on that layout.
    while ((uintptr_t)src < (uintptr_t)end) *dst++ = *src++;
    // Complete instruction writes before this core can execute the overlay.
    __asm volatile ("dsb sy\nisb sy" ::: "memory");
    overlay_loaded = overlay_requested;
}

static void request_scan_mode(unsigned mode) {
    // Order shared SRAM stores, not a cross-core rendezvous.
    __dmb();
    scan_request = ((scan_request + 0x100u) & ~0xffu) | mode;
    __dmb();
}
static void __time_critical_func(publish_scan_mode)(void) {
    uint32_t request = scan_request;
    if (request & SCAN_UPDATING) return;
    unsigned mode = request & 0xffu;
    if (mode == SCAN_BLANK) {
        overlay_requested = SVGA_OVL_NONE;
        scan_mode = SCAN_BLANK;
        return;
    }
    if (request != active_request || scan_mode == SCAN_BLANK) {
        __dmb();
        const unsigned phys = video_phys_target;
        if (mode != SCAN_RGB565 && mode != SCAN_RGB565_320) {
            if (!svga_scanout_latch_if(&scan_request, request)) return;
        } else {
            __dmb();
            if (request != scan_request) return;
        }
        overlay_requested = (mode == SCAN_RGB565 || mode == SCAN_RGB565_320) ? SVGA_OVL_RGB565 : svga_scanout_overlay_kind();
        if (overlay_requested != overlay_loaded || video_phys_cur != phys) {
            scan_mode = SCAN_BLANK;
            return;
        }
        active_request = request;
        scan_mode = mode;
    }
}
/* Called by the HSTX owner at the first safe vblank rearm point. Select
 * the code before a timing change so both share a single planned restart. */
bool __time_critical_func(hdmi_hstx_overlay_pending)(void) {
    publish_scan_mode();
    return overlay_requested != SVGA_OVL_NONE && overlay_requested != overlay_loaded;
}
static void __attribute__((noinline, aligned(4), section(".svga_ovl.rgb565")))
render_rgb565(uint32_t line, hstx_video_packet_t *packet) {
    if (scan_mode == SCAN_RGB565_320) {
        const uint16_t *src = (const uint16_t *)__svga_vram_start + (line >> 1) * 320u;
        if (analog_output) {
            uint32_t *out = packet->payload.vga;
            for (unsigned x = 0; x < 320u; ++x) {
                unsigned p = src[x];
                uint32_t c = vga5[p & 31u] | (vga6[(p >> 5) & 63u] << 2) | (vga5[p >> 11] << 4);
                *out++ = c; *out++ = c;
            }
        } else {
            for (unsigned x = 0; x < 320u; ++x) {
                uint32_t c = bgr555_pair(src[x]);
                packet->payload.pairs[x] = c | (c << 16);
            }
        }
        return;
    }
    const uint32_t offset = (line - TOP) * WIDTH * 2u;
    // This mode starts at zero and fits entirely in the reserved SRAM.
    // Never use guest addresses as raw SRAM pointers outside this range.
    if (analog_output) {
        const volatile uint16_t *src = (const volatile uint16_t *)(__svga_vram_start + offset);
        for (unsigned x = 0; x < WIDTH; ++x) {
            uint32_t p = src[x];
            packet->payload.vga[x] = vga5[p & 31u] |
                (vga6[(p >> 5) & 63u] << 2) | (vga5[p >> 11] << 4);
        }
    } else {
        const volatile uint32_t *src = (const volatile uint32_t *)(__svga_vram_start + offset);
        for (unsigned x = 0; x < WIDTH / 2u; ++x)
            packet->payload.pairs[x] = bgr555_pair(src[x]);
    }
}
static void __attribute__((noinline, section(".scratch_x.svga_render")))
render_line(uint32_t line, hstx_video_packet_t *packet) {
    unsigned mode = scan_mode;
    if (mode == SCAN_INDEXED || mode == SCAN_TEXT || mode == SCAN_LEGACY) {
        svga_scanout_render(line, packet, analog_output,
                            (hstx_video_frame_count & 32u) == 0);
        return;
    }
    if (mode == SCAN_RGB565_320 && line < 480u) {
        render_rgb565(line, packet);
        return;
    }
    if (mode != SCAN_RGB565 || line < TOP || line >= TOP + HEIGHT) {
        // DVI's active packet initializer already cleared its payload.
        if (analog_output)
            for (unsigned x = 0; x < WIDTH; ++x) packet->payload.vga[x] = 0;
        return;
    }
    render_rgb565(line, packet);
}

/* HSTX backend hooks: VGA status, no x86 or OSD frontend. */
void __time_critical_func(hdmi_hstx_prepare_lines)(const hstx_timing_t *timing) {
    (void)timing;
    scan_mode = SCAN_BLANK; // Do not reuse an old configuration under new timing.
}
void __time_critical_func(hdmi_hstx_line_begin)(unsigned line, const hstx_timing_t *timing) {
    uint8_t status = 0;
    if (line < hstx_active_start(timing)) status |= ST01_DISP_ENABLE;
    if (line >= timing->v_front && line < timing->v_front + timing->v_sync)
        status |= ST01_V_RETRACE;
    svga_live_status = status; // Independent of RPC-owned VGAState resets.
}
void __time_critical_func(hdmi_hstx_line_end)(void) {}

static void draw_pattern(bool tail_ok) {
    unsigned bank = 0;
    dispi(VBE_DISPI_INDEX_BANK, bank);
    const uint16_t bars[8] = {0xffff, 0xffe0, 0x07ff, 0x07e0, 0xf81f, 0xf800, 0x001f, 0};
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            uint16_t color;
            if (y < 100) color = bars[x / 80];
            else if (y < 300) {
                unsigned r = x * 31u / (WIDTH - 1u);
                unsigned g = (y - 100u) * 63u / 199u;
                unsigned b = 31u - r;
                color = (uint16_t)((r << 11) | (g << 5) | b);
            } else color = ((x ^ y) & 8u) ? 0xffff : 0;
            // Green: optional tail passed. Yellow: absent/unusable tail.
            if (x < 24 && y >= HEIGHT - 24u) color = tail_ok ? 0x07e0 : 0xffe0;
            if (x == WIDTH - 1u || y == HEIGHT - 1u) color = 0xf800;
            uint32_t offset = (y * WIDTH + x) * 2u;
            if ((offset >> 16) != bank) {
                bank = offset >> 16;
                dispi(VBE_DISPI_INDEX_BANK, bank);
            }
            vga_mem_write16(vga_state, offset & 0xffffu, color);
        }
    }
}

static void dac_write(unsigned index, unsigned r, unsigned g, unsigned b) {
    vga_ioport_write(vga_state, 0x3c8, index);
    vga_ioport_write(vga_state, 0x3c9, r);
    vga_ioport_write(vga_state, 0x3c9, g);
    vga_ioport_write(vga_state, 0x3c9, b);
}

/* Style zero invalidates the scanout palette cache (e.g. after OSD). */
static uint8_t palette_style, palette_dac8;
static void setup_palette(bool text) {
    const uint8_t style = text ? 1u : 2u;
    const bool dirty = vga_is_palette_dirty(vga_state);
    if (!dirty && palette_style == style && palette_dac8 == vga_state->dac_8bit)
        return;
    palette_style = style;
    palette_dac8 = vga_state->dac_8bit;
    const uint8_t *dac = vga_get_palette(vga_state);
    for (unsigned i = 0; i < (text ? 16u : 256u); ++i) {
        unsigned idx = i;
        if (text) {
            idx = vga_state->ar[i];
            if (vga_state->ar[0x10] & 0x80)
                idx = ((vga_state->ar[0x14] & 15u) << 4) | (idx & 15u);
            else
                idx = ((vga_state->ar[0x14] & 12u) << 4) | (idx & 63u);
        }
        idx &= vga_state->pel_mask;
        svga_scanout_color(i, dac[3 * idx], dac[3 * idx + 1], dac[3 * idx + 2],
                           vga_state->dac_8bit, analog_output);
    }
}

static bool setup_indexed(unsigned width, unsigned height) {
    dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED | VBE_DISPI_NOCLEARMEM);
    dispi(VBE_DISPI_INDEX_XRES, width);
    dispi(VBE_DISPI_INDEX_YRES, height);
    dispi(VBE_DISPI_INDEX_BPP, 8);
    dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_ENABLED);
    // A deterministic 3:3:2 RGB palette, programmed through VGA DAC ports.
    for (unsigned i = 0; i < 256; ++i)
        dac_write(i, ((i >> 5) & 7u) * 9u, ((i >> 2) & 7u) * 9u, (i & 3u) * 21u);
    // Write each pixel through the VGA aperture; switch banks as needed.
    unsigned bank = 0;
    dispi(VBE_DISPI_INDEX_BANK, bank);
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            unsigned off = y * width + x;
            if ((off >> 16) != bank) {
                bank = off >> 16;
                dispi(VBE_DISPI_INDEX_BANK, bank);
            }
            unsigned color;
            if (y < height / 4u) color = x * 16u / width * 16u + y * 16u / (height / 4u);
            else if (y < height * 3u / 4u)
                color = (x * 7u / (width - 1u) << 5) |
                        ((y - height / 4u) * 7u / (height / 2u - 1u) << 2) | 3u;
            else color = ((x ^ y) & 8u) ? 255u : 0u;
            if (x == width - 1u || y == height - 1u) color = 0xe0u;
            vga_mem_write(vga_state, off & 0xffffu, color);
        }
    }
    if (width == 800 && height == 600) {
        // The packed frame reaches bank 7 but does not touch the PSRAM tail.
        if (svga_vram_read8(0x6ffffu) != 0 ||
            svga_vram_read8(0x70000u) != 255 ||
            svga_vram_read8(800u * 600u - 1u) != 0xe0) fail(6);
    }
    dispi(VBE_DISPI_INDEX_BANK, 0);
    return true;
}

static void text_cell(unsigned row, unsigned col, uint8_t ch, uint8_t attr) {
    // B8000 odd/even text aperture; VGA maps the two bytes into planes 0/1.
    unsigned addr = 0x18000u + (row * 80u + col) * 2u;
    vga_mem_write(vga_state, addr, ch);
    vga_mem_write(vga_state, addr + 1u, attr);
}

static bool setup_text(void) {
    vga_state = vga_init((char *)__svga_vram_start, SVGA_VRAM_BYTES,
                         NULL, HSTX_VIDEO_WIDTH, HSTX_VIDEO_HEIGHT);
    // The reset state has plane writes disabled. Enable text planes 0/1.
    indexed_write(0x3c4, 2, 3);
    for (unsigned y = 0; y < 25; ++y)
        for (unsigned x = 0; x < 80; ++x) text_cell(y, x, ' ', 0x17);
    const char *title = "MURM386 EXT SVGA SLAVE - VGA TEXT 80x25";
    for (unsigned x = 0; title[x]; ++x) text_cell(1, x + 2, title[x], 0x1f);
    const char *sub = "VGA DAC / CRTC / SEQUENCER / PLANE 2 FONT";
    for (unsigned x = 0; sub[x]; ++x) text_cell(3, x + 2, sub[x], 0x1e);
    for (unsigned i = 0; i < 256; ++i)
        text_cell(5 + i / 32u, 2 + i % 32u * 2u, i, 0x1f);
    for (unsigned bg = 0; bg < 8; ++bg)
        for (unsigned fg = 0; fg < 16; ++fg)
            for (unsigned x = 0; x < 4; ++x)
                text_cell(15 + bg, 2 + fg * 4 + x, 0xdb, (bg << 4) | fg);
    const char *bottom = "Blink and cursor: ";
    for (unsigned x = 0; bottom[x]; ++x) text_cell(24, x, bottom[x], 0x1f);
    text_cell(24, 20, '*', 0x9f);
    // Move cursor through the VGA CRTC ports; no direct renderer state writes.
    indexed_write(0x3d4, 0x0e, (24u * 80u + 22u) >> 8);
    indexed_write(0x3d4, 0x0f, (24u * 80u + 22u) & 255u);
    return true;
}

static bool prepare_text_scanout(void) {
    unsigned height = vga_state->cr[0x12] |
        ((vga_state->cr[7] & 2u) << 7) | ((vga_state->cr[7] & 0x40u) << 3);
    unsigned ch = vga_get_char_height(vga_state);
    unsigned sr3 = vga_state->sr[3];
    unsigned font_a = ((sr3 >> 4) & 1u) | ((sr3 << 1) & 6u);
    unsigned font_b = ((sr3 >> 5) & 1u) | ((sr3 >> 1) & 6u);
    int cx, cy, cs, ce, cv;
    vga_get_cursor_info(vga_state, &cx, &cy, &cs, &ce, &cv);
    unsigned rows = vga_state->cga_text_cols ? vga_state->cga_text_rows :
                    ch ? (height + 1u) / ch : 0;
    return ch && svga_scanout_text(__svga_vram_start, vga_get_text_cols(vga_state),
        rows, ch, vga_get_line_offset(vga_state) * 2u,
        vga_get_start_addr(vga_state), font_a, font_b,
        (vga_state->ar[0x10] & 8u) != 0, cx, cy, cs, ce, cv != 0);
}

/* Register-driven autonomous legacy graphics tests. Each test uses the
 * same VGA aperture and plane write modes that a HOST will use. */
static bool setup_legacy(svga_legacy_format_t format) {
    vga_state = vga_init((char *)__svga_vram_start, SVGA_VRAM_BYTES,
                         NULL, HSTX_VIDEO_WIDTH, HSTX_VIDEO_HEIGHT);
    const bool modex = format == SVGA_LEGACY_MODEX;
    const bool ega = format == SVGA_LEGACY_EGA;
    const bool cga4 = format == SVGA_LEGACY_CGA4;
    const bool cga2 = format == SVGA_LEGACY_CGA2;
    const unsigned width = modex || cga4 ? 320u : 640u;
    const unsigned height = modex ? 240u : ega ? 350u : (cga4 || cga2) ? 200u : 480u;
    const unsigned stride = modex ? 80u : width / (cga4 ? 4u : 8u);
    indexed_write(0x3c4, 4, cga4 ? 2 : 6);
    indexed_write(0x3c4, 2, cga4 ? 3 : modex || ega ? 15 : 1);
    indexed_write(0x3ce, 6, cga4 || cga2 ? 0x0d : 0x05);
    indexed_write(0x3ce, 5, cga4 ? 0x30 : ega ? 2 : 0);
    indexed_write(0x3ce, 1, 0);
    indexed_write(0x3ce, 3, 0);
    indexed_write(0x3ce, 8, 0xff);
    // Set CRTC geometry, byte/word stride and disabled line compare.
    indexed_write(0x3d4, 0x11, 0);
    indexed_write(0x3d4, 1, (modex ? width / 4u : width / 8u) - 1u);
    indexed_write(0x3d4, 7, 0x10u | (((height - 1u) >> 7) & 2u) | (((height - 1u) >> 3) & 0x40u));
    indexed_write(0x3d4, 9, 0x40);
    indexed_write(0x3d4, 0x12, (height - 1u) & 255u);
    indexed_write(0x3d4, 0x13, stride / 2u);
    indexed_write(0x3d4, 0x18, 255);
    // Explicit palette via DAC; AC indices are identity for planar/CGA tests.
    (void)vga_ioport_read(vga_state, 0x3da);
    for (unsigned i = 0; i < 16; ++i) {
        vga_ioport_write(vga_state, 0x3c0, 0x20u | i);
        vga_ioport_write(vga_state, 0x3c0, i);
    }
    vga_ioport_write(vga_state, 0x3c0, 0x30);
    vga_ioport_write(vga_state, 0x3c0, modex ? 0x41 : 1);
    vga_ioport_write(vga_state, 0x3c0, 0x33);
    vga_ioport_write(vga_state, 0x3c0, 0);
    vga_ioport_write(vga_state, 0x3c0, 0x34);
    vga_ioport_write(vga_state, 0x3c0, 0);
    for (unsigned i = 0; i < 256; ++i) {
        if (modex) dac_write(i, ((i >> 5) & 7u) * 9u, ((i >> 2) & 7u) * 9u, (i & 3u) * 21u);
        else if (cga4) dac_write(i, i == 3 ? 63 : 0, i == 1 || i == 3 ? 63 : 0, i == 2 || i == 3 ? 63 : 0);
        else if (cga2 || !ega) dac_write(i, i ? 63 : 0, i ? 63 : 0, i ? 63 : 0);
        else dac_write(i, (i & 4u ? 42u : 0u) + (i & 8u ? 21u : 0u),
                       (i & 2u ? 42u : 0u) + (i & 8u ? 21u : 0u),
                       (i & 1u ? 42u : 0u) + (i & 8u ? 21u : 0u));
    }
    if (modex) {
        // Sequential addressing, one selected plane at a time.
        for (unsigned plane = 0; plane < 4; ++plane) {
            indexed_write(0x3c4, 2, 1u << plane);
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < stride; ++x) {
                    unsigned px = x * 4u + plane;
                    uint8_t color = y < 120 ? (px * 32u / width * 8u + y / 15u) :
                        ((px ^ y) & 8u ? 255u : 0u);
                    vga_mem_write(vga_state, y * stride + x, color);
                }
        }
        indexed_write(0x3c4, 2, 15);
    } else if (ega) {
        // VGA write mode 2: color index expands into the four planes.
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < stride; ++x) {
                unsigned color = y < 175 ? x * 16u / stride : ((x ^ (y >> 3)) & 1u ? 15u : 0u);
                vga_mem_write(vga_state, y * stride + x, color);
            }
        // Single-bit masks exercise plane ordering, not just solid groups.
        for (unsigned bit = 0; bit < 8; ++bit) {
            indexed_write(0x3ce, 8, 0x80u >> bit);
            (void)vga_mem_read(vga_state, 0);
            vga_mem_write(vga_state, 0, bit + 1u);
        }
        indexed_write(0x3ce, 8, 0xff);
    } else {
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < stride; ++x) {
                unsigned off = cga4 || cga2 ? 0x18000u + ((y & 1u) ? 0x2000u : 0u) + (y >> 1) * stride + x : y * stride + x;
                unsigned color = cga4 ? (y < 100 ? 0x55u * (x / 20u) : 0x1bu) :
                    (y < height / 2u ? ((x ^ y) & 1u ? 0xaau : 0x55u) : ((x ^ (y >> 3)) & 1u ? 255u : 0u));
                vga_mem_write(vga_state, off, color);
            }
    }
    // Distinguish a broken VGA aperture/write-mode path from a missed
    // scanout deadline. These samples come from the generated test pattern.
    if (ega) {
        if (svga_vram_read32(5u * 4u) != 0x000000ffu ||
            svga_vram_read32(75u * 4u) != 0xffffffffu) fail(6);
    } else if (cga2 || format == SVGA_LEGACY_MONO) {
        const unsigned second = cga2 ? 0x2000u : stride;
        if (svga_vram_read8(0) != 0x55u ||
            svga_vram_read8(second * 4u) != 0xaau) fail(6);
    }
    return true;
}

static bool setup_planar800(void) {
    vga_state = vga_init((char *)__svga_vram_start, SVGA_VRAM_BYTES,
                         NULL, 800, 600);
    dispi(VBE_DISPI_INDEX_XRES, 800);
    dispi(VBE_DISPI_INDEX_YRES, 600);
    dispi(VBE_DISPI_INDEX_BPP, 4);
    dispi(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_ENABLED);
    // A0000 aperture, sequential four-plane access, write mode 2.
    indexed_write(0x3c4, 2, 15);
    indexed_write(0x3ce, 1, 0);
    indexed_write(0x3ce, 3, 0);
    indexed_write(0x3ce, 5, 2);
    indexed_write(0x3ce, 8, 255);
    (void)vga_ioport_read(vga_state, 0x3da);
    for (unsigned i = 0; i < 16; ++i) {
        vga_ioport_write(vga_state, 0x3c0, 0x20u | i);
        vga_ioport_write(vga_state, 0x3c0, i);
        dac_write(i, (i & 4u ? 42u : 0u) + (i & 8u ? 21u : 0u),
                     (i & 2u ? 42u : 0u) + (i & 8u ? 21u : 0u),
                     (i & 1u ? 42u : 0u) + (i & 8u ? 21u : 0u));
    }
    vga_ioport_write(vga_state, 0x3c0, 0x30);
    vga_ioport_write(vga_state, 0x3c0, 1);
    vga_ioport_write(vga_state, 0x3c0, 0x34);
    vga_ioport_write(vga_state, 0x3c0, 0);
    dispi(VBE_DISPI_INDEX_BANK, 0);
    // 60000 plane words fit in the first 64 KiB VGA aperture. The
    // interleaved backing occupies 240000 bytes, not 60000 bytes.
    for (unsigned y = 0; y < 600; ++y)
        for (unsigned x = 0; x < 100; ++x) {
            unsigned color = y < 300 ? x * 16u / 100u :
                ((x ^ (y >> 3)) & 1u ? 15u : 0u);
            if (y == 599 || x == 99) color = 12;
            vga_mem_write(vga_state, y * 100u + x, color);
        }
    if (vga_state->vbe_line_offset != 400 ||
        svga_vram_read32(7u * 4u) != 0x000000ffu ||
        svga_vram_read32(59999u * 4u) != 0xffff0000u) fail(6);
    return true;
}

/* RPC-core register-to-scanout path. Publication does not wait for video.
 * Unsupported geometry remains blank. No guest VRAM writes or VGA resets. */
static bool prepare_register_scanout(void) {
    scan_request |= SCAN_UPDATING;
    __dmb();
    const uint16_t *r = vga_state->vbe_regs;
    unsigned phys = 0, next = SCAN_BLANK;
    bool ok = true;
    if (vga_get_mode(vga_state) == 0 || (vga_state->sr[1] & 0x20u)) {
        // Attribute-controller or sequencer display blanking.
    } else if (r[VBE_DISPI_INDEX_ENABLE] & VBE_DISPI_ENABLED) {
        unsigned w = r[VBE_DISPI_INDEX_XRES], h = r[VBE_DISPI_INDEX_YRES];
        unsigned bpp = r[VBE_DISPI_INDEX_BPP], stride = vga_state->vbe_line_offset;
        const uint8_t *tail = svga_vram_span(SVGA_VRAM_SRAM_BYTES, SVGA_VRAM_TAIL_BYTES);
        if (w == 800 && h == 600) {
            if (analog_output) goto unsupported;
            phys = 2;
        }
        if (bpp == 16 && w == WIDTH && h == HEIGHT && stride == WIDTH * 2u &&
            !r[VBE_DISPI_INDEX_X_OFFSET] && !r[VBE_DISPI_INDEX_Y_OFFSET]) {
            next = SCAN_RGB565;
        } else if (bpp == 16 && w == 320u && h == 240u && stride == 640u &&
                   !r[VBE_DISPI_INDEX_X_OFFSET] && !r[VBE_DISPI_INDEX_Y_OFFSET]) {
            next = SCAN_RGB565_320;
        } else if (bpp == 8) {
            uint64_t start = (uint64_t)r[VBE_DISPI_INDEX_Y_OFFSET] * stride +
                             r[VBE_DISPI_INDEX_X_OFFSET];
            ok = start < SVGA_VRAM_BYTES && svga_scanout_indexed(__svga_vram_start,
                    tail, w, h, stride, (uint32_t)start);
            next = SCAN_INDEXED;
            if (ok) setup_palette(false);
        } else if (bpp == 4 && phys == 2) {
            ok = svga_scanout_planar800(__svga_vram_start, tail, stride / 4u,
                    vga_state->vbe_start_addr, r[VBE_DISPI_INDEX_X_OFFSET] & 7u);
            next = SCAN_LEGACY;
            if (ok) setup_palette(true);
        } else goto unsupported;
    } else if (vga_get_mode(vga_state) == 1) {
        ok = prepare_text_scanout(); next = SCAN_TEXT;
        if (ok) setup_palette(true);
    } else {
        int w = 0, h = 0;
        int kind = vga_get_graphics_mode(vga_state, &w, &h);
        svga_legacy_format_t format;
        switch (kind) {
        case 1: format = SVGA_LEGACY_CGA4; break;
        case 2: format = SVGA_LEGACY_EGA; break;
        case 3: /* chain4 and Mode X share interleaved four-byte scanout */
        case 5: format = SVGA_LEGACY_MODEX; break;
        case 4: format = SVGA_LEGACY_CGA2; break;
        case 8: format = SVGA_LEGACY_MONO; break;
        default: goto unsupported;
        }
        ok = w > 0 && h > 0 && svga_scanout_legacy(__svga_vram_start, format,
            (unsigned)w, (unsigned)h, vga_get_line_offset(vga_state) * 2u,
            vga_get_start_addr(vga_state), vga_get_line_compare(vga_state),
            vga_get_panning(vga_state));
        next = SCAN_LEGACY;
        if (ok) setup_palette(format != SVGA_LEGACY_MODEX);
    }
    if (!ok) goto unsupported;
    video_phys_target = phys;
    request_scan_mode(next);
    return true;
unsupported:
    request_scan_mode(SCAN_BLANK);
    return false;
}

static bool setup_demo(unsigned demo) {
    request_scan_mode(SCAN_BLANK);
    if (demo == 0) {
        packed_mode();
        draw_pattern(svga_vram_has_tail());
        dispi(VBE_DISPI_INDEX_BANK, 0);
    } else if (demo == 1 || demo == 2) {
        if (!setup_indexed(demo == 1 ? 640u : 320u, demo == 1 ? 480u : 200u)) return false;
    } else if (demo == 3) {
        if (!setup_text()) return false;
    } else if (demo == 9) {
        if (!setup_planar800()) return false;
    } else if (demo == 10) {
        if (!setup_indexed(800, 600)) return false;
    } else {
        static const svga_legacy_format_t formats[] = {
            SVGA_LEGACY_EGA, SVGA_LEGACY_MODEX, SVGA_LEGACY_CGA4,
            SVGA_LEGACY_CGA2, SVGA_LEGACY_MONO
        };
        if (!setup_legacy(formats[demo - 4u])) return false;
    }
    if (!prepare_register_scanout()) return false;
    // Self-check: the demo ID is now used only to verify mode detection,
    // never to configure the renderer or choose physical timing.
    const unsigned expected = demo == 0 ? SCAN_RGB565 : demo == 3 ? SCAN_TEXT :
        (demo == 1 || demo == 2 || demo == 10) ? SCAN_INDEXED : SCAN_LEGACY;
    return (scan_request & 0xffu) == expected && video_phys_target == (demo >= 9 ? 2 : 0);
}

#if EXT_LINK_TEST
/* Reuse the tested VGA text overlay and the existing physical VRAM.
 * No VGA register writes, no DAC writes, no new renderer or framebuffer. */
static void prepare_osd_scanout(uint8_t mode) {
    _Static_assert(EXT_OSD_LEASE_BYTES <= SVGA_VRAM_SRAM_BYTES,
                   "OSD lease must fit guaranteed SRAM");
    if (mode == EXT_OSD_GUEST) {
        (void)prepare_register_scanout();
        return;
    }
    if (mode == EXT_OSD_BLANK) {
        request_scan_mode(SCAN_BLANK);
        return;
    }
    scan_request |= SCAN_UPDATING;
    __dmb();
    if (!svga_scanout_text(__svga_vram_start, EXT_OSD_COLS, EXT_OSD_ROWS,
            EXT_OSD_CHAR_HEIGHT, EXT_OSD_COLS,
            EXT_OSD_CELLS_OFFSET / EXT_OSD_CELL_BYTES, 0, 0,
            false, -1, -1, 0, 0, false)) {
        request_scan_mode(SCAN_BLANK);
        return;
    }
    for (unsigned i = 0; i < 16; ++i) {
        unsigned light = (i & 8u) ? 85u : 0u;
        unsigned r = ((i & 4u) ? 170u : 0u) + light;
        unsigned g = ((i & 2u) ? 170u : 0u) + light;
        unsigned b = ((i & 1u) ? 170u : 0u) + light;
        if (i == 6) g = 85u; /* CGA brown */
        svga_scanout_color(i, r, g, b, true, analog_output);
    }
    palette_style = 0; /* restore actual guest palette even if DAC is clean */
    video_phys_target = 0;
    request_scan_mode(SCAN_TEXT);
}

/* Put transport and recovery storage in SCRATCH_Y, not VIDEO_WORK.
 * Core 1 is the only reader/writer. Keep the last reply across discovery. */
static ext_wire_buffers link_buffers __scratch_y("ext_link_buffers");
static ext_session guest_session __scratch_y("ext_guest_session");
/* Set once a HOST has changed the display (a guest operation or a new
 * session). A HOST gone for HOST_LOST_US after that: a watchdog restart,
 * back to the boot picture; the HOST restores the registers when it is
 * back (ext_host_client.c). Brief link losses are recovered as before. */
static bool host_owned_display;
enum { HOST_LOST_US = 2000000u };
/* First failure since the last BUILD report. A failed follow-up probe
 * must not overwrite the operational failure that triggered discovery. */
static uint8_t link_fault[4]; /* wire, RX, mask, nominal MBd */
static void link_record_fault(unsigned wire, const ext_link_config *config) {
    if(link_fault[0]) return;
    link_fault[0]=(uint8_t)wire;
    link_fault[1]=(uint8_t)ext_sio_rx_error();
    link_fault[2]=config->mask;
    link_fault[3]=(uint8_t)(config->baud/1000000u);
}
static ext_rpc_status link_dispatch(void *opaque, const uint8_t *request, size_t request_len,
        uint8_t *reply, size_t reply_capacity, size_t *reply_len) {
    // Report the actual SLAVE configuration, not an opaque source hash.
    if (request_len && request[0] == EXT_WIRE_TEST_BUILD) {
        *reply_len = 0;
        if (request_len != EXT_RPC_HEADER || request[1] ||
            request[3] != EXT_RPC_EXPECT || reply_capacity < EXT_RPC_HEADER + EXT_LINK_BUILD_BYTES)
            return EXT_RPC_BAD_FRAME;
        ext_rpc_header(reply, request[0], EXT_LINK_BUILD_BYTES, request[2], EXT_RPC_RESPONSE, EXT_RPC_OK);
        uint8_t *info = reply + EXT_RPC_HEADER;
        ext_put16(info, EXT_LINK_REVISION);
        ext_put16(info + 2, CPU_CLOCK_MHZ);
        ext_put16(info + 4, PSRAM_MAX_FREQ_MHZ);
        info[6] = (SLAVE_PSRAM ? 1u : 0u) | (FORCE_VGA ? 2u : 0u) |
                   (FORCE_HDMI ? 4u : 0u);
        for(unsigned i=0;i<4;++i) info[7+i]=link_fault[i];
        *reply_len = EXT_RPC_HEADER + EXT_LINK_BUILD_BYTES;
        return EXT_RPC_OK;
    }
    // Transport-only training command. No VGAState or VRAM side effects.
    if (request_len && request[0] == EXT_WIRE_TEST_ECHO) {
        *reply_len = 0;
        if (request_len != EXT_RPC_FRAME || request[1] != EXT_RPC_PAYLOAD ||
            request[3] != EXT_RPC_EXPECT || reply_capacity < EXT_RPC_FRAME)
            return EXT_RPC_BAD_FRAME;
        ext_rpc_header(reply, EXT_WIRE_TEST_ECHO, EXT_RPC_PAYLOAD, request[2],
                       EXT_RPC_RESPONSE, EXT_RPC_OK);
        for (unsigned i = EXT_RPC_HEADER; i < EXT_RPC_FRAME; ++i) reply[i] = request[i];
        *reply_len = EXT_RPC_FRAME;
        return EXT_RPC_OK;
    }
    if (request_len && request[0] == EXT_WIRE_TEST_CLOSE) {
        *reply_len = 0;
        if (request_len != EXT_RPC_HEADER || request[1] ||
            request[3] != EXT_RPC_EXPECT || reply_capacity < EXT_RPC_HEADER)
            return EXT_RPC_BAD_FRAME;
        ext_rpc_header(reply, EXT_WIRE_TEST_CLOSE, 0, request[2], EXT_RPC_RESPONSE, EXT_RPC_OK);
        *reply_len = EXT_RPC_HEADER;
        return EXT_RPC_OK;
    }
    svga_rpc_context *ctx = opaque;
    if (request_len && (request[0] == EXT_WIRE_SESSION_BEGIN ||
                        (!ext_session_control_fn(request[0]) &&
                         request[0] != EXT_FN_GET_INFO)))
        host_owned_display = true;
    if (request_len && ext_session_control_fn(request[0])) {
        ext_rpc_status result = ext_session_control(&guest_session,request,request_len,
                                                   reply,reply_capacity,reply_len);
        /* BEGIN abandons the old guest session, unlike HELLO/QUERY recovery.
         * The new HOST will initialise VGA; an old scratch lease cannot be
         * restored after the previous HOST has lost its backup. */
        if (result == EXT_RPC_OK && request[0] == EXT_WIRE_SESSION_BEGIN &&
            ctx->osd_mode != EXT_OSD_GUEST) {
            ctx->osd_mode = EXT_OSD_GUEST;
            ctx->display_dirty = false;
            prepare_osd_scanout(EXT_OSD_GUEST);
        }
        return result;
    }
    const bool guest = request_len && request[0] != EXT_FN_GET_INFO;
    if (guest && !ext_session_accept(&guest_session,request,request_len)) {
        *reply_len=0;
        return EXT_RPC_BAD_FRAME;
    }
    ext_rpc_status result = svga_rpc_dispatch(ctx, request, request_len, reply, reply_capacity, reply_len);
    if (ctx->display_dirty) {
        ctx->display_dirty = false;
        // Finish RPC-side publication before replying: the next frame can
        // arrive immediately after the response, with no slow handshake.
        prepare_osd_scanout(ctx->osd_mode);
    }
    /* Commit after the handler and publication, BEFORE sending its ACK. */
    if (guest) ext_session_commit(&guest_session,reply,*reply_len);
    return result;
}
static void rpc_link_loop(void) {
    guest_session=(ext_session){0};
    if (!ext_sio_init()) fail(8);
    if (!setup_text() || !prepare_register_scanout()) fail(5);
    svga_rpc_context ctx = {.vga = vga_state, .output_800x600 = !analog_output};
    static const ext_wire_io io = {ext_sio_send, ext_sio_receive,
                                   ext_sio_finish_tx, ext_sio_finish_rx,
                                   ext_sio_send16, ext_sio_receive16,
                                   ext_sio_send_block_crc, ext_sio_receive_block};
    for (;;) {
        ext_link_config config;
        ext_sio_led(1);
        if (!ext_sio_discover_slave(&config, host_owned_display ? HOST_LOST_US : 0u)) {
            if (host_owned_display) watchdog_reboot(0, 0, 0);
        } else {
            if (!ext_wire_accept(&io,NULL)) {
                link_record_fault(EXT_SLAVE_HELLO,&config);
            } else for (;;) {
                if (!ext_wire_slave(&io,NULL,&link_buffers,link_dispatch,&ctx)) {
                    link_record_fault(ext_wire_slave_error(),&config);
                    break;
                }
                if(link_buffers.request[0] == EXT_WIRE_TEST_BUILD &&
                   link_buffers.reply[3] == EXT_RPC_RESPONSE)
                    for(unsigned i=0;i<4;++i) link_fault[i]=0;
                ext_sio_led(0);
                if (link_buffers.request[0] == EXT_WIRE_TEST_CLOSE) break;
            }
        }
        ext_sio_idle();
    }
}
#endif

static void rpc_core_main(void) {
    // The same RPC dispatcher and VGAState will serve the EXT transport.
    // This self-test now executes on Core 1 while Core 0 is scanning black.
    if (!svga_rpc_selftest(vga_state)) fail(7);
    vga_state = vga_init((char *)__svga_vram_start, SVGA_VRAM_BYTES,
                         NULL, HSTX_VIDEO_WIDTH, HSTX_VIDEO_HEIGHT);
#if EXT_LINK_TEST
    rpc_link_loop();
#else
    unsigned demo = 0;
    if (!setup_demo(demo)) fail(5);
    gpio_put(PICO_DEFAULT_LED_PIN, 1);
    uint32_t changed_at = time_us_32();
    uint32_t restart_base = hstx_video_restart_count;
    bool led_ok = true;
    for (;;) {
        // Latch a failure for this demo, not for all subsequent modes.
        if (led_ok && (!hstx_video_is_running() || hstx_video_restart_count != restart_base)) {
            led_ok = false;
            gpio_put(PICO_DEFAULT_LED_PIN, 0);
        }
        const uint32_t demo_us = demo >= 9 ? 8000000u : 4000000u;
        if ((uint32_t)(time_us_32() - changed_at) >= demo_us) {
            // Core 1 never waits for the video core. It may still display the
            // preceding frame while this core starts writing new VRAM.
            // Analog HSTX packet format is still limited to 640 pixels.
            demo = (demo + 1u) % (analog_output ? 9u : 11u);
            restart_base = hstx_video_restart_count;
            led_ok = true;
            gpio_put(PICO_DEFAULT_LED_PIN, 1);
            if (!setup_demo(demo)) fail(5);
            changed_at = time_us_32();
        }
        tight_loop_contents();
    }
#endif
}

int main(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, 0);
    vreg_disable_voltage_limit();
    vreg_set_voltage(CPU_VOLTAGE);
    sleep_ms(100);
    svga_flash_clock();
    if (!set_sys_clock_khz(CPU_CLOCK_MHZ * 1000, false)) fail(1);
    if ((uintptr_t)__svga_vram_end - (uintptr_t)__svga_vram_start != SVGA_VRAM_SRAM_BYTES) fail(2);
    void *tail = NULL;
#if SLAVE_PSRAM
    // Same boot probe as murm386: memory is optional, and the uncached
    // alias is used so a CPU/DMA client cannot see an incoherent cache line.
    const uint cs = get_psram_pin();
    psram_init(cs);
    size_t size = psram_detect_size();
    if (!size) {
        psram_reset_init(cs);
        size = psram_detect_size();
    }
    unsigned psram_detail = 0;
    bool psram_ok = psram_boot_test(size);
#ifdef BOARD_C0
    if (!psram_ok) psram_ok = c0_psram_retry(cs, &size, &psram_detail);
#endif
    if (psram_ok) tail = (void *)0x15000000u;
#endif
    svga_vram_init(__svga_vram_start, tail);
    if (!vram_test()) {
        // A marginal PSRAM must not prevent the SRAM-only adapter from booting.
        svga_vram_init(__svga_vram_start, NULL);
        if (!vram_test()) fail(2);
    }
#if SLAVE_PSRAM
    if (!svga_vram_has_tail()) {
        psram_set_detected_size(0);
#ifdef BOARD_C0
        if (psram_ok) psram_detail = 4; /* VRAM tail integration test failed */
#endif
    }
    psram_boot_signal(svga_vram_has_tail(), psram_detail);
#endif
    svga_vram_fill(0, 0, SVGA_VRAM_BYTES);
    vga_state = vga_init((char *)__svga_vram_start, SVGA_VRAM_BYTES,
                         NULL, HSTX_VIDEO_WIDTH, HSTX_VIDEO_HEIGHT);
    if (!vga_state_test()) fail(4);
    vga_state = vga_init((char *)__svga_vram_start, SVGA_VRAM_BYTES,
                         NULL, HSTX_VIDEO_WIDTH, HSTX_VIDEO_HEIGHT);
    init_vga_lut();
#if FORCE_VGA
    analog_output = true;
#elif FORCE_HDMI
    analog_output = false;
#else
    analog_output = hstx_video_probe_vga();
#endif
    hstx_video_set_vga(analog_output);
    clock_configure_int_divider(clk_hstx, 0, CLOCKS_CLK_HSTX_CTRL_AUXSRC_VALUE_CLK_SYS,
                               clock_get_hz(clk_sys), 4);
    hstx_video_set_line_callback(render_line);
    hstx_video_set_vsync_callback(publish_scan_mode);
    if (!hstx_video_init() || !hstx_video_start()) fail(3);
    multicore_launch_core1(rpc_core_main);
    // The DMA IRQ owns video work; do not busy-fetch FLASH on the idle core.
    for (;;) __wfi();
}
