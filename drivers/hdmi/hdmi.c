#include "../../src/video_profile.h"
#include "../../src/compat/frank/scanout.h"
#include "../../src/compat/frank/text_overlay.h"
#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <stdalign.h>
#include <hardware/dma.h>
#if defined(PICO_RP2350) && PICO_RP2350
#include <hardware/structs/dma_debug.h>
#endif
#include <hardware/pio.h>
#include <pico/time.h>
#include <pico/multicore.h>
#include <hardware/clocks.h>
#include "hardware/structs/bus_ctrl.h"
#include <arm_acle.h>

#include "vga.h"
#include "../../src/vbe_truecolor.h"
#include "../../src/vbe_indexed.h"
#include "vga_osd.h"
#include "vga_hw.h"
#include "vga_text_attr.h"
#include "vga_tga.h"
#include "hdmi.h"
#include "font8x16.h"
#include "font8x8.h"
#if defined(M2P2_HSTX_AUDIO)
#include "hstx_video.h"
#endif

/* Shared SRAM-resident memset from src/dos_api.c. */
void *nf_memset(void *ptr, int value, size_t len);
#if defined(M2P2_HSTX_AUDIO)
void *dos_api_memcpy(void *dst, const void *src, size_t len);
#endif

//PIO параметры
static uint offs_prg0 = 0;
static uint offs_prg1 = 0;

//SM
static int SM_video = -1;
static int SM_conv = -1;

//активный видеорежим
extern int current_mode;  // Default text mode

//буфер  палитры 256 цветов в формате R8G8B8
extern uint32_t palette_a[256];

#define SCREEN_WIDTH (320)
#define SCREEN_HEIGHT (240)

#ifdef MURM_EXT_HOST
#define GFX_BUFFER_SIZE HOST_LOCAL_VIDEO_BYTES
#else
#define GFX_BUFFER_SIZE (256u * 1024u)
#endif
extern uint8_t gfx_buffer[GFX_BUFFER_SIZE];
extern int text_cols;
// Stride in *character cells* (uint32_t per cell in gfx_buffer text layout).
// For VGA CRTC Offset (0x13): cells_per_row = cr13 * 2 (80-col -> 40*2, 40-col -> 20*2).
extern int text_stride_cells;
// Direct pointer to VGA register state (set once by core0 after vga_init).
// ISR reads cr[], ar[] directly at the right moment — no volatile intermediates.
extern VGAState *vga_state;
// Per-frame values latched by ISR from vga_state->cr[] late in vblank
extern uint16_t frame_vram_offset;
extern uint8_t  frame_pixel_panning;
extern int      frame_line_compare;
// Cursor state
extern int cursor_x, cursor_y;
extern int cursor_start, cursor_end;
extern int cursor_blink_state;
extern volatile unsigned vga_text_blink_state;

#include "vga_hercules.h"

extern int active_start;
extern int active_end;
extern unsigned text_line_shift;

#if DIAG
extern volatile uint32_t dos_diag_code;
extern volatile uint32_t dos_diag_kernel_code;

/* Same diagnostic latch as VGA, rendered in the normally blank top border. */
static inline void __time_critical_func(render_diag_border_hdmi)(
    uint32_t line, uint8_t *output_buffer)
{
    uint32_t code;
    const char *prefix;
    uint32_t glyph_line;

    if (active_start < 40)
        return;

    if (line >= 2 && line < 18) {
        code = dos_diag_code;
        prefix = "APP:";
        glyph_line = line - 2;
    } else if (line >= 22 && line < 38) {
        code = dos_diag_kernel_code;
        prefix = "KRN:";
        glyph_line = line - 22;
    } else {
        return;
    }

    if (!code)
        return;

    static const char hex[] = "0123456789ABCDEF";
    const uint8_t fg = 0x0f;
    const uint8_t bg = 0x00;
    const int x0 = 8;

    for (int col = 0; col < 12; ++col) {
        char ch = (col < 4)
            ? prefix[col]
            : hex[(code >> ((11 - col) * 4)) & 0x0f];

        uint8_t glyph = font_8x16[(uint8_t)ch * 16 + glyph_line];
        uint8_t *d = output_buffer + x0 + col * 8;
        for (int bit = 0; bit < 8; ++bit)
            d[bit] = (glyph & (1u << bit)) ? fg : bg;
    }
}
#endif

extern int gfx_submode;
extern int gfx_width;
extern int gfx_height;
extern int gfx_line_offset;  // Words per line (40 for 320px EGA, 80 for 640px)
extern int gfx_sram_stride;  // Words per line in SRAM buffer (width/8 + 1)

extern volatile uint32_t frame_update_request;

// #define HDMI_WIDTH 480 //480 Default
// #define HDMI_HEIGHT 644 //524 Default
// #define HDMI_HZ 52 //60 Default

//DMA каналы
//каналы работы с первичным графическим буфером
static int dma_chan_ctrl;
static int dma_chan;
//каналы работы с конвертацией палитры
static int dma_chan_pal_conv_ctrl;
static int dma_chan_pal_conv;

//DMA буферы
//основные строчные данные
// 4 line buffers for 2-line-ahead rendering (prevents DMA underflow)
static uint32_t* __scratch_y("hdmi_ptr_3") dma_lines[4] = { NULL,NULL,NULL,NULL };
static uint32_t* __scratch_y("hdmi_ptr_4") DMA_BUF_ADDR[4];
// Line buffers live in the VGA driver's SCRATCH_Y block (outputs are
// exclusive): 640x480 4 x 400 bytes, 800x600 2 x up to 528 bytes,
// 720x480 2 x 400 bytes.
extern uint32_t video_lines[];
#define HDMI_LINE_WORDS      100u
#define HDMI_SVGA_BUF_WORDS  132u   // 528 / 4

// 800x600 (VBE 102h) and 720x480 (Hercules) state, owned by vga_hw.c
extern volatile uint8_t video_phys_target, video_phys_cur;
extern volatile uint32_t video_phys_div;
extern uint16_t svga_line_px, svga_hs_px, svga_active_x;
extern uint16_t svga_height, svga_lines_total, svga_vs_begin, svga_vs_end;
extern bool svga_negative;
void video_latch_frame(int visible);
#if defined(M2P2_HSTX_AUDIO)
void video_latch_start_address(void);
void video_latch_frame_aux(int visible);
#endif

//ДМА палитра для конвертации
//в хвосте этой памяти выделяется dma_data
alignas(4096) uint32_t conv_color[1024];
uint32_t conv_color2[1024]; // backup to fast restore pallete
bool required_to_repair_text_pal = false;

//индекс, проверяющий зависание
static uint32_t irq_inx = 0;


//функции и константы HDMI

#define HDMI_CTRL_0 (252)
#define HDMI_CTRL_1 (253)
#define HDMI_CTRL_2 (254)
#define HDMI_CTRL_3 (255)

// Four consecutive pair indices per TX FIFO word. Autopull refills
// OSR after 32 bits; OUT Y consumes one little-endian byte at a time.
uint16_t pio_program_instructions_conv_HDMI[] = {
    0x6048, //  0: out    y, 8
    0x4048, //  1: in     y, 8
    0x4034, //  2: in     x, 20
    0x8020, //  3: push   block
};


const struct pio_program pio_program_conv_addr_HDMI = {
    .instructions = pio_program_instructions_conv_HDMI,
    .length = 4,
    .origin = -1,
};

//программа видеовывода
static const uint16_t instructions_PIO_HDMI[] = {
    0x7006, //  0: out    pins, 6         side 2
    0x7006, //  1: out    pins, 6         side 2
    0x7006, //  2: out    pins, 6         side 2
    0x7006, //  3: out    pins, 6         side 2
    0x7006, //  4: out    pins, 6         side 2
    0x6806, //  5: out    pins, 6         side 1
    0x6806, //  6: out    pins, 6         side 1
    0x6806, //  7: out    pins, 6         side 1
    0x6806, //  8: out    pins, 6         side 1
    0x6806, //  9: out    pins, 6         side 1
};

static const struct pio_program program_PIO_HDMI = {
    .instructions = instructions_PIO_HDMI,
    .length = 10,
    .origin = -1,
};

static uint64_t __time_critical_func(get_ser_diff_data)(const uint16_t dataR, const uint16_t dataG, const uint16_t dataB) {
    uint64_t out64 = 0;
    for (int i = 0; i < 10; i++) {
        out64 <<= 6;
        if (i == 5) out64 <<= 2;
#ifdef BOARD_PC
        uint8_t bG = (dataR >> (9 - i)) & 1;
        uint8_t bR = (dataG >> (9 - i)) & 1;
#else
        uint8_t bR = (dataR >> (9 - i)) & 1;
        uint8_t bG = (dataG >> (9 - i)) & 1;
#endif
        uint8_t bB = (dataB >> (9 - i)) & 1;

        bR |= (bR ^ 1) << 1;
        bG |= (bG ^ 1) << 1;
        bB |= (bB ^ 1) << 1;

        if (HDMI_PIN_invert_diffpairs) {
            bR ^= 0b11;
            bG ^= 0b11;
            bB ^= 0b11;
        }
        uint8_t d6;
        if (HDMI_PIN_RGB_notBGR) {
            d6 = (bR << 4) | (bG << 2) | (bB << 0);
        }
        else {
            d6 = (bB << 4) | (bG << 2) | (bR << 0);
        }


        out64 |= d6;
    }
    return out64;
}

#if !defined(M2P2_HSTX_AUDIO)
/* DVI 1.0 Fig. 3-5, starting at zero disparity. Bits 9:0 are the
 * symbol, bits 13:10 its ones count. Constant table in flash. */
static const uint16_t hdmi_zero_rd[256] = {
    0x0500, 0x25ff, 0x21fe, 0x0901, 0x1dfc, 0x0d03, 0x0902, 0x21fd,
    0x19f8, 0x1107, 0x0d06, 0x1df9, 0x0904, 0x21fb, 0x1dfa, 0x0d05,
    0x15f0, 0x150f, 0x110e, 0x19f1, 0x0d0c, 0x1df3, 0x19f2, 0x110d,
    0x0908, 0x21f7, 0x1df6, 0x0d09, 0x19f4, 0x110b, 0x1e5f, 0x0ea0,
    0x11e0, 0x191f, 0x151e, 0x15e1, 0x111c, 0x19e3, 0x15e2, 0x151d,
    0x0d18, 0x1de7, 0x19e6, 0x1119, 0x15e4, 0x151b, 0x1a4f, 0x12b0,
    0x0910, 0x21ef, 0x1dee, 0x0d11, 0x19ec, 0x1113, 0x1647, 0x16b8,
    0x15e8, 0x1517, 0x1243, 0x1abc, 0x0e41, 0x1ebe, 0x22bf, 0x0a40,
    0x0dc0, 0x1d3f, 0x193e, 0x11c1, 0x153c, 0x15c3, 0x11c2, 0x193d,
    0x1138, 0x19c7, 0x15c6, 0x1539, 0x11c4, 0x193b, 0x1e6f, 0x0e90,
    0x0d30, 0x1dcf, 0x19ce, 0x1131, 0x15cc, 0x1533, 0x1a67, 0x1298,
    0x11c8, 0x1937, 0x1663, 0x169c, 0x1261, 0x1a9e, 0x1e9f, 0x0e60,
    0x0920, 0x21df, 0x1dde, 0x0d21, 0x19dc, 0x1123, 0x1e77, 0x0e88,
    0x15d8, 0x1527, 0x1a73, 0x128c, 0x1671, 0x168e, 0x1a8f, 0x1270,
    0x11d0, 0x192f, 0x1e7b, 0x0e84, 0x1a79, 0x1286, 0x1687, 0x1678,
    0x1e7d, 0x0e82, 0x1283, 0x1a7c, 0x0e81, 0x1e7e, 0x227f, 0x0a80,
    0x0980, 0x217f, 0x1d7e, 0x0d81, 0x197c, 0x1183, 0x0d82, 0x1d7d,
    0x1578, 0x1587, 0x1186, 0x1979, 0x0d84, 0x1d7b, 0x1a2f, 0x12d0,
    0x1170, 0x198f, 0x158e, 0x1571, 0x118c, 0x1973, 0x1627, 0x16d8,
    0x0d88, 0x1d77, 0x1223, 0x1adc, 0x0e21, 0x1ede, 0x22df, 0x0a20,
    0x0d60, 0x1d9f, 0x199e, 0x1161, 0x159c, 0x1563, 0x1a37, 0x12c8,
    0x1198, 0x1967, 0x1633, 0x16cc, 0x1231, 0x1ace, 0x1ecf, 0x0e30,
    0x0d90, 0x1d6f, 0x1a3b, 0x12c4, 0x1639, 0x16c6, 0x1ac7, 0x1238,
    0x1a3d, 0x12c2, 0x16c3, 0x163c, 0x12c1, 0x1a3e, 0x1e3f, 0x0ec0,
    0x0940, 0x21bf, 0x1dbe, 0x0d41, 0x19bc, 0x1143, 0x1617, 0x16e8,
    0x15b8, 0x1547, 0x1213, 0x1aec, 0x0e11, 0x1eee, 0x22ef, 0x0a10,
    0x11b0, 0x194f, 0x161b, 0x16e4, 0x1219, 0x1ae6, 0x1ee7, 0x0e18,
    0x161d, 0x16e2, 0x1ae3, 0x121c, 0x16e1, 0x161e, 0x1a1f, 0x12e0,
    0x0da0, 0x1d5f, 0x120b, 0x1af4, 0x0e09, 0x1ef6, 0x22f7, 0x0a08,
    0x120d, 0x1af2, 0x1ef3, 0x0e0c, 0x1af1, 0x120e, 0x160f, 0x16f0,
    0x0e05, 0x1efa, 0x22fb, 0x0a04, 0x1ef9, 0x0e06, 0x1207, 0x1af8,
    0x22fd, 0x0a02, 0x0e03, 0x1efc, 0x0a01, 0x22fe, 0x26ff, 0x0600,
};

