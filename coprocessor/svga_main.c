/* Autonomous SVGA512 bring-up: no x86, filesystem, USB or EXT link yet. */
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/vreg.h"
#include "board_config.h"
#include "hstx_video.h"
#include "svga_vram.h"
#if SLAVE_PSRAM
#include "psram_init.h"
#endif

extern uint8_t __svga_vram_start[];
extern uint8_t __svga_vram_end[];
int psram_cs_override = -1;
volatile uint8_t video_phys_target, video_phys_cur;

#define WIDTH 640u
#define HEIGHT 400u
#define TOP ((HSTX_VIDEO_HEIGHT - HEIGHT) / 2u)
_Static_assert(WIDTH * HEIGHT * 2u == SVGA_VRAM_SRAM_BYTES, "RGB565 must fill SRAM VRAM exactly");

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
static void __attribute__((noinline, section(".scratch_x.svga_render")))
render_line(uint32_t line, hstx_video_packet_t *packet) {
    if (line < TOP || line >= TOP + HEIGHT) {
        // DVI's active packet initializer already cleared its payload.
        if (analog_output)
            for (unsigned x = 0; x < WIDTH; ++x) packet->payload.vga[x] = 0;
        return;
    }
    const uint32_t offset = (line - TOP) * WIDTH * 2u;
    // This mode starts at zero and ends exactly at the reserved boundary.
    // Never use guest addresses as raw SRAM pointers outside this range.
    if (analog_output) {
        const uint16_t *src = (const uint16_t *)(__svga_vram_start + offset);
        for (unsigned x = 0; x < WIDTH; ++x) {
            uint32_t p = src[x];
            packet->payload.vga[x] = vga5[p & 31u] |
                (vga6[(p >> 5) & 63u] << 2) | (vga5[p >> 11] << 4);
        }
    } else {
        const uint32_t *src = (const uint32_t *)(__svga_vram_start + offset);
        for (unsigned x = 0; x < WIDTH / 2u; ++x)
            packet->payload.pairs[x] = bgr555_pair(src[x]);
    }
}

/* Existing HSTX backend hooks: no x86 VGA register/OSD frontend yet. */
void __time_critical_func(hdmi_hstx_prepare_lines)(const hstx_timing_t *timing) { (void)timing; }
void __time_critical_func(hdmi_hstx_line_begin)(unsigned line, const hstx_timing_t *timing) { (void)line; (void)timing; }
void __time_critical_func(hdmi_hstx_line_end)(void) {}

static void draw_pattern(bool tail_ok) {
    uint16_t *fb = (uint16_t *)__svga_vram_start;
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
            fb[y * WIDTH + x] = color;
        }
    }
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
    if (size >= SVGA_VRAM_TAIL_BYTES) tail = (void *)0x15000000u;
#endif
    svga_vram_init(__svga_vram_start, tail);
    if (!vram_test()) {
        // A marginal PSRAM must not prevent the SRAM-only adapter from booting.
        svga_vram_init(__svga_vram_start, NULL);
        if (!vram_test()) fail(2);
    }
    svga_vram_fill(0, 0, SVGA_VRAM_BYTES);
    init_vga_lut();
    draw_pattern(svga_vram_has_tail());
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
    if (!hstx_video_init() || !hstx_video_start()) fail(3);
    gpio_put(PICO_DEFAULT_LED_PIN, 1);
    for (;;) {
        // The video ISR owns the DMA pipeline. LED turns off on first restart.
        if (!hstx_video_is_running() || hstx_video_restart_count) gpio_put(PICO_DEFAULT_LED_PIN, 0);
        tight_loop_contents();
    }
}
