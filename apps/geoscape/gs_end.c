/*
 * The game's end, as the original GEOSCAPE.EXE's 0x22450 shows it:
 *
 * - 1: the council's end (two bad months, or debt): its window ("Вы не
 *   сумели остановить вторжение...") and OK, then the pictures of the loss;
 * - 2: lost (the last base, Cydonia): the pictures of the loss, UFOINTRO's
 *   PICT4 and PICT5 with their words;
 * - 3: won (Cydonia's second stage): PICT1, 2, 3, 6 and 7 with theirs.
 *
 * Each picture (0x22600): UFOINTRO/PICTn.LBM with its own palette, its
 * words small in colour 250 placed and wrapped as the original's table
 * gives them; up to 2000 frames (70 a second) or a click. The music: the
 * loss's (8Ah) or the win's (8Bh).
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum { STR_SACKED = 159, STR_OK = 76, STR_PICTURES = 152 };

static bool ended;

static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* a 320x200 PBM (chunky ILBM, ByteRun1) onto the screen, its palette into
 * the screen's (0x117d0); read in pieces */
static bool lbm(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    uint8_t h[12];
    bool ok = fread(h, 1, 12, f) == 12 && !memcmp(h, "FORM", 4), packed = true, body = false;
    while (ok && !body && fread(h, 1, 8, f) == 8) {
        const uint32_t n = be32(h + 4);
        if (!memcmp(h, "BMHD", 4)) {
            uint8_t b[20];
            ok = n >= 20 && fread(b, 1, 20, f) == 20 && fseek(f, (long)(n - 20 + (n & 1)), SEEK_CUR) == 0;
            packed = b[10] == 1;
        } else if (!memcmp(h, "CMAP", 4)) {
            uint8_t rgb[768];
            const uint32_t m = n < 768 ? n : 768;
            ok = fread(rgb, 1, m, f) == m && fseek(f, (long)(n - m + (n & 1)), SEEK_CUR) == 0;
            for (uint32_t i = 0; i < m; ++i)
                gs_palette[i] = rgb[i] >> 2;
        } else if (!memcmp(h, "BODY", 4)) {
            body = true;
        } else {
            ok = fseek(f, (long)(n + (n & 1)), SEEK_CUR) == 0;
        }
    }
    ok = ok && body;
    uint8_t buf[256];
    size_t have = 0, at_buf = 0;
#define NEXT(v)                                                                                    \
    do {                                                                                           \
        if (at_buf == have) {                                                                      \
            have = fread(buf, 1, sizeof(buf), f);                                                  \
            at_buf = 0;                                                                            \
        }                                                                                          \
        (v) = at_buf < have ? buf[at_buf++] : -1;                                                  \
    } while (0)
    for (size_t at = 0; ok && at < GS_W * GS_H;) {
        int c, v;
        NEXT(c);
        if (c < 0)
            break;
        if (!packed) {
            gs_fb[at++] = (uint8_t)c;
        } else if (c < 128) {
            for (int i = 0; i <= c && at < GS_W * GS_H; ++i) {
                NEXT(v);
                if (v < 0)
                    break;
                gs_fb[at++] = (uint8_t)v;
            }
        } else if (c > 128) {
            NEXT(v);
            for (int i = 0; i < 257 - c && at < GS_W * GS_H && v >= 0; ++i)
                gs_fb[at++] = (uint8_t)v;
        }
    }
#undef NEXT
    fclose(f);
    return ok;
}

/* words up to a right edge (0x6d41c), small (0x38680) */
static void words(int x, int y, int right, uint8_t color, const char *s)
{
    char line[160];
    while (*s) {
        size_t n = 0, cut = 0;
        while (s[n] && s[n] != '\n' && n + 1 < sizeof(line)) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (x + gs_text_width(&gs_small, line) - 2 >= right && cut)
                break;
            if (s[n] == ' ')
                cut = n;
            ++n;
        }
        if (s[n] && s[n] != '\n' && cut)
            n = cut;
        line[n] = 0;
        gs_draw_text(&gs_small, x, y, color, line);
        y += 8;
        s += n;
        if (*s == ' ' || *s == '\n')
            ++s;
    }
}

/* a picture and its words (0x22600) until 2000 frames or a click */
static void picture(gs_input *in, int n, int y, int x, int right)
{
    char path[32];
    snprintf(path, sizeof(path), "UFOINTRO/PICT%d.LBM", n + 1);
    memset(gs_fb, 0, GS_W * GS_H);
    if (lbm(path))
        plat_set_palette(gs_palette, 0, 256);
    words(x, y, right, ink(0xfa), gs_str(&gs_text, STR_PICTURES + n));
    const uint32_t until = plat_ms() + 2000 * 1000 / 70;
    unsigned prev = ~0u;
    while (plat_running() && (int32_t)(plat_ms() - until) < 0) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        if (clicked || in->pressed_count)
            break;
    }
}

void gs_end_game(gs_input *in, int kind)
{
    ended = true;
    if (kind < 3)
        gs_music_play(10); /* 8Ah */
    if (kind == 1) { /* the council's words */
        gs_ui_back("GEOGRAPH/BACK01.SCR");
        gs_ui_window(0, 0, 320, 200, 0x8b + 2);
        gs_ui_text_block(&gs_big, 160, 280, 90, 16, ink(0x8b), gs_str(&gs_text, STR_SACKED));
        gs_ui_button(100, 174, 120, 18, gs_str(&gs_text, STR_OK), 0x8b);
        gs_ui_wait_button(in, 100, 174, 120, 18);
    }
    if (kind < 3) {
        picture(in, 3, 0, 0, 186);
        picture(in, 4, 0, 32, 243);
    } else {
        gs_music_play(11); /* 8Bh */
        picture(in, 0, 0, 5, 206);
        picture(in, 1, 144, 88, 320);
        picture(in, 2, 152, 66, 320);
        picture(in, 5, 0, 5, 320);
        picture(in, 6, 158, 5, 320);
    }
    memset(gs_fb, 0, GS_W * GS_H);
    gs_load_palette(0, gs_palette); /* 0x225d5 */
    plat_set_palette(gs_palette, 0, 256);
}

bool gs_game_ended(void)
{
    const bool e = ended;
    ended = false;
    return e;
}