/* Each palette entry must work after any other entry. Return to zero
 * disparity after two pixels, independently on each colour lane.
 * All 32 x 32 pairs of upper-five-bit groups admit a solution. Search
 * only at palette update time and minimize squared component error. */
static uint32_t hdmi_balanced_lane(int a, int b) {
    unsigned best = 99;
    uint32_t result = 0;
    for (int x = a & ~7; x < (a & ~7) + 8; ++x) {
        unsigned dx = (x - a) * (x - a);
        if (dx >= best) continue;
        unsigned first = hdmi_zero_rd[x];
        int rd = (int)(first >> 10) - 5;
        for (int y = b & ~7; y < (b & ~7) + 8; ++y) {
            unsigned cost = dx + (y - b) * (y - b);
            if (cost >= best) continue;
            unsigned second = hdmi_zero_rd[y];
            int delta = (int)(second >> 10) - 5;
            /* Same-sign disparity needs the alternate symbol. Bit 8
             * selects XOR/XNOR and is preserved. Bit 9 signals inversion. */
            if (rd * delta > 0) {
                delta = ((second & 0x100u) ? 1 : -1) - delta;
                second ^= 0x2ffu;
            }
            if (rd + delta) continue;
            result = (first & 1023u) | ((second & 1023u) << 16);
            if (!cost) return result;
            best = cost;
        }
    }
    return result;
}

static void hdmi_store_pair(unsigned i, uint32_t r, uint32_t g, uint32_t b) {
    uint64_t *dst = (uint64_t *)conv_color + 2u * i;
    dst[0] = get_ser_diff_data(r & 1023u, g & 1023u, b & 1023u);
    dst[1] = get_ser_diff_data(r >> 16, g >> 16, b >> 16);
}
#endif

static void pio_set_x(PIO pio, const int sm, uint32_t v) {
    uint instr_shift = pio_encode_in(pio_x, 4);
    uint instr_mov = pio_encode_mov(pio_x, pio_isr);
    for (int i = 0; i < 8; i++) {
        const uint32_t nibble = (v >> (i * 4)) & 0xf;
        pio_sm_exec(pio, sm, pio_encode_set(pio_x, nibble));
        pio_sm_exec(pio, sm, instr_shift);
    }
    pio_sm_exec(pio, sm, instr_mov);
}

#define is_hdmi_sync(c) (c >= HDMI_CTRL_0)
#if defined(M2P2_HSTX_AUDIO)
#define ob(x) (*output_buffer++ = (uint8_t)(x))
#else
/* Four 8-bit palette indices are occupied by TMDS control symbols.
 * A fixed substitution of 251 makes Windows white (255) look yellow.
 * Resolve those indices to the nearest *actual* DAC colour below 252.
 * A standard Windows palette has exact duplicates of the static colours
 * in its colour cube (in particular index 225 is white). */
static volatile uint8_t hdmi_vga256_remap[4];

void hdmi_update_vga256_remap(const uint8_t *palette)
{
    for (unsigned i = HDMI_CTRL_0; i < 256u; ++i) {
        const int r = palette[i * 3u + 0u];
        const int g = palette[i * 3u + 1u];
        const int b = palette[i * 3u + 2u];
        unsigned best = 0;
        int best_error = 0x7fffffff;
        for (unsigned j = 0; j < HDMI_CTRL_0; ++j) {
            const int dr = r - (int)palette[j * 3u + 0u];
            const int dg = g - (int)palette[j * 3u + 1u];
            const int db = b - (int)palette[j * 3u + 2u];
            const int error = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
            if (error < best_error) {
                best_error = error;
                best = j;
                if (error == 0)
                    break;
            }
        }
        hdmi_vga256_remap[i - HDMI_CTRL_0] = (uint8_t)best;
    }
}

#define ob(x) do { \
    const uint8_t c = (uint8_t)(x); \
    *output_buffer++ = is_hdmi_sync(c) ? hdmi_vga256_remap[c - HDMI_CTRL_0] : c; \
} while (0)
#endif

/*
 * Pixel-pair palette (text, OSD, EGA 640): one index carries two 16-colour
 * pixels, (left << 4) | right. Indices 252..255 are the TMDS control
 * symbols, so the pairs (15,12)..(15,15) cannot sit there. Packed
 * 8bpp uses the nearest-colour remap above; pixel pairs use obp() below.
 *
 * Those four pairs are stored at 0xBC..0xBF instead (pair ^ 0x40), and
 * obp() sends them there. The pairs (11,12)..(11,15) give up their slots:
 * ordinary blink-enabled text and OSD cannot produce them. With bright
 * backgrounds enabled, or in EGA graphics, these four pairs are approximated
 * with the left pixel white. Black stays at 0, so blank fills still work, and
 * obp() is branchless, about the cost of ob().
 */
#define HDMI_PAIR_MOVE 0x40u
/* Branchless: (c + 4) >> 8 is 1 exactly for c = 252..255 */
static inline __attribute__((always_inline)) uint8_t hdmi_pair_index(uint8_t pair) {
#if defined(M2P2_HSTX_AUDIO)
    return pair;
#else
    return (uint8_t)(pair ^ (((pair + 4u) >> 8) * HDMI_PAIR_MOVE));
#endif
}

#define obp(x) (*output_buffer++ = hdmi_pair_index(x))

typedef uint32_t __attribute__((may_alias)) hdmi_text_word;

typedef enum {
    TEXT_PIO,
    TEXT_HSTX_HDMI,
    TEXT_HSTX_VGA,
} TextOutput;

#if defined(M2P2_HSTX_AUDIO)
static uint32_t hstx_text_palette[256], hstx_vga_text_palette[16];
#endif

// The constant output format lets the compiler specialize the hot glyph loop.
static inline __attribute__((always_inline)) void render_text_line_to(
        uint32_t line, hdmi_text_word *out, TextOutput output) {
    const bool cga_font = vga_state && vga_state->cga_text_cols;
    int char_height = cga_font ? 8 : vga_get_char_height(vga_state);
    if (char_height <= 0 || char_height > 32)
        char_height = 16;

    const unsigned shift = text_line_shift;
    line >>= shift;
    uint32_t char_row = line / (uint32_t)char_height;
    uint32_t glyph_line = line % (uint32_t)char_height;
    uint32_t text_rows = ((uint32_t)(active_end - active_start) >> shift) / (uint32_t)char_height;

    int cols = text_cols;
    int double_h = (cols == 40);  // 40 columns => 2x horizontal scaling
    const unsigned blink = vga_text_blink_state;
    const unsigned underline = vga_text_underline_key(vga_state ? vga_state->cr[0x14] : 0x1fu,
                                                      glyph_line);
    const bool mono = vga_state && vga_text_is_mono(vga_state->ar[0x10]);

    if (char_row < text_rows) {
        // Use snapped start address for the frame (prevents mid-frame tearing).
#ifdef MURM_EXT_HOST
        const uint16_t *cells = (const uint16_t *)gfx_buffer;
        const uint32_t first = frame_vram_offset + char_row * (uint32_t)text_stride_cells;
#else
        const uint32_t *base = (const uint32_t *)(gfx_buffer + ((uint32_t)frame_vram_offset << 2));
        const uint32_t *text_row = base + (char_row * (uint32_t)text_stride_cells);
#endif

        // Cache the four pair indices for runs of cells with the same colors.
        unsigned cached_attr = 0x100u; // 0xff is now a valid color attribute.
        uint8_t pairs[4];
        uint16_t doubled_pairs[4];
#if defined(M2P2_HSTX_AUDIO)
        uint32_t left[4], right[4];
#endif

        for (int col = 0; col < cols; col++) {
#ifdef MURM_EXT_HOST
            uint16_t cell = cells[(first + (unsigned)col) & (HOST_TEXT_BYTES/2u-1u)];
#else
            uint16_t cell = text_row[col];
#endif
            uint8_t ch   = (uint8_t)(cell & 0xFF);
            uint8_t attr = (uint8_t)(cell >> 8);
            uint8_t glyph;
            if (cursor_blink_state && col == cursor_x &&
                char_row == (uint32_t)cursor_y &&
                glyph_line >= (uint32_t)cursor_start &&
                glyph_line <= (uint32_t)cursor_end) {
                glyph = 0xFF;
            } else if (vga_text_glyph_hidden(attr, blink)) {
                glyph = 0;
            } else if (vga_text_underlined(attr, underline)) {
                glyph = 0xFF;
            } else if (frank_overlay_row((frame_vram_offset + char_row *
                           (unsigned)text_stride_cells + (unsigned)col) & 0x3fffu,
                           ch, glyph_line, (unsigned)char_height, &glyph)) {
                /* FRANK character. Keep VGA colours, blink and cursor. */
            } else if (cga_font) {
                glyph = __rbit(font_8x8[(unsigned)ch * 8 + glyph_line]) >> 24;
            } else {
                const uint8_t *fp = vga_get_font_ptr(vga_state, ch, (attr >> 3) & 1);
                if (fp) {
                    glyph = __rbit(fp[glyph_line * VGA_FONT_ROW_STRIDE]) >> 24;
                } else {
                    glyph = glyph_line < 16 ? font_8x16[ch * 16 + glyph_line] : 0;
                }
            }
            const unsigned colors = vga_text_effective_attr(attr, blink);
            if (colors != cached_attr) {
                const unsigned shown = mono ? vga_text_mono_attr((uint8_t)colors) : colors;
                const unsigned fg = shown & 0x0fu;
                const unsigned bg = shown >> 4;
#if defined(M2P2_HSTX_AUDIO)
                if (output == TEXT_HSTX_HDMI) {
                    left[0] = hstx_text_palette[(bg << 4) | bg];
                    left[1] = hstx_text_palette[(fg << 4) | bg];
                    left[2] = hstx_text_palette[(bg << 4) | fg];
                    left[3] = hstx_text_palette[(fg << 4) | fg];
                } else if (output == TEXT_HSTX_VGA) {
                    const uint32_t f = hstx_vga_text_palette[fg], b = hstx_vga_text_palette[bg];
                    left[0] = left[2] = right[0] = right[1] = b;
                    left[1] = left[3] = right[2] = right[3] = f;
                } else
#endif
                {
                    pairs[0] = hdmi_pair_index((bg << 4) | bg);
                    pairs[1] = hdmi_pair_index((fg << 4) | bg);
                    pairs[2] = hdmi_pair_index((bg << 4) | fg);
                    pairs[3] = hdmi_pair_index((fg << 4) | fg);
                    if (double_h) {
                        const unsigned b = pairs[0], f = pairs[3];
                        doubled_pairs[0] = b | (b << 8);
                        doubled_pairs[1] = f | (b << 8);
                        doubled_pairs[2] = b | (f << 8);
                        doubled_pairs[3] = f | (f << 8);
                    }
                }
                cached_attr = colors;
            }

#if defined(M2P2_HSTX_AUDIO)
            if (output != TEXT_PIO) {
                if (double_h) {
                    #pragma GCC unroll 8
                    for (unsigned bit = 0; bit < 8; ++bit) {
                        const unsigned pair = ((glyph >> bit) & 1u) * 3u;
                        *out++ = left[pair];
                        if (output == TEXT_HSTX_VGA)
                            *out++ = right[pair];
                    }
                } else {
                    #pragma GCC unroll 4
                    for (unsigned bit = 0; bit < 8; bit += 2) {
                        const unsigned pair = (glyph >> bit) & 3u;
                        *out++ = left[pair];
                        if (output == TEXT_HSTX_VGA)
                            *out++ = right[pair];
                    }
                }
            } else
#endif
            if (!double_h) {
                const uint32_t indices = pairs[glyph & 3u] |
                    ((uint32_t)pairs[(glyph >> 2) & 3u] << 8) |
                    ((uint32_t)pairs[(glyph >> 4) & 3u] << 16) |
                    ((uint32_t)pairs[glyph >> 6] << 24);
                *out++ = indices;
            } else {
                const uint32_t lo = doubled_pairs[glyph & 3u] |
                    ((uint32_t)doubled_pairs[(glyph >> 2) & 3u] << 16);
                const uint32_t hi = doubled_pairs[(glyph >> 4) & 3u] |
                    ((uint32_t)doubled_pairs[glyph >> 6] << 16);
                *out++ = lo;
                *out++ = hi;
            }
        }
    }
#if defined(M2P2_HSTX_AUDIO)
    else if (output != TEXT_PIO) {
        nf_memset(out, 0, SCREEN_WIDTH * sizeof(uint32_t) *
                  (output == TEXT_HSTX_VGA ? 2u : 1u));
    }
#endif
}

/* Hercules line, 720 pixels: 360 pair indices, HSTX pairs, or 720 HSTX VGA
 * words. Two characters of 9 dots are nine pairs, and the one in the middle
 * has a dot of each. */
static inline __attribute__((always_inline)) uint32_t herc_pair(
        unsigned left, unsigned right, TextOutput output) {
#if defined(M2P2_HSTX_AUDIO)
    if (output == TEXT_HSTX_HDMI)
        return hstx_text_palette[left << 4 | right];
#endif
    (void)output;
    return hdmi_pair_index((uint8_t)(left << 4 | right));
}

static inline __attribute__((always_inline)) void herc_pairs(
        uint32_t pairs[4], unsigned colors, TextOutput output) {
    const unsigned fg = colors & 15u, bg = colors >> 4;
    pairs[0] = herc_pair(bg, bg, output);
    pairs[1] = herc_pair(fg, bg, output);
    pairs[2] = herc_pair(bg, fg, output);
    pairs[3] = herc_pair(fg, fg, output);
}

static inline __attribute__((always_inline)) void render_hercules_to(
        uint32_t line, void *to, TextOutput output) {
    const unsigned size = output == TEXT_PIO ? HERC_WIDTH / 2u :
                          output == TEXT_HSTX_HDMI ? HERC_WIDTH / 2u * 4u : HERC_WIDTH * 4u;
    herc_line_t at;
    const bool shown = !osd_is_visible() && herc_line(line, &at);
    if (!shown || at.width < HERC_WIDTH)
        nf_memset(to, 0, size);
    if (!shown)
        return;
    const unsigned margin = (HERC_WIDTH - at.width) / 4u;   /* in pairs */
    uint8_t *bytes = (uint8_t *)to + margin;
    uint32_t *words = (uint32_t *)to + (output == TEXT_HSTX_VGA ? 2u * margin : margin);
#define HERC_PUT(pair) do { \
        if (output == TEXT_PIO) *bytes++ = (uint8_t)(pair); \
        else *words++ = (pair); \
    } while (0)

    if (at.mode == 2) {
        const uint32_t bank = herc_graphics_bank(&at);
        uint32_t pairs[4];
#if defined(M2P2_HSTX_AUDIO)
        if (output == TEXT_HSTX_VGA) {
            pairs[0] = hstx_vga_text_palette[HERC_BLACK];
            pairs[1] = hstx_vga_text_palette[HERC_WHITE];
        } else
#endif
        herc_pairs(pairs, HERC_WHITE | HERC_BLACK << 4, output);
        for (unsigned col = 0; col < at.cols; ++col) {
            unsigned dots = herc_graphics_dots(&at, bank, col);
            if (output == TEXT_HSTX_VGA) {
                #pragma GCC unroll 16
                for (unsigned i = 0; i < 16u; ++i, dots >>= 1)
                    *words++ = pairs[dots & 1u];
            } else {
                #pragma GCC unroll 8
                for (unsigned i = 0; i < 8u; ++i, dots >>= 2)
                    HERC_PUT(pairs[dots & 3u]);
            }
        }
        return;
    }

    const uint8_t *font = herc_text_font(&at);
    const int cursor = herc_text_cursor(&at);
    const bool underline = herc_text_underline(&at);
    unsigned attr;
#if defined(M2P2_HSTX_AUDIO)
    if (output == TEXT_HSTX_VGA) {
        for (unsigned col = 0; col < at.cols; ++col) {
            unsigned dots = herc_text_dots(&at, font, cursor, underline, col, &attr);
            const unsigned colors = herc_text_colors(attr);
            const uint32_t fg = hstx_vga_text_palette[colors & 15u];
            const uint32_t bg = hstx_vga_text_palette[colors >> 4];
            #pragma GCC unroll 9
            for (unsigned i = 0; i < 9u; ++i, dots >>= 1)
                *words++ = dots & 1u ? fg : bg;
        }
        return;
    }
#endif
    unsigned cached = 0x100u;       /* no attribute */
    unsigned colors = 0, previous = 0;
    uint32_t pairs[4];
    bool half = false;              /* the last dot of the previous one waits */
    for (unsigned col = 0; col < at.cols; ++col) {
        unsigned dots = herc_text_dots(&at, font, cursor, underline, col, &attr);
        if (attr != cached) {
            colors = herc_text_colors(attr);
            herc_pairs(pairs, colors, output);
            cached = attr;
        }
        if (half) {
            HERC_PUT(herc_pair(previous, dots & 1u ? colors & 15u : colors >> 4, output));
            dots >>= 1;
        }
        #pragma GCC unroll 4
        for (unsigned i = 0; i < 4u; ++i, dots >>= 2)
            HERC_PUT(pairs[dots & 3u]);
        half = !half;
        previous = dots & 1u ? colors & 15u : colors >> 4;
    }
    if (half)
        HERC_PUT(herc_pair(previous, 0, output));
#undef HERC_PUT
}

#if defined(M2P2_HSTX_AUDIO)
static void HERCULES_CODE(render_hercules_hstx_hdmi)(uint32_t line, uint32_t *out) {
    render_hercules_to(line, out, TEXT_HSTX_HDMI);
}

static void HERCULES_CODE(render_hercules_hstx_vga)(uint32_t line, uint32_t *out) {
    render_hercules_to(line, out, TEXT_HSTX_VGA);
}
#else
static void HERCULES_CODE(render_hercules)(uint32_t line, uint8_t *out) {
    render_hercules_to(line, out, TEXT_PIO);
}
#endif

/* Every mode of the Tandy adapter, as pairs of colours. */
static void TGA_CODE(render_tga)(uint32_t line, uint8_t *output_buffer) {
    vga_tga_render_line(vga_state, line >> 1, output_buffer);
#if !defined(M2P2_HSTX_AUDIO)
    /* hdmi_pair_index() for four at a time */
    hdmi_text_word *out = (hdmi_text_word *)output_buffer;
    for (unsigned i = 0; i < TGA_PAIRS / 4u; ++i) {
        const uint32_t p = out[i];
        const uint32_t moved = ((p & 0x7f7f7f7fu) + 0x04040404u) & p & 0x80808080u;
        out[i] = p ^ moved >> 1;
    }
#endif
}

static void __time_critical_func(render_text_line)(uint32_t line, uint8_t *output_buffer) {
    if (video_profile_is_tga()) {
        render_tga(line, output_buffer);
        return;
    }
    // PIO's text payload starts 72 bytes into a word-aligned DMA buffer.
    render_text_line_to(line, (hdmi_text_word *)output_buffer, TEXT_PIO);
}

#if defined(M2P2_HSTX_AUDIO)
static void __time_critical_func(render_text_line_hstx_hdmi)(uint32_t line, uint32_t *out) {
    render_text_line_to(line, out, TEXT_HSTX_HDMI);
}

static void __time_critical_func(render_text_line_hstx_vga)(uint32_t line, uint32_t *out) {
    render_text_line_to(line, out, TEXT_HSTX_VGA);
}
#endif

static void __time_critical_func(render_gfx_line_from_sram)(uint32_t line, uint8_t *output_buffer) {
    // Determine source line based on graphics height
    // If height > 200 (e.g. 400 in Mode X), map 1:1
    // If height <= 200 (e.g. 320x200), double lines
    uint32_t src_line = (gfx_height > 200) ? line : (line >> 1);

    if (src_line >= gfx_height && gfx_height > 0) {
        // Blank line below visible area
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
    } else if (src_line >= 200 && gfx_height <= 0) {
        // Fallback if gfx_height not set
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
    } else {
        // Read from VRAM (stable during active video)
        // Stride comes from CRTC Offset (CR13) which is in words for VGA.
        // We use 32-bit words for fetch, so convert words->dwords.
        uint32_t off = gfx_line_offset;
        uint32_t stride = (off > 0) ? (off << 1) : 80u;
        uint32_t offset;
        if (frame_line_compare >= 0 && src_line >= (uint32_t)frame_line_compare) {
            offset = (src_line - frame_line_compare) * stride;
        } else {
            offset = frame_vram_offset + src_line * stride;
        }
        offset &= 0xFFFF;
        // chain4: pixels are stored linearly, addr IS the byte offset
        const uint8_t *src = gfx_buffer + (offset << 2);
#if defined(M2P2_HSTX_AUDIO)
        dos_api_memcpy(output_buffer, src, SCREEN_WIDTH);
#else
        for (int i = 0; i < SCREEN_WIDTH; ++i) {
            ob( *src++ );
        }
#endif
    }
}

// One dword of unchained VGA memory holds four adjacent pixels.
static void __time_critical_func(render_gfx_line_vga_planar256)(uint32_t line, uint8_t *output_buffer) {
    unsigned width;
    const unsigned base = vga_hw_mode_x_line(line, &width) * 4u;
    const unsigned border = (SCREEN_WIDTH - width) / 2u;
    if (border) {
        nf_memset(output_buffer, 0, border);
        nf_memset(output_buffer + border + width, 0, border);
        output_buffer += border;
    }
#if defined(M2P2_HSTX_AUDIO)
    unsigned first = video_vram_mask + 1u - base;
    if (first > width) first = width;
    dos_api_memcpy(output_buffer, gfx_buffer + base, first);
    if (first < width)
        dos_api_memcpy(output_buffer + first, gfx_buffer, width - first);
#else
    for (unsigned i = 0; i < width; ++i)
        ob(gfx_buffer[(base + i) & video_vram_mask]);
#endif
}

// Render OSD overlay onto a scanline
// This is called from the ISR, so it must be fast
void __time_critical_func(osd_render_line_hdmi)(uint32_t line, uint8_t *output_buffer) {
    // VGA output is 640x400, text mode is 80x25 with 8x16 font
    // So each character row is 16 scanlines
    uint32_t char_row = line >> 4;
    uint32_t glyph_line = line & 15;

    if (char_row >= OSD_ROWS) return;

    // Get pointer to this row in the OSD buffer
    uint8_t *row_data = &gfx_buffer[char_row * OSD_COLS * 2];

    // Render each character
    // Bit order matches render_text_line: bits 1,0 are leftmost pair, etc.
    for (int col = 0; col < (OSD_COLS << 1);) {
        uint32_t ch = row_data[col++];
        uint8_t attr = row_data[col++];
        // Get foreground and background colors
        uint8_t fg = attr & 0x0F;
        uint8_t bg = attr >> 4;
        // Get glyph data for this scanline
        register uint8_t glyph = font_8x16[(ch << 4) + glyph_line];
        register uint8_t fg_color0 = attr & 0b00001111;
        register uint8_t bg_color1 = attr & 0b01110000;
        register uint8_t bg_color0 = bg_color1 >> 4;
        register uint8_t fg_color1 = fg_color0 << 4;
        obp( ((glyph & 0b00000001) ? fg_color1 : bg_color1) | ((glyph & 0b00000010) ? fg_color0 : bg_color0) );
        obp( ((glyph & 0b00000100) ? fg_color1 : bg_color1) | ((glyph & 0b00001000) ? fg_color0 : bg_color0) );
        obp( ((glyph & 0b00010000) ? fg_color1 : bg_color1) | ((glyph & 0b00100000) ? fg_color0 : bg_color0) );
        obp( ((glyph & 0b01000000) ? fg_color1 : bg_color1) | ((glyph & 0b10000000) ? fg_color0 : bg_color0) );
    }
}

// Render CGA 4-color graphics line (320x200, 2 bits per pixel, interleaved)
// VGA stores CGA data in odd/even mode with interleaved planes
static void __time_critical_func(render_gfx_line_cga)(uint32_t line, uint8_t *output_buffer) {
    // CGA 320x200 mode (doubled to 640x400)
    uint32_t src_line = line >> 1;
    if (src_line >= 200) {
        // Blank line
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
    } else {
        // CGA interleaved scanlines:
        // Even lines (0,2,4,...) at offset 0x0000
        // Odd lines (1,3,5,...) at offset 0x2000
        uint32_t cga_bank = (src_line & 1) ? 0x2000 : 0x0000;
        uint32_t cga_row = src_line >> 1;  // Which row within bank (0-99)
        uint32_t cga_line_offset;
        if (frame_line_compare >= 0 && src_line >= (uint32_t)frame_line_compare) {
            cga_line_offset = cga_bank + (src_line - frame_line_compare) * 80;
        } else {
            cga_line_offset = frame_vram_offset + cga_bank + cga_row * 80;
        }
        cga_line_offset &= 0xFFFF;

        const uint8_t *src = gfx_buffer;

        // In CGA/odd-even mode, data is stored linearly in planes 0 and 1
        // Even bytes go to plane 0, odd bytes go to plane 1
        // VGA address = ((cga_addr & ~1) << 1) | (cga_addr & 1)
        // This spreads byte pairs across 4-byte boundaries

        // 80 bytes per CGA scanline = 320 pixels, doubled to 640
        uint32_t cga_addr = cga_line_offset;
        for (int i = 0; i < 80; i++, cga_addr++) {
            uint32_t vga_addr = ((cga_addr & ~1) << 1) | (cga_addr & 1);
            uint8_t byte = src[vga_addr];
            // Extract 4 pixels (2 bits each), MSB first
            *output_buffer++ = (byte >> 6) & 3;
            *output_buffer++ = (byte >> 4) & 3;
            *output_buffer++ = (byte >> 2) & 3;
            *output_buffer++ = byte & 3;
        }
    }
}

// Render CGA 2-color graphics line (640x200, 1 bit per pixel, interleaved)
// Mode 6: 640x200 monochrome CGA mode
// Memory layout: planar (4 bytes per screen byte), plane 0 only contains data
// Row interleaving: even rows at bank 0, odd rows at bank 1 (0x2000 offset)
static void __time_critical_func(render_gfx_line_cga2)(uint32_t line, uint8_t *output_buffer) {
    // CGA 640x200 mode (doubled to 640x400)
    uint32_t src_line = line >> 1;
    if (src_line >= 200) {
        // Blank line
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
    } else {
        // CGA interleaved scanlines:
        // Even lines (0,2,4,...) at offset 0x0000
        // Odd lines (1,3,5,...) at offset 0x2000 (which is 0x800 words)
        // Each "byte" of screen data is stored at 4-byte boundaries (planar layout)
        uint32_t bank_offset = (src_line & 1) ? 0x2000 : 0x0000;
        uint32_t row_in_bank = src_line >> 1;  // Which row within bank (0-99)
        // Base address for this scanline (in bytes): bank + row * 80 bytes/row
        // In planar layout: multiply by 4 to get actual byte offset
        uint32_t offset;
        if (frame_line_compare >= 0 && src_line >= (uint32_t)frame_line_compare) {
            offset = bank_offset + (src_line - frame_line_compare) * 80;
        } else {
            offset = frame_vram_offset + bank_offset + row_in_bank * 80;
        }
        offset &= 0xFFFF;
        uint32_t base_addr = offset * 4;
        const uint8_t *src = gfx_buffer;
        // 80 bytes per CGA scanline = 640 pixels (1 bit per pixel)
        // Data is in plane 0 (every 4th byte in planar layout)
        for (int i = 0; i < 80; i++) {
            // In planar layout, plane 0 is at offset 0, 4, 8, 12, ...
            uint8_t byte = src[base_addr + i * 4];

            // Extract 8 pixels (1 bit each), MSB first
            // Output directly (no horizontal doubling since 640 is native width)
            *output_buffer++ = ((byte >> 7) << 1) | ((byte >> 6) & 1);
            *output_buffer++ = (((byte >> 5) & 1) << 1) | ((byte >> 4) & 1);
            *output_buffer++ = (((byte >> 3) & 1) << 1) | ((byte >> 2) & 1);
            *output_buffer++ = (((byte >> 1) & 1) << 1) | (byte & 1);
        }
    }
}

// VGA/MCGA mode 11h: 640x480x2. HDMI line storage packs two
// monochrome pixels into each byte, so 80 source bytes become 320 bytes.
static void __time_critical_func(render_gfx_line_mono640)(uint32_t line, uint8_t *output_buffer) {
    if (line >= (uint32_t)gfx_height || gfx_width != 640) {
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
        return;
    }

    uint32_t stride = gfx_line_offset > 0 ? (uint32_t)gfx_line_offset * 2u : 80u;
    uint32_t offset;
    if (frame_line_compare >= 0 && line >= (uint32_t)frame_line_compare)
        offset = (line - (uint32_t)frame_line_compare) * stride;
    else
        offset = frame_vram_offset + line * stride;
    offset &= 0xFFFFu;

    /* 128 KiB VGA and MCGA store this mode linearly, the others in plane 0. */
    const uint32_t step = video_profile_is_vga128() || video_profile_is_mcga() ? 1u : 4u;
    for (int i = 0; i < 80; ++i) {
        uint8_t byte = gfx_buffer[(offset + (uint32_t)i) * step];
        *output_buffer++ = ((byte >> 7) << 1) | ((byte >> 6) & 1);
        *output_buffer++ = (((byte >> 5) & 1) << 1) | ((byte >> 4) & 1);
        *output_buffer++ = (((byte >> 3) & 1) << 1) | ((byte >> 2) & 1);
        *output_buffer++ = (((byte >> 1) & 1) << 1) | (byte & 1);
    }
}

// Spread 8 bits of a byte into positions 0,4,8,...28
extern uint32_t spread8_lut[256];

// Merge 4 plane bytes [P3|P2|P1|P0] into 8 nibbles (pixel color indices).
static inline uint32_t ega_pack8_from_planes(const uint32_t ega_planes) {
    return
     spread8_lut[(uint8_t)ega_planes] |
     spread8_lut[(uint8_t)(ega_planes >> 8)] << 1 |
     spread8_lut[(uint8_t)(ega_planes >> 16)] << 2 |
     spread8_lut[(uint8_t)(ega_planes >> 24)] << 3;
}

static inline uint32_t ega_pair(uint8_t ab) {
    return ((uint32_t)(ab & 15) << 8) | (uint32_t)(ab >> 4);
}

// Render EGA planar 16-color graphics line
// Supports both 320x200 (doubled) and 640x350 (native) modes
// Reads from SRAM buffer (copied from PSRAM during main loop)
static void __time_critical_func(render_gfx_line_ega320)(uint32_t line, uint8_t *output_buffer) {
    // Determine source line with appropriate scaling
    // 400 display lines -> gfx_height source lines
    // gfx_height is the actual number of unique scanlines in VRAM
    uint32_t src_line;
    int height = gfx_height > 0 ? gfx_height : 200;

    // Calculate vertical scale factor: how many display lines per source line
    // For 400 display lines and 200 source lines: scale = 2 (double each line)
    // For 400 display lines and 100 source lines: scale = 4 (quadruple each line)
    // For 400 display lines and 350 source lines: scale ≈ 1.14
    if (height <= 100) {
        // Very low res (e.g., 640x100 doubled twice): each source line shows 4x
        src_line = line >> 2;
    } else if (height <= 200) {
        // 200-line mode: double vertically (400/2 = 200)
        src_line = line >> 1;
    } else if (height <= 350) {
        // 350-line mode: map active display lines to 350 source lines
        // Scale: src = line * 350 / 400 = line * 7 / 8
        int ega_active_lines = active_end - active_start;
        src_line = (line * height) / ega_active_lines;
    } else {
        // 400-line mode: 1:1 mapping
        src_line = line;
    }

    // Check if source line is beyond the actual height
    if (src_line >= (uint32_t)height) {
        // Blank line - fast fill
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
        return;
    }
    uint32_t gfx_width8 = gfx_width >> 3;
    uint32_t stride = gfx_line_offset > 0 ? (gfx_line_offset << 1) : gfx_width8;

    uint32_t offset;
    if (frame_line_compare >= 0 && src_line >= (uint32_t)frame_line_compare) {
        offset = (src_line - frame_line_compare) * stride;
    } else {
        offset = frame_vram_offset + src_line * stride;
    }

    offset &= 0xFFFF;

    register const uint32_t *src32 = (const uint32_t *)(gfx_buffer + (offset << 2));
    register int panning = frame_pixel_panning;
    register uint8_t shift1 = panning << 2;
    register uint8_t shift2 = 32 - shift1;

    // Loop over display width
    int words_to_render = gfx_width8;
    if (words_to_render > 80) words_to_render = 80; // Cap at 640px

    register uint32_t* out32 = (uint32_t*)output_buffer;
    // 320-wide mode: double each pixel horizontally
    for (int i = 0; i < words_to_render; ++i) {
        register uint32_t eight_pixels = ega_pack8_from_planes(src32[i]);
        if (panning > 0) {
            eight_pixels = (eight_pixels << shift1) | (ega_pack8_from_planes(src32[i+1]) >> shift2);
        }
        *out32++ = ega_pair(eight_pixels >> 24) | (ega_pair(eight_pixels >> 16) << 16);
        *out32++ = ega_pair(eight_pixels >> 8) | (ega_pair(eight_pixels) << 16);
    }
}

static void __time_critical_func(render_gfx_line_ega640)(uint32_t line, uint8_t *output_buffer) {
    // Determine source line with appropriate scaling
    // 400 display lines -> gfx_height source lines
    // gfx_height is the actual number of unique scanlines in VRAM
    uint32_t src_line;
    int height = gfx_height > 0 ? gfx_height : 200;

    // Calculate vertical scale factor: how many display lines per source line
    // For 400 display lines and 200 source lines: scale = 2 (double each line)
    // For 400 display lines and 100 source lines: scale = 4 (quadruple each line)
    // For 400 display lines and 350 source lines: scale ≈ 1.14
    if (height <= 100) {
        // Very low res (e.g., 640x100 doubled twice): each source line shows 4x
        src_line = line >> 2;
    } else if (height <= 200) {
        // 200-line mode: double vertically (400/2 = 200)
        src_line = line >> 1;
    } else if (height <= 350) {
        // 350-line mode: map active display lines to 350 source lines
        // Scale: src = line * 350 / 400 = line * 7 / 8
        int ega_active_lines = active_end - active_start;
        src_line = (line * height) / ega_active_lines;
    } else {
        // 400-line mode: 1:1 mapping
        src_line = line;
    }

    // Check if source line is beyond the actual height
    if (src_line >= (uint32_t)height) {
        // Blank line - fast fill
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
        return;
    }
    uint32_t gfx_width8 = gfx_width >> 3;
    uint32_t stride = gfx_line_offset > 0 ? (gfx_line_offset << 1) : gfx_width8;

    uint32_t offset;
    if (frame_line_compare >= 0 && src_line >= (uint32_t)frame_line_compare) {
        offset = (src_line - frame_line_compare) * stride;
    } else {
        offset = frame_vram_offset + src_line * stride;
    }

    offset &= 0xFFFF;

    register const uint32_t *src32 = (const uint32_t *)(gfx_buffer + (offset << 2));
    register int panning = frame_pixel_panning;
    register uint8_t shift1 = panning << 2;
    register uint8_t shift2 = 32 - shift1;

    // Loop over display width
    int words_to_render = gfx_width8;
    if (words_to_render > 80) words_to_render = 80; // Cap at 640px

    // Both callers provide word-aligned rows (PIO DMA or HSTX indices).
    hdmi_text_word *out = (hdmi_text_word *)output_buffer;
    // 640-wide mode: no horizontal doubling
    for (register int i = 0; i < words_to_render; i++) {
        register uint32_t eight_pixels = ega_pack8_from_planes(src32[i]);

        if (panning > 0) {
            eight_pixels = (eight_pixels << shift1) | (ega_pack8_from_planes(src32[i+1]) >> shift2);
        }
        // Same four-byte pair remap as the 800-pixel PIO renderer.
        uint32_t w = __builtin_bswap32(eight_pixels);
#if !defined(M2P2_HSTX_AUDIO)
        uint32_t t = w & (w << 1) & (w << 2) & (w << 3) & (w << 4) & (w << 5) & 0x80808080u;
        w ^= t >> 1;
#endif
        *out++ = w;
    }
}

// VBE 100h packed 8bpp.  HDMI scanline storage has SCREEN_WIDTH (320)
// palette indexes; each index is expanded to two output pixels.  Sampling
// every second source pixel avoids overrunning the 320-byte DMA line buffer.
static void __time_critical_func(render_gfx_line_vbe8)(uint32_t line,
                                                        uint8_t *output_buffer) {
    const uint8_t *src = vbe_indexed100_row(vga_state, line);
    if (!src) {
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
        return;
    }
    for (int i = 0; i < SCREEN_WIDTH; ++i)
        ob(src[i << 1]);
}

void pre_render_line(void);
static void __time_critical_func(render_line)(uint32_t line, uint8_t *output_buffer) {
    /* Early hardware errors are shown before pc_new()/vga_init(), while
     * vga_state is still NULL.  OSD rendering itself does not need it. */
    if (osd_is_visible()) {
        return osd_render_line_hdmi(line, output_buffer);
    }

    // Before emulator init: output black, avoid calling any flash-resident
    // functions that could cause XIP contention with Core 0's BIOS loading.
    if (!vga_state) {
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
        return;
    }
    pre_render_line();
    int mode = current_mode;
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST) && !defined(M2P2_HSTX_AUDIO)
    if (mode == 2) {
        const unsigned format = frank_scanout_mode();
        if (format == 16u && line < 480u) {
            const uint16_t *src = (const uint16_t *)gfx_buffer + (line >> 1) * 320u;
            for (unsigned x = 0; x < SCREEN_WIDTH; ++x) ob(frank_rgb332(src[x]));
            return;
        }
        if (format == 8u) {
            /* The PIO DMA stream carries one byte for a two-pixel pair.
             * Exactly the same horizontal sampling as existing VBE8. */
            const uint8_t *src = frank_indexed_row(gfx_buffer, line);
            if (src) { for (unsigned x = 0; x < SCREEN_WIDTH; ++x) ob(src[x*2u]); }
            else nf_memset(output_buffer, 0, SCREEN_WIDTH);
            frank_indexed_row_done(line);
            return;
        }
    }
#endif
    if (mode == 1) {
        // Text mode now rendered from linear framebuffer
        return render_text_line(line, output_buffer);
    }
    if (mode == 2) {
#ifdef MURM_EXT_HOST
        nf_memset(output_buffer, 0, SCREEN_WIDTH);
        return;
#endif
        uint8_t submode = gfx_submode;
        // Graphics mode - choose renderer based on submode
        if (submode == 2) {
            // EGA planar 16-color 640*
            render_gfx_line_ega640(line, output_buffer);
            return;
        }
        if (submode == 6) {
            // EGA planar 16-color 320*
            render_gfx_line_ega320(line, output_buffer);
            return;
        }
        if (submode == 1) {
            // CGA 4-color
            render_gfx_line_cga(line, output_buffer);
            return;
        }
        if (submode == 4) {
            // CGA 2-color (640x200 monochrome)
            render_gfx_line_cga2(line, output_buffer);
            return;
        }
        if (submode == 8) {
            // VGA/MCGA mode 11h: 640x480x2
            render_gfx_line_mono640(line, output_buffer);
            return;
        }
        if (submode == 9 || submode == HERC_SUBMODE) {
            // VBE 102h and Hercules are shown in physical 800x600 and
            // 720x480 (hdmi_isr_800); this only covers the frame before the
            // switch: black
            nf_memset(output_buffer, 0, SCREEN_WIDTH);
            return;
        }
        if (!video_profile_is_ega() && !video_profile_is_mcga() && submode == 5) {
            // VGA 256-color planar (Mode X)
            render_gfx_line_vga_planar256(line, output_buffer);
            return;
        }
        if (video_profile_has_vbe() && submode == 7) {
            // VBE 100h: 640x400x256 packed pixels
            render_gfx_line_vbe8(line, output_buffer);
            return;
        }
#if !defined(MURM_EXT_HOST) && !defined(M2P2_HSTX_AUDIO)
        if (submode == 10) {
            unsigned bpp;
            const uint8_t *src = vbe_truecolor_row(vga_state, line, &bpp);
            if (!src) { nf_memset(output_buffer, 0, SCREEN_WIDTH); return; }
            for (unsigned x = 0; x < SCREEN_WIDTH; ++x) {
                const unsigned c = vbe_truecolor_next(&src, bpp);
                unsigned idx = frank_rgb332(c);
                // 252..255 are TMDS control slots, never video pixels.
                *output_buffer++ = idx >= 252u ? idx - 32u : idx;
            }
            return;
        }
#endif
        // VGA/MCGA 256-color (mode 13h) - default
        render_gfx_line_from_sram(line, output_buffer);
        return;
    }
    // mode 0 - blank screen (gray)
    nf_memset(output_buffer, 0x77, SCREEN_WIDTH);
}

#define SVGA_ROLE_ACTIVE 0u
#define SVGA_ROLE_BLANK  1u
#define SVGA_ROLE_VSYNC  2u
static uint8_t hdmi_svga_role[2];
/* The DMA ring must advance on every control IRQ, including frame wrap.
 * Keep the next raster line and next DMA slot in one word, shared by both
 * physical modes (only one is running). The widest raster has 666 lines. */
#define HDMI_DMA_SLOT_SHIFT 10u
#define HDMI_DMA_LINE_MASK ((1u << HDMI_DMA_SLOT_SHIFT) - 1u)
static uint32_t hdmi_dma_next;

static inline __attribute__((always_inline)) uint32_t hdmi_dma_cursor(
        uint32_t line, uint32_t slot) {
    return line | (slot << HDMI_DMA_SLOT_SHIFT);
}

/* 800x600 is +/+ polarity: idle = CTRL_3 (00), hsync = CTRL_2,
 * vsync = CTRL_1, both = CTRL_0 (see the b0..b3 table in hdmi_init).
 * 720x480 is -/-, like 640x480: both signals inverted, CTRL_n -> CTRL_3-n. */
static void __not_in_flash_func(hdmi_svga_template)(uint8_t *buf, uint32_t role) {
    uint32_t n = svga_line_px >> 1, hs = svga_hs_px >> 1;
    const uint8_t invert = svga_negative ? 3u : 0u;
    if (role == SVGA_ROLE_VSYNC) {
        nf_memset(buf, HDMI_CTRL_1 ^ invert, n);
        nf_memset(buf, HDMI_CTRL_0 ^ invert, hs);
    } else {
        nf_memset(buf, HDMI_CTRL_3 ^ invert, n);
        nf_memset(buf, HDMI_CTRL_2 ^ invert, hs);
    }
}

/* VBE 102h line: 800 pixels = 400 pair indexes, (left << 4) | right, as
 * in EGA 640. Bytes 252..255 are moved to their pair-palette slots like
 * obp() does, four bytes at a time: a byte is >= 252 iff its bits 7..2
 * are all set. */
static void __not_in_flash_func(hdmi_render_vbe4_800)(uint32_t line, uint8_t *out8) {
    uint32_t *out = (uint32_t *)out8;
    if (!vga_state || current_mode != 2 || gfx_submode != 9) {
        nf_memset(out8, 0, 400);
        return;
    }
    const uint32_t *src = (const uint32_t *)gfx_buffer;
    uint32_t off = (uint32_t)frame_vram_offset + line * 100u;
    for (uint32_t x = 0; x < 100u; ++x) {
        uint32_t w = __builtin_bswap32(ega_pack8_from_planes(src[(off + x) & 0xffffu]));
        uint32_t t = w & (w << 1) & (w << 2) & (w << 3) & (w << 4) & (w << 5) & 0x80808080u;
        out[x] = w ^ (t >> 1);
    }
}

/* The old and new scanline layouts overlap in video_lines. The control
 * DMA IRQ fires after it has already chained to the next data transfer.
 * Stop both chains before changing counts, pointers or the PIO divider. */
static void __not_in_flash_func(hdmi_phys_switch)(uint8_t t) {
    const uint32_t mask = (1u << dma_chan) | (1u << dma_chan_ctrl) |
                          (1u << dma_chan_pal_conv) | (1u << dma_chan_pal_conv_ctrl);
    /* Clear EN on every chained channel before abort (RP2350-E5). */
    hw_clear_bits(&dma_hw->ch[dma_chan].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_clear_bits(&dma_hw->ch[dma_chan_ctrl].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_clear_bits(&dma_hw->ch[dma_chan_pal_conv].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_clear_bits(&dma_hw->ch[dma_chan_pal_conv_ctrl].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    dma_channel_abort(dma_chan);
    dma_channel_abort(dma_chan_ctrl);
    dma_channel_abort(dma_chan_pal_conv);
    dma_channel_abort(dma_chan_pal_conv_ctrl);
    dma_hw->ints0 = mask;
    dma_hw->ints1 = mask;

    pio_sm_set_enabled(PIO_VIDEO, SM_video, false);
    pio_sm_set_enabled(PIO_VIDEO_ADDR, SM_conv, false);
    pio_sm_clear_fifos(PIO_VIDEO, SM_video);
    pio_sm_clear_fifos(PIO_VIDEO_ADDR, SM_conv);
    pio_sm_restart(PIO_VIDEO, SM_video);
    pio_sm_restart(PIO_VIDEO_ADDR, SM_conv);
    /* SM_conv's X holds the palette base and is preserved by SM_RESTART. */
    pio_sm_exec(PIO_VIDEO, SM_video, pio_encode_jmp(offs_prg0));
    pio_sm_exec(PIO_VIDEO_ADDR, SM_conv, pio_encode_jmp(offs_prg1));
    PIO_VIDEO->sm[SM_video].clkdiv = video_phys_div;
    pio_sm_clkdiv_restart(PIO_VIDEO, SM_video);
    pio_sm_clkdiv_restart(PIO_VIDEO_ADDR, SM_conv);

    if (t) {
        DMA_BUF_ADDR[0] = video_lines;
        DMA_BUF_ADDR[1] = video_lines + HDMI_SVGA_BUF_WORDS;
        for (unsigned i = 0; i < 2; ++i) {
            hdmi_svga_template((uint8_t *)DMA_BUF_ADDR[i], SVGA_ROLE_BLANK);
            hdmi_svga_role[i] = SVGA_ROLE_BLANK;
        }
        /* Buffer 0 starts the first blank line. Its control completion queues
         * the next one in buffer 1, never overwriting the in-flight buffer. */
        hdmi_dma_next = hdmi_dma_cursor(svga_height + 1u, 1);
        dma_channel_set_trans_count(dma_chan, svga_line_px >> 3, false);
    } else {
        for (unsigned i = 0; i < 4; ++i) {
            DMA_BUF_ADDR[i] = dma_lines[i];
            uint8_t *buf = (uint8_t *)dma_lines[i];
            nf_memset(buf, HDMI_CTRL_0, 400);
            nf_memset(buf, HDMI_CTRL_1, 48);
        }
        /* The restarted DMA reads slot 0 first; queue slot 1 next. */
        hdmi_dma_next = hdmi_dma_cursor(481, 1);
        dma_channel_set_trans_count(dma_chan, HDMI_LINE_WORDS, false);
    }
    dma_channel_set_read_addr(dma_chan, DMA_BUF_ADDR[0], false);
    dma_channel_set_read_addr(dma_chan_ctrl, &DMA_BUF_ADDR[0], false);
    dma_channel_set_trans_count(dma_chan_ctrl, 1, false);
    dma_channel_set_read_addr(dma_chan_pal_conv, conv_color, false);
    dma_channel_set_trans_count(dma_chan_pal_conv, 4, false);
    dma_channel_set_trans_count(dma_chan_pal_conv_ctrl, 1, false);
#if defined(PICO_RP2350) && PICO_RP2350
    /* A FIFO reset invalidates the previous DREQ credits. */
    dma_debug_hw->ch[dma_chan].dbg_ctdreq = 0;
    dma_debug_hw->ch[dma_chan_pal_conv].dbg_ctdreq = 0;
    dma_debug_hw->ch[dma_chan_pal_conv_ctrl].dbg_ctdreq = 0;
#endif
    video_phys_cur = t;
    __dmb();
    hw_set_bits(&dma_hw->ch[dma_chan].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_set_bits(&dma_hw->ch[dma_chan_ctrl].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_set_bits(&dma_hw->ch[dma_chan_pal_conv].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_set_bits(&dma_hw->ch[dma_chan_pal_conv_ctrl].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    dma_start_channel_mask((1u << dma_chan_ctrl) | (1u << dma_chan_pal_conv_ctrl));
    pio_sm_set_enabled(PIO_VIDEO_ADDR, SM_conv, true);
    pio_sm_set_enabled(PIO_VIDEO, SM_video, true);
}

/*
 * 800x600 and 720x480 scanline ISR. At entry the data channel has just started the
 * buffer queued last time (line - 1); the buffer queued now (line) is the
 * other one of the pair, free since line - 2 was read out. It is filled
 * here and must be ready before line - 1 is fully read: one line period.
 */
static void __not_in_flash_func(hdmi_isr_800)(void) {
    const uint32_t cursor = hdmi_dma_next;
    const uint32_t line = cursor & HDMI_DMA_LINE_MASK;
    const uint32_t b = cursor >> HDMI_DMA_SLOT_SHIFT;
    hdmi_dma_next = hdmi_dma_cursor(
        (line + 1u >= svga_lines_total) ? 0u : line + 1u, b ^ 1u);
    if (line == 0)
        frame_update_request = 1;

    if (vga_state) {
        if (line >= svga_height)
            vga_state->st01 |= ST01_V_RETRACE;
        else
            vga_state->st01 &= ~ST01_V_RETRACE;
        vga_state->st01 &= ~ST01_DISP_ENABLE;
    }

    uint32_t role = (line < svga_height) ? SVGA_ROLE_ACTIVE :
                    (line >= svga_vs_begin && line <= svga_vs_end) ? SVGA_ROLE_VSYNC :
                    SVGA_ROLE_BLANK;
    uint8_t *buf = (uint8_t *)DMA_BUF_ADDR[b];
    dma_channel_set_read_addr(dma_chan_ctrl, &DMA_BUF_ADDR[b], false);
    if (hdmi_svga_role[b] != role) {
        hdmi_svga_template(buf, role);
        hdmi_svga_role[b] = (uint8_t)role;
    }
    if (role == SVGA_ROLE_ACTIVE) {
#if !defined(M2P2_HSTX_AUDIO)
        if (video_profile_is_hercules())
            render_hercules(line, buf + (svga_active_x >> 1));
        else
#endif
            hdmi_render_vbe4_800(line, buf + (svga_active_x >> 1));
    } else if (line + 4u == svga_lines_total)
        video_latch_frame(svga_height);

    if (vga_state)
        vga_state->st01 |= ST01_DISP_ENABLE;
    extern void tsr1_dispatch(void);
    tsr1_dispatch();
}

static void __time_critical_func(dma_handler_HDMI)() {
    irq_inx++;

    dma_hw->ints0 = 1u << dma_chan_ctrl;
    if (video_phys_target != video_phys_cur) {
        hdmi_phys_switch(video_phys_target);
        return; // the restarted control DMA will raise the next IRQ
    }
    if (video_phys_cur) {
        hdmi_isr_800();
        return;
    }

    const uint32_t cursor = hdmi_dma_next;
    const uint32_t line = cursor & HDMI_DMA_LINE_MASK;
    const uint32_t read_buf = cursor >> HDMI_DMA_SLOT_SHIFT;
    hdmi_dma_next = hdmi_dma_cursor(
        (line >= 524u) ? 0u : line + 1u, (read_buf + 1u) & 3u);
    if (line == 0)
        frame_update_request = 1;

    // Update VGA status register 1 (port 0x3DA) from ISR — this is the
    // authoritative source. Core0 reads it as-is without any logic.
    // Bit 0 (DISP_ENABLE): 0 = active display, 1 = blanking interval
    // Bit 3 (V_RETRACE):   1 = vertical retrace, 0 = active display
    if (vga_state) {
        if (line >= 480) {
            vga_state->st01 |= ST01_V_RETRACE;
        } else {
            vga_state->st01 &= ~ST01_V_RETRACE;
        }
        vga_state->st01 &= ~ST01_DISP_ENABLE; // start visible line-part
    }

    // The DMA is reading the previous slot. Queue the next slot and render
    // two slots ahead of that, independently of the raster line number.
    uint32_t render_buf = (read_buf + 2u) & 3u;
    dma_channel_set_read_addr(dma_chan_ctrl, &DMA_BUF_ADDR[read_buf], false);

    uint8_t* activ_buf = (uint8_t *)dma_lines[render_buf];

    if (line < 480) { //область изображения
        uint8_t* output_buffer = activ_buf + 72;
        if (line < (uint32_t)active_start) {
            nf_memset(output_buffer, 0, SCREEN_WIDTH);
#if DIAG
            render_diag_border_hdmi(line, output_buffer);
#endif
            goto f;
        }
        if (line >= (uint32_t)active_end) {
            nf_memset(output_buffer, 0, SCREEN_WIDTH);
            goto f;
        }
        render_line(line - active_start, output_buffer);
f:
        //ССИ
        //для выравнивания синхры
        // --|_|---|_|---|_|----
        //---|___________|-----
        nf_memset(activ_buf + 48, HDMI_CTRL_0, 24);
        nf_memset(activ_buf, HDMI_CTRL_1, 48);
        nf_memset(activ_buf + 392, HDMI_CTRL_0, 8);
    }
    else {
        if ((line >= 490) && (line < 492)) {
            //кадровый синхроимпульс
            //для выравнивания синхры
            // --|_|---|_|---|_|----
            //---|___________|-----
            nf_memset(activ_buf + 48, HDMI_CTRL_2, 352);
            nf_memset(activ_buf, HDMI_CTRL_3, 48);
        }
        else {
            //ССИ без изображения
            //для выравнивания синхры
            nf_memset(activ_buf + 48, HDMI_CTRL_0, 352);
            nf_memset(activ_buf, HDMI_CTRL_1, 48);
        };

        // Line N_LINES_TOTAL-4 (521): late in vblank, just before DMA needs line 0.
        // Wolf3D has already written the new page address to CRTC by now.
        // Read cr[] and ar[] directly — no intermediate volatile copies.
        if (line == 521)
            video_latch_frame(480);
    }
    if (vga_state) {
        vga_state->st01 |= ST01_DISP_ENABLE; // start invisible line-part
    }

    /* Native TSR1 hook: called once per scanline on core1, after the
       time-critical VGA DMA/render work is complete. Client callbacks run
       in this IRQ context and must return quickly or video timing will fail. */
    extern void tsr1_dispatch(void);
    tsr1_dispatch();
}

static inline void irq_remove_handler_DMA_core1() {
    irq_set_enabled(VIDEO_DMA_IRQ, false);
    irq_remove_handler(VIDEO_DMA_IRQ, irq_get_exclusive_handler(VIDEO_DMA_IRQ));
}

static inline void irq_set_exclusive_handler_DMA_core1() {
    irq_set_exclusive_handler(VIDEO_DMA_IRQ, dma_handler_HDMI);
    irq_set_priority(VIDEO_DMA_IRQ, 0);
    irq_set_enabled(VIDEO_DMA_IRQ, true);
}

void graphics_set_palette_hdmi2(
    const uint8_t R1, const uint8_t G1, const uint8_t B1,
    const uint8_t R2, const uint8_t G2, const uint8_t B2,
    uint8_t i
);

static void hdmi_init_text_palette(void) {
    // Заполнение палитры — CGA 16 цветов (индексы 0-15)
    // Формат cga_colors: 6-бит RRGGBB (как в VGA DAC)
    // const: init-time table, no need to keep it in SRAM (.data)
    static const uint8_t cga_colors[16][3] = {
        { 0,  0,  0},  //  0: Black
        { 0,  0, 42},  //  1: Blue        (0x02 -> b=2/3*63)
        { 0, 42,  0},  //  2: Green
        { 0, 42, 42},  //  3: Cyan
        {42,  0,  0},  //  4: Red
        {42,  0, 42},  //  5: Magenta
        {42, 21,  0},  //  6: Brown
        {42, 42, 42},  //  7: Light Gray
        {21, 21, 21},  //  8: Dark Gray
        {21, 21, 63},  //  9: Light Blue
        {21, 63, 21},  // 10: Light Green
        {21, 63, 63},  // 11: Light Cyan
        {63, 21, 21},  // 12: Light Red
        {63, 21, 63},  // 13: Light Magenta
        {63, 63, 21},  // 14: Yellow
        {63, 63, 63},  // 15: White
    };

    // заполнение палитры (text) 4 старших bit первый пиксел, 4 младших - второй
    for (int c1 = 0; c1 < 16; ++c1) {
        const uint8_t* c13 = cga_colors[c1];
        for (int c2 = 0; c2 < 16; ++c2) {
            const uint8_t* c23 = cga_colors[c2];
            int ci = c1 << 4 | c2; // compund index
            graphics_set_palette_hdmi2(
                c13[0] << 2, c13[1] << 2, c13[2] << 2,
                c23[0] << 2, c23[1] << 2, c23[2] << 2,
                ci
            );
        }
    }
}

//деинициализация - инициализация ресурсов
static inline bool hdmi_init() {
    //выключение прерывания DMA
    if (VIDEO_DMA_IRQ == DMA_IRQ_0) {
        dma_channel_set_irq0_enabled(dma_chan_ctrl, false);
    }
    else {
        dma_channel_set_irq1_enabled(dma_chan_ctrl, false);
    }

    irq_remove_handler_DMA_core1();


    //остановка всех каналов DMA
    dma_hw->abort = (1 << dma_chan_ctrl) | (1 << dma_chan) | (1 << dma_chan_pal_conv) | (
                        1 << dma_chan_pal_conv_ctrl);
    while (dma_hw->abort) tight_loop_contents();

    //выключение SM основной и конвертора

#if BOARD_Z2
    pio_set_gpio_base(PIO_VIDEO, 16);
    pio_set_gpio_base(PIO_VIDEO_ADDR, 16);
#endif

    // pio_sm_restart(PIO_VIDEO, SM_video);
    pio_sm_set_enabled(PIO_VIDEO, SM_video, false);

    //pio_sm_restart(PIO_VIDEO_ADDR, SM_conv);
    pio_sm_set_enabled(PIO_VIDEO_ADDR, SM_conv, false);


    //удаление программ из соответствующих PIO
    pio_remove_program(PIO_VIDEO_ADDR, &pio_program_conv_addr_HDMI, offs_prg1);
    pio_remove_program(PIO_VIDEO, &program_PIO_HDMI, offs_prg0);


    offs_prg1 = pio_add_program(PIO_VIDEO_ADDR, &pio_program_conv_addr_HDMI);
    offs_prg0 = pio_add_program(PIO_VIDEO, &program_PIO_HDMI);
    pio_set_x(PIO_VIDEO_ADDR, SM_conv, ((uint32_t)conv_color >> 12));

    hdmi_init_text_palette();

    //BASE_HDMI_CTRL_INX +3 служебные данные(синхра) напрямую вносим в массив -конвертер
    uint64_t* conv_color64 = (uint64_t *)conv_color;
    const uint16_t b0 = 0b1101010100;
    const uint16_t b1 = 0b0010101011;
    const uint16_t b2 = 0b0101010100;
    const uint16_t b3 = 0b1010101011;

    conv_color64[2 * HDMI_CTRL_0 + 0] = get_ser_diff_data(b0, b0, b3);
    conv_color64[2 * HDMI_CTRL_0 + 1] = get_ser_diff_data(b0, b0, b3);

    conv_color64[2 * HDMI_CTRL_1 + 0] = get_ser_diff_data(b0, b0, b2);
    conv_color64[2 * HDMI_CTRL_1 + 1] = get_ser_diff_data(b0, b0, b2);

    conv_color64[2 * HDMI_CTRL_2 + 0] = get_ser_diff_data(b0, b0, b1);
    conv_color64[2 * HDMI_CTRL_2 + 1] = get_ser_diff_data(b0, b0, b1);

    conv_color64[2 * HDMI_CTRL_3 + 0] = get_ser_diff_data(b0, b0, b0);
    conv_color64[2 * HDMI_CTRL_3 + 1] = get_ser_diff_data(b0, b0, b0);

    memcpy(conv_color2, conv_color, 1024 * 4);

    //настройка PIO SM для конвертации
    pio_sm_config c_c = pio_get_default_sm_config();
    sm_config_set_wrap(&c_c, offs_prg1, offs_prg1 + (pio_program_conv_addr_HDMI.length - 1));
    sm_config_set_in_shift(&c_c, true, false, 32);
    sm_config_set_out_shift(&c_c, true, true, 32);

    pio_sm_init(PIO_VIDEO_ADDR, SM_conv, offs_prg1, &c_c);
    pio_sm_set_enabled(PIO_VIDEO_ADDR, SM_conv, true);

    //настройка PIO SM для вывода данных
    c_c = pio_get_default_sm_config();
    sm_config_set_wrap(&c_c, offs_prg0, offs_prg0 + (program_PIO_HDMI.length - 1));

    //настройка side set
    sm_config_set_sideset_pins(&c_c,beginHDMI_PIN_clk);
    sm_config_set_sideset(&c_c, 2,false,false);
    for (int i = 0; i < 2; i++) {
        pio_gpio_init(PIO_VIDEO, beginHDMI_PIN_clk + i);
        gpio_set_drive_strength(beginHDMI_PIN_clk + i, GPIO_DRIVE_STRENGTH_12MA);
        gpio_set_slew_rate(beginHDMI_PIN_clk + i, GPIO_SLEW_RATE_FAST);
    }

#if BOARD_Z2
    // Настройка направлений пинов для state machines
    pio_sm_set_consecutive_pindirs(PIO_VIDEO, SM_video, HDMI_BASE_PIN, 8, true);
    pio_sm_set_consecutive_pindirs(PIO_VIDEO_ADDR, SM_conv, HDMI_BASE_PIN, 8, true);

    uint64_t mask64 = (uint64_t)(3ull << beginHDMI_PIN_clk);
    pio_sm_set_pins_with_mask64(PIO_VIDEO, SM_video, mask64, mask64);
    pio_sm_set_pindirs_with_mask64(PIO_VIDEO, SM_video, mask64, mask64);
    // пины
#else
    pio_sm_set_pins_with_mask(PIO_VIDEO, SM_video, 3u << beginHDMI_PIN_clk, 3u << beginHDMI_PIN_clk);
    pio_sm_set_pindirs_with_mask(PIO_VIDEO, SM_video, 3u << beginHDMI_PIN_clk, 3u << beginHDMI_PIN_clk);
    // пины
#endif

    for (int i = 0; i < 6; i++) {
        gpio_set_slew_rate(beginHDMI_PIN_data + i, GPIO_SLEW_RATE_FAST);
        pio_gpio_init(PIO_VIDEO, beginHDMI_PIN_data + i);
        gpio_set_drive_strength(beginHDMI_PIN_data + i, GPIO_DRIVE_STRENGTH_12MA);
        gpio_set_slew_rate(beginHDMI_PIN_data + i, GPIO_SLEW_RATE_FAST);
    }
    pio_sm_set_consecutive_pindirs(PIO_VIDEO, SM_video, beginHDMI_PIN_data, 6, true);
    //конфигурация пинов на выход
    sm_config_set_out_pins(&c_c, beginHDMI_PIN_data, 6);

    //
    sm_config_set_out_shift(&c_c, true, true, 30);
    sm_config_set_fifo_join(&c_c, PIO_FIFO_JOIN_TX);

    sm_config_set_clkdiv(&c_c, clock_get_hz(clk_sys) / 252000000.0f);
    pio_sm_init(PIO_VIDEO, SM_video, offs_prg0, &c_c);
    pio_sm_set_enabled(PIO_VIDEO, SM_video, true);

    //настройки DMA — 4 line buffers (in video_lines, SCRATCH_Y)
    for (int i = 0; i < 4; i++)
        dma_lines[i] = video_lines + i * HDMI_LINE_WORDS;
    video_phys_cur = 0;   // DMA below is set up for 640x480
    hdmi_dma_next = hdmi_dma_cursor(1, 1); // control DMA starts slot 0

    //основной рабочий канал
    dma_channel_config cfg_dma = dma_channel_get_default_config(dma_chan);
    channel_config_set_transfer_data_size(&cfg_dma, DMA_SIZE_32);
    channel_config_set_chain_to(&cfg_dma, dma_chan_ctrl);
    channel_config_set_high_priority(&cfg_dma, true);

    channel_config_set_read_increment(&cfg_dma, true);
    channel_config_set_write_increment(&cfg_dma, false);


    uint dreq = DREQ_PIO1_TX0 + SM_conv;
    if (PIO_VIDEO_ADDR == pio0) dreq = DREQ_PIO0_TX0 + SM_conv;

    channel_config_set_dreq(&cfg_dma, dreq);

    dma_channel_configure(
        dma_chan,
        &cfg_dma,
        &PIO_VIDEO_ADDR->txf[SM_conv], // Write address
        &dma_lines[0][0], // read address
        HDMI_LINE_WORDS, // four pair indices per transfer
        false // Don't start yet
    );

    //контрольный канал для основного
    cfg_dma = dma_channel_get_default_config(dma_chan_ctrl);
    channel_config_set_transfer_data_size(&cfg_dma, DMA_SIZE_32);
    channel_config_set_chain_to(&cfg_dma, dma_chan);
    channel_config_set_high_priority(&cfg_dma, true);

    channel_config_set_read_increment(&cfg_dma, false);
    channel_config_set_write_increment(&cfg_dma, false);

    DMA_BUF_ADDR[0] = &dma_lines[0][0];
    DMA_BUF_ADDR[1] = &dma_lines[1][0];
    DMA_BUF_ADDR[2] = &dma_lines[2][0];
    DMA_BUF_ADDR[3] = &dma_lines[3][0];

    dma_channel_configure(
        dma_chan_ctrl,
        &cfg_dma,
        &dma_hw->ch[dma_chan].read_addr, // Write address
        &DMA_BUF_ADDR[0], // read address
        1, //
        false // Don't start yet
    );

    //канал - конвертер палитры

    cfg_dma = dma_channel_get_default_config(dma_chan_pal_conv);
    channel_config_set_transfer_data_size(&cfg_dma, DMA_SIZE_32);
    channel_config_set_chain_to(&cfg_dma, dma_chan_pal_conv_ctrl);
    channel_config_set_high_priority(&cfg_dma, true);

    channel_config_set_read_increment(&cfg_dma, true);
    channel_config_set_write_increment(&cfg_dma, false);

    dreq = DREQ_PIO1_TX0 + SM_video;
    if (PIO_VIDEO == pio0) dreq = DREQ_PIO0_TX0 + SM_video;

    channel_config_set_dreq(&cfg_dma, dreq);

    dma_channel_configure(
        dma_chan_pal_conv,
        &cfg_dma,
        &PIO_VIDEO->txf[SM_video], // Write address
        &conv_color[0], // read address
        4, //
        false // Don't start yet
    );

    //канал управления конвертером палитры

    cfg_dma = dma_channel_get_default_config(dma_chan_pal_conv_ctrl);
    channel_config_set_transfer_data_size(&cfg_dma, DMA_SIZE_32);
    // The address write itself triggers the palette data DMA. Do not
    // trigger it a second time via CHAIN_TO at control completion.
    channel_config_set_chain_to(&cfg_dma, dma_chan_pal_conv_ctrl);
    channel_config_set_high_priority(&cfg_dma, true);

    channel_config_set_read_increment(&cfg_dma, false);
    channel_config_set_write_increment(&cfg_dma, false);

    dreq = DREQ_PIO1_RX0 + SM_conv;
    if (PIO_VIDEO_ADDR == pio0) dreq = DREQ_PIO0_RX0 + SM_conv;

    channel_config_set_dreq(&cfg_dma, dreq);

    dma_channel_configure(
        dma_chan_pal_conv_ctrl,
        &cfg_dma,
        &dma_hw->ch[dma_chan_pal_conv].al3_read_addr_trig, // Write address + trigger
        &PIO_VIDEO_ADDR->rxf[SM_conv], // read address
        1, //
        true // start yet
    );

    //стартуем прерывание и канал
    if (VIDEO_DMA_IRQ == DMA_IRQ_0) {
        dma_channel_acknowledge_irq0(dma_chan_ctrl);
        dma_channel_set_irq0_enabled(dma_chan_ctrl, true);
    }
    else {
        dma_channel_acknowledge_irq1(dma_chan_ctrl);
        dma_channel_set_irq1_enabled(dma_chan_ctrl, true);
    }

    irq_set_exclusive_handler_DMA_core1();

    dma_start_channel_mask((1u << dma_chan_ctrl));

    return true;
};

#if defined(M2P2_HSTX_AUDIO)
/* Two active packets suffice: the DMA IRQ disables and checks the completed
 * channel before rendering line n+2. The partner consumes line n+1.
 * Active heights are even and no standalone callback reuses a previous row.
 * Keep the pair indexed by active-line parity, including on recovery. */
static hstx_video_packet_t hstx_lines[2];
static uint32_t hstx_single_palette[256], hstx_pair_palette[256];
// The outputs are boot-exclusive: VGA can reuse the digital pair LUT.
#define hstx_vga_svga_palette hstx_pair_palette
// A VGA word represents one color; pair indices encode two 4-bit colors.
static uint32_t hstx_vga_planar_palette[16];
static uint32_t hstx_mono_palette[4] = {
    0x00000000, 0x7fff0000, 0x00007fff, 0x7fff7fff,
};
static uint32_t hstx_mono_vga[2] = {0, 0x3f3f3f3fu};

static inline __attribute__((always_inline)) uint32_t hdmi_bgr555(uint8_t r, uint8_t g, uint8_t b) {
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10);
}

// VGA: a channel level 0..12 is four 2-bit time steps, the extra steps spread out
// (from wbcbz7's VGA/DVI/HDMI HSTX driver, MIT). Each byte has blue, green, red in bits 0..5.
static inline __attribute__((always_inline)) uint32_t hstx_vga_steps(uint32_t value) {
    const uint32_t level = (value * 13u + 6u) >> 8;
    return level / 4u * 0x01010101u +
           (level % 4u == 1u ? 0x1u : level % 4u == 2u ? 0x10001u : level % 4u == 3u ? 0x10101u : 0u);
}

static inline __attribute__((always_inline)) uint32_t hstx_rgb888_to_vga(uint32_t rgb) {
    return hstx_vga_steps(rgb & 0xffu) | hstx_vga_steps(rgb >> 8 & 0xffu) << 2 |
           hstx_vga_steps(rgb >> 16 & 0xffu) << 4;
}

// Solid RGB222: no subpixel PWM, so ADC sampling phase cannot change the code.
// Quantize to the nearest of 0, 85, 170, 255, then repeat all four bytes.
static inline __attribute__((always_inline)) uint32_t hstx_rgb888_to_vga_flat(
        uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t c = ((r + 42u) / 85u << 4) |
                       ((g + 42u) / 85u << 2) | ((b + 42u) / 85u);
    return c * 0x01010101u;
}

#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
/* Keep the channel LUT in SRAM, like the SLAVE RGB565 renderer. */
static uint32_t hstx_vga5[32];

static inline __attribute__((always_inline)) uint32_t hstx_bgr555_to_vga(unsigned c) {
    return hstx_vga5[(c >> 10) & 31u] |
           (hstx_vga5[(c >> 5) & 31u] << 2) |
           (hstx_vga5[c & 31u] << 4);
}
#endif

static inline __attribute__((always_inline)) bool hstx_render_wide(void) {
#if DIAG
    return true; // The diagnostic border uses paired text colors.
#else
    if (video_phys_cur) return true; // 800 or 720 independent analog pixels.
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
    if (current_mode == 2 && frank_scanout_mode() == 8u) return true;
#endif
    return osd_is_visible() || current_mode == 1 ||
        (current_mode == 2 && (gfx_submode == 2 || gfx_submode == 4 ||
                               gfx_submode == 7 || gfx_submode == 8));
#endif
}

/* Both native indexed scanout and VBE 100h use the same full-width palette
 * expansion. Keep one kernel and the existing DMA payloads. */
static void __attribute__((noinline)) __time_critical_func(hstx_render_indexed_line)(
        hstx_video_packet_t *packet, const uint8_t *src, bool vga_output) {
    if (vga_output) {
        for (unsigned x = 0; x < 640u; ++x)
            packet->payload.vga[x] = hstx_single_palette[src[x]];
    } else {
        for (unsigned x = 0; x < 320u; ++x)
            packet->payload.pairs[x] = (hstx_single_palette[src[2u*x]] & 0xffffu) |
                                       (hstx_single_palette[src[2u*x+1u]] & 0xffff0000u);
    }
}

void __time_critical_func(hdmi_hstx_prepare_lines)(const hstx_timing_t *timing) {
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
    /* Called by hstx_set_mode() before scanout starts/restarts. */
    if (hstx_video_is_vga()) {
        for (unsigned i = 0; i < 32u; ++i)
            hstx_vga5[i] = hstx_vga_steps((i << 3) | (i >> 2));
    }
#endif
    for (unsigned i = 0; i < 2; i++) {
        if (hstx_video_is_vga())
            hstx_vga_packet_init(&hstx_lines[i], timing);
        else
            hstx_packet_init(&hstx_lines[i], timing, true, false);
    }
}

static hstx_video_packet_t *__time_critical_func(hdmi_hstx_render_800)(uint32_t line) {
    if (!vga_state || current_mode != 2 || gfx_submode != 9 || osd_is_visible())
        return NULL;

    hstx_video_packet_t *packet = &hstx_lines[line & 1u];
    const uint32_t *src = (const uint32_t *)gfx_buffer;
    uint32_t off = (uint32_t)frame_vram_offset + line * 100u;
    if (hstx_video_is_vga()) {
        if (!hstx_video_vga_is_wide()) return NULL;
        uint32_t *out = packet->payload.vga;
        for (unsigned x = 0; x < 100u; ++x) {
            const uint32_t p = ega_pack8_from_planes(src[(off + x) & 0xffffu]);
            *out++ = hstx_vga_svga_palette[p >> 28];
            *out++ = hstx_vga_svga_palette[(p >> 24) & 15u];
            *out++ = hstx_vga_svga_palette[(p >> 20) & 15u];
            *out++ = hstx_vga_svga_palette[(p >> 16) & 15u];
            *out++ = hstx_vga_svga_palette[(p >> 12) & 15u];
            *out++ = hstx_vga_svga_palette[(p >> 8) & 15u];
            *out++ = hstx_vga_svga_palette[(p >> 4) & 15u];
            *out++ = hstx_vga_svga_palette[p & 15u];
        }
        return packet;
    }
    uint32_t *out = packet->payload.pairs;
    // Same four-plane packing and VRAM wrap as the PIO HDMI renderer.
    // The HSTX palette has all 256 pairs, with no reserved control slots.
    for (unsigned x = 0; x < 100u; ++x) {
        const uint32_t pixels = ega_pack8_from_planes(src[(off + x) & 0xffffu]);
        *out++ = hstx_pair_palette[(uint8_t)(pixels >> 24)];
        *out++ = hstx_pair_palette[(uint8_t)(pixels >> 16)];
        *out++ = hstx_pair_palette[(uint8_t)(pixels >> 8)];
        *out++ = hstx_pair_palette[(uint8_t)pixels];
    }
    return packet;
}

static hstx_video_packet_t *HERCULES_CODE(hdmi_hstx_render_hercules)(uint32_t line) {
    hstx_video_packet_t *packet = &hstx_lines[line & 1u];
    if (!hstx_video_is_vga())
        render_hercules_hstx_hdmi(line, packet->payload.pairs);
    else if (hstx_video_vga_is_wide())
        render_hercules_hstx_vga(line, packet->payload.vga);
    else
        return NULL;
    return packet;
}

static hstx_video_packet_t *__time_critical_func(hdmi_hstx_render)(uint32_t line) {
    if (video_phys_cur) {
        if (video_profile_is_hercules()) return hdmi_hstx_render_hercules(line);
        return hdmi_hstx_render_800(line);
    }

    hstx_video_packet_t *packet = &hstx_lines[line & 1u];
    const bool vga_output = hstx_video_is_vga();
#if defined(PICO_RP2350) && PICO_RP2350 && !defined(MURM_EXT_HOST)
    if (vga_state && current_mode == 2 && !osd_is_visible() && line < 480u) {
        const unsigned format = frank_scanout_mode();
        if (format == 16u) {
            pre_render_line();
            const uint16_t *src = (const uint16_t *)gfx_buffer + (line >> 1) * 320u;
            if (vga_output) {
                uint32_t *out = packet->payload.vga;
                if (hstx_video_vga_is_wide()) {
                    for (unsigned x = 0; x < 320u; ++x) {
                        uint32_t v = hstx_bgr555_to_vga(src[x]);
                        *out++ = v;
                        *out++ = v;
                    }
                } else {
                    for (unsigned x = 0; x < 320u; ++x)
                        *out++ = hstx_bgr555_to_vga(src[x]);
                }
            } else {
                uint32_t *out = packet->payload.pairs;
                for (unsigned x = 0; x < 320u; ++x) {
                    unsigned c = src[x] & 0x7fffu;
                    out[x] = c | (c << 16);
                }
            }
            return packet;
        }
        if (format == 8u) {
            pre_render_line();
            if (vga_output && !hstx_video_vga_is_wide()) return NULL;
            const uint8_t *src = frank_indexed_row(gfx_buffer, line);
            if (!src) { frank_indexed_row_done(line); return NULL; }
            hstx_render_indexed_line(packet, src, vga_output);
            frank_indexed_row_done(line);
            return packet;
        }
    }
#endif
#if !defined(MURM_EXT_HOST)
    // VBE direct colour: 320x200, doubled in both axes; no new scanout storage.
    if (vga_state && current_mode == 2 && gfx_submode == 10 && !osd_is_visible()) {
        if (line < (uint32_t)active_start || line >= (uint32_t)active_end)
            return NULL;
        pre_render_line();
        unsigned bpp;
        const uint8_t *src = vbe_truecolor_row(vga_state, line - (uint32_t)active_start, &bpp);
        if (!src) return NULL;
        if (vga_output) {
            uint32_t *out = packet->payload.vga;
            const bool wide = hstx_video_vga_is_wide();
            for (unsigned x = 0; x < 320u; ++x) {
                const uint32_t c = hstx_bgr555_to_vga(vbe_truecolor_next(&src, bpp));
                *out++ = c;
                if (wide) *out++ = c;
            }
        } else {
            for (unsigned x = 0; x < 320u; ++x) {
                const unsigned c = vbe_truecolor_next(&src, bpp);
                packet->payload.pairs[x] = c | (c << 16);
            }
        }
        return packet;
    }
#endif
    // VBE 100h: full-width indexed scanout on both HSTX outputs.
    if (vga_state && current_mode == 2 && gfx_submode == 7 &&
            video_profile_has_vbe() && !osd_is_visible() &&
            line >= (uint32_t)active_start && line < (uint32_t)active_end) {
        pre_render_line();
        const uint32_t row = line - (uint32_t)active_start;
        if (vga_output && !hstx_video_vga_is_wide()) return NULL;
        const uint8_t *src = vbe_indexed100_row(vga_state, row);
        if (!src) return NULL;
        hstx_render_indexed_line(packet, src, vga_output);
        return packet;
    }
    if (vga_state && current_mode == 1 && !osd_is_visible() && !video_profile_is_tga() &&
            line >= (uint32_t)active_start && line < (uint32_t)active_end) {
        if (vga_output && !hstx_video_vga_is_wide())
            return NULL;  // Switch the shifter at the next vblank.
        pre_render_line();
        if (vga_output)
            render_text_line_hstx_vga(line - active_start, packet->payload.vga);
        else
            render_text_line_hstx_hdmi(line - active_start, packet->payload.pairs);
        return packet;
    }

    alignas(4) uint8_t indices[SCREEN_WIDTH];
    const uint32_t *palette = hstx_single_palette;

    if (line < (uint32_t)active_start || line >= (uint32_t)active_end) {
#if DIAG
        nf_memset(indices, 0, sizeof(indices));
        render_diag_border_hdmi(line, indices);
        palette = hstx_text_palette;
#else
        return NULL;
#endif
    } else {
        nf_memset(indices, 0, sizeof(indices));
        if (osd_is_visible() || current_mode == 1)
            palette = hstx_text_palette;
        else if (current_mode == 2 && (gfx_submode == 4 || gfx_submode == 8))
            palette = hstx_mono_palette;
        else if (current_mode == 2 && gfx_submode == 2)
            palette = hstx_pair_palette;
        render_line(line - active_start, indices);
    }

    if (vga_output) {
        uint32_t *out = packet->payload.vga;
        const bool wide = hstx_video_vga_is_wide();

        if (palette == hstx_single_palette) {
            if (wide) {
                for (unsigned x = 0; x < SCREEN_WIDTH; ++x) {
                    const uint32_t color = palette[indices[x]];
                    *out++ = color;
                    *out++ = color;
                }
            } else {
                for (unsigned x = 0; x < SCREEN_WIDTH; ++x)
                    *out++ = palette[indices[x]];
            }
        } else if (!wide) {
            // A paired mode took effect after vblank. Switch the shifter next frame.
            return NULL;
        } else if (palette == hstx_mono_palette) {
            const uint32_t bg = hstx_mono_vga[0], fg = hstx_mono_vga[1];
            for (unsigned x = 0; x < SCREEN_WIDTH; ++x) {
                const uint8_t pair = indices[x];
                *out++ = pair & 2u ? fg : bg;
                *out++ = pair & 1u ? fg : bg;
            }
        } else {
            const uint32_t *colors = palette == hstx_text_palette ?
                hstx_vga_text_palette : hstx_vga_planar_palette;
            for (unsigned x = 0; x < SCREEN_WIDTH; ++x) {
                const uint8_t pair = indices[x];
                *out++ = colors[pair >> 4];
                *out++ = colors[pair & 15u];
            }
        }
    } else {
        for (unsigned x = 0; x < SCREEN_WIDTH; ++x)
            packet->payload.pairs[x] = palette[indices[x]];
    }
    return packet;
}

void __time_critical_func(hdmi_hstx_line_begin)(unsigned line, const hstx_timing_t *timing) {
    const unsigned active = hstx_active_start(timing);
    const unsigned retrace_begin = timing->v_front;
    const unsigned retrace_end = retrace_begin + timing->v_sync;
    // Capture the address before publishing the guest-visible retrace edge.
    // CRTC 0Ch/0Dh writes after this edge apply to the following frame.
    if (line == retrace_begin)
        video_latch_start_address();
    if (vga_state) {
        uint8_t status = vga_state->st01 & ~(ST01_V_RETRACE | ST01_DISP_ENABLE);
        if (line < active)
            status |= ST01_DISP_ENABLE;
        if (line >= retrace_begin && line < retrace_end)
            status |= ST01_V_RETRACE;
        vga_state->st01 = status;
    }
    if (line == active - 4) {
        // Preserve the existing late snapshot of panning and line compare.
        // Do not re-latch the start address here.
        video_latch_frame_aux(timing->height);
        if (hstx_video_is_vga())
            hstx_video_set_vga_wide(hstx_render_wide());
    }
    if (line == active)
        frame_update_request = 1;  // Apply VGA mode, palette and cursor in the core 1 timer.
}

void __time_critical_func(hdmi_hstx_line_end)(void) {
    if (vga_state)
        vga_state->st01 |= ST01_DISP_ENABLE;
    extern void tsr1_dispatch(void);
    tsr1_dispatch();
}
#endif

void __time_critical_func(graphics_set_palette_hdmi)(const uint8_t R, const uint8_t G, const uint8_t B,  uint8_t i) {
#if defined(M2P2_HSTX_AUDIO)
    if (hstx_video_is_vga()) {
        hstx_single_palette[i] = hstx_rgb888_to_vga((uint32_t)R << 16 | (uint32_t)G << 8 | B);
        return;
    }
    uint32_t color = hdmi_bgr555(R, G, B);
    hstx_single_palette[i] = color | (color << 16);
#else
    if is_hdmi_sync(i) return;
    hdmi_store_pair(i, hdmi_balanced_lane(R, R), hdmi_balanced_lane(G, G),
                    hdmi_balanced_lane(B, B));
#endif
};

void graphics_set_palette_hdmi2(
    const uint8_t R1, const uint8_t G1, const uint8_t B1,
    const uint8_t R2, const uint8_t G2, const uint8_t B2,
    uint8_t i
) {
#if defined(M2P2_HSTX_AUDIO)
    if (hstx_video_is_vga()) {
        // Cache both versions at the same time, so mode switches need no
        // palette rebuild on the DMA core. The 800x600 path uses solid RGB222.
        if ((i >> 4) == (i & 15u)) {
            hstx_vga_planar_palette[i >> 4] =
                hstx_rgb888_to_vga((uint32_t)R1 << 16 | (uint32_t)G1 << 8 | B1);
            hstx_vga_svga_palette[i >> 4] = hstx_rgb888_to_vga_flat(R1, G1, B1);
        }
        return;
    }
    hstx_pair_palette[i] = hdmi_bgr555(R1, G1, B1) | (hdmi_bgr555(R2, G2, B2) << 16);
#else
    // Pair palette slots: see obp()
    if (i >= HDMI_CTRL_0 - HDMI_PAIR_MOVE && i < 256 - HDMI_PAIR_MOVE) return;
    if (is_hdmi_sync(i)) i -= HDMI_PAIR_MOVE;
    hdmi_store_pair(i, hdmi_balanced_lane(R1, R2), hdmi_balanced_lane(G1, G2),
                    hdmi_balanced_lane(B1, B2));
#endif
}

/* Two one-bit pixels are packed in MSB-first order by both mono renderers.
 * Only the deferred palette update calls this function. */
void graphics_set_mono_palette_hdmi(const uint8_t rgb[6]) {
#if defined(M2P2_HSTX_AUDIO)
    uint32_t colors[2];
    for (unsigned i = 0; i < 2; ++i) {
        const uint8_t *p = rgb + 3u * i;
        colors[i] = hdmi_bgr555(p[0], p[1], p[2]);
        hstx_mono_vga[i] = hstx_rgb888_to_vga((uint32_t)p[0] << 16 |
                                              (uint32_t)p[1] << 8 | p[2]);
    }
    for (unsigned i = 0; i < 4; ++i)
        hstx_mono_palette[i] = colors[i >> 1] | (colors[i & 1u] << 16);
#else
    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t *a = rgb + 3u * (i >> 1);
        const uint8_t *b = rgb + 3u * (i & 1u);
        graphics_set_palette_hdmi2(a[0], a[1], a[2], b[0], b[1], b[2], i);
    }
#endif
}

#define RGB888(r, g, b) ((r<<16) | (g << 8 ) | b )

void graphics_init_hdmi() {
#if defined(M2P2_HSTX_AUDIO)
    hdmi_init_text_palette();
    if (hstx_video_is_vga())
        memcpy(hstx_vga_text_palette, hstx_vga_planar_palette, sizeof(hstx_vga_text_palette));
    else
        memcpy(hstx_text_palette, hstx_pair_palette, sizeof(hstx_text_palette));

    clock_configure_int_divider(clk_hstx, 0, CLOCKS_CLK_HSTX_CTRL_AUXSRC_VALUE_CLK_SYS,
                                clock_get_hz(clk_sys), 4);
    hstx_video_set_line_callback(hdmi_hstx_render);
    if (!hstx_video_init() || !hstx_video_start())
        panic("M2P2 HSTX video initialization failed");
#else
    // PIO и DMA
    SM_video = pio_claim_unused_sm(PIO_VIDEO, true);
    SM_conv = pio_claim_unused_sm(PIO_VIDEO_ADDR, true);
    dma_chan_ctrl = dma_claim_unused_channel(true);
    dma_chan = dma_claim_unused_channel(true);
    dma_chan_pal_conv_ctrl = dma_claim_unused_channel(true);
    dma_chan_pal_conv = dma_claim_unused_channel(true);

    // DMA high priority is set per-channel below (after hdmi_init).
    // Do NOT set bus_ctrl_hw->priority here — it starves CPU PSRAM writes.

    hdmi_init();

    // DMA starts at normal priority to avoid starving SD/PSRAM during init.
    // Call hdmi_set_dma_high_priority() after BIOS loading is complete.
#endif
}

void hdmi_set_dma_high_priority(void) {
#if !defined(M2P2_HSTX_AUDIO)
    hw_set_bits(&dma_hw->ch[dma_chan].ctrl_trig, DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS);
    hw_set_bits(&dma_hw->ch[dma_chan_ctrl].ctrl_trig, DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS);
    hw_set_bits(&dma_hw->ch[dma_chan_pal_conv].ctrl_trig, DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS);
    hw_set_bits(&dma_hw->ch[dma_chan_pal_conv_ctrl].ctrl_trig, DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS);
#endif
}
