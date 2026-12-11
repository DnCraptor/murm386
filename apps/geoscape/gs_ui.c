/*
 * Native GEOSCAPE: the original's interface elements, measured on the
 * original GEOSCAPE.EXE's screens.
 *
 * A window: a 5 pixel frame (border, border-1, border-2, border-1, border)
 * around GEOGRAPH/BACK01.SCR, tinted by one of BACKPALS.DAT's sets.
 * A button of base b: b and b+1 above and left, b+2 inside, b+3 and b+4
 * below and right, the label in the small font at b-1, centred (134 in the
 * menus, 240 over the geoscape).
 * The pointer: an arrow of 252..255, its hot spot the top left pixel.
 */
#include "gs.h"

#include <stdlib.h>
#include <string.h>

#define STR_SUFFIX_ST 170 /* 1st, 2nd, 3rd, th */

gs_font gs_big, gs_small;
gs_strings gs_text;
uint8_t *gs_back;
uint8_t gs_palette[768];

/* the pointer: 0 transparent, else its colour */
static const uint8_t pointer[13][9] = {
    {252},
    {252, 252},
    {252, 253, 252},
    {252, 253, 253, 252},
    {252, 253, 254, 253, 252},
    {252, 253, 254, 254, 253, 252},
    {252, 253, 254, 255, 254, 253, 252},
    {252, 253, 254, 255, 255, 254, 253, 252},
    {252, 253, 254, 255, 255, 255, 254, 253, 252},
    {252, 253, 254, 255},
    {252, 253, 254},
    {252, 253},
    {252},
};
static uint8_t under[13][9];
static int under_x = -1, under_y;

bool gs_ui_load(void)
{
    gs_back = malloc(GS_W * GS_H);
    return gs_back && gs_load_scr("GEOGRAPH/BACK01.SCR", gs_back) &&
           gs_load_font(&gs_big, "GEODATA/BIGLETS.DAT", 16, 16, 10, 0) &&
           gs_load_font(&gs_small, "GEODATA/SMALLSET.DAT", 8, 9, 5, -1) &&
           gs_load_strings(&gs_text, "GEODATA/ENGLISH.DAT") && gs_load_palette(0, gs_palette);
}

/* another window picture (GEOGRAPH/BACK*.SCR) behind the windows */
void gs_ui_back(const char *path)
{
    if (!gs_load_scr(path, gs_back))
        memset(gs_back, 0, GS_W * GS_H);
}

void gs_ui_palette(int backpal)
{
    gs_load_backpal(backpal, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
}

void gs_ui_window(int x, int y, int w, int h, int border)
{
    static const int8_t frame[5] = {0, -1, -2, -1, 0};
    for (int j = 0; j < h; ++j) {
        uint8_t *row = gs_fb + (y + j) * GS_W;
        const uint8_t *back = gs_back + (y + j) * GS_W;
        for (int i = 0; i < w; ++i) {
            const int edge = i < j ? i : j;
            const int edge2 = (w - 1 - i) < (h - 1 - j) ? (w - 1 - i) : (h - 1 - j);
            const int d = edge < edge2 ? edge : edge2;
            row[x + i] = d < 5 ? (uint8_t)(border + frame[d]) : back[x + i];
        }
    }
}

void gs_ui_text_center(const gs_font *f, int x, int w, int y, uint8_t color, const char *s)
{
    gs_draw_text(f, x + (w - gs_text_width(f, s) + 1) / 2, y, color, s);
}

void gs_ui_button(int x, int y, int w, int h, const char *label, int base)
{
    for (int j = 0; j < h; ++j) {
        uint8_t *row = gs_fb + (y + j) * GS_W + x;
        for (int i = 0; i < w; ++i) {
            int c = 2;
            if (j == 0 || i == 0)
                c = 0;
            else if (j == h - 1 || i == w - 1)
                c = 4;
            else if (j == 1 || i == 1)
                c = 1;
            else if (j == h - 2 || i == w - 2)
                c = 3;
            row[i] = (uint8_t)(base + c);
        }
    }
    gs_ui_text_center(&gs_small, x, w, y + (h - gs_small.h + 1) / 2, (uint8_t)(base - 1), label);
}

bool gs_ui_inside(int x, int y, int w, int h, const gs_input *in)
{
    return in->mouse_x >= x && in->mouse_x < x + w && in->mouse_y >= y && in->mouse_y < y + h;
}

void gs_ui_cursor_draw(int x, int y)
{
    under_x = x;
    under_y = y;
    for (int j = 0; j < 13; ++j)
        for (int i = 0; i < 9; ++i) {
            const int px = x + i, py = y + j;
            if (px >= GS_W || py >= GS_H)
                continue;
            under[j][i] = gs_fb[py * GS_W + px];
            if (pointer[j][i])
                gs_fb[py * GS_W + px] = pointer[j][i];
        }
}

void gs_ui_cursor_hide(void)
{
    if (under_x < 0)
        return;
    for (int j = 0; j < 13; ++j)
        for (int i = 0; i < 9; ++i) {
            const int px = under_x + i, py = under_y + j;
            if (px < GS_W && py < GS_H)
                gs_fb[py * GS_W + px] = under[j][i];
        }
    under_x = -1;
}

/* the frame with the pointer over it, the frame left as it was */
void gs_ui_present(const gs_input *in)
{
    gs_ui_cursor_draw(in->mouse_x, in->mouse_y);
    plat_present(gs_fb);
    gs_ui_cursor_hide();
}

const char *gs_ui_day_suffix(int day)
{
    const int d = day % 10;
    const bool teen = day / 10 == 1;
    return gs_str(&gs_text, STR_SUFFIX_ST + (teen || d < 1 || d > 3 ? 3 : d - 1));
}

void gs_ui_text_block(const gs_font *f, int cx, int w, int cy, int step, uint8_t color,
                      const char *s)
{
    char lines[8][96];
    int n = 0;
    while (*s && n < 8) {
        size_t len = 0, cut = 0;
        char *line = lines[n];
        while (s[len] && s[len] != '\n' && len + 1 < sizeof(lines[0])) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (gs_text_width(f, line) > w)
                break;
            if (s[len] == ' ')
                cut = len;
            ++len;
        }
        if (s[len] && s[len] != '\n' && cut)
            len = cut;
        line[len] = 0;
        ++n;
        s += len;
        if (*s == '\n')
            ++s;
        else
            while (*s == ' ')
                ++s;
    }
    int y = cy - n * step / 2;
    for (int i = 0; i < n; ++i, y += step)
        gs_draw_text(f, cx - gs_text_width(f, lines[i]) / 2, y, color, lines[i]);
}

void gs_ui_wait_button(gs_input *in, int x, int y, int w, int h)
{
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return;
        if ((clicked & GS_MOUSE_LEFT) && in->mouse_x >= x && in->mouse_x < x + w &&
            in->mouse_y >= y && in->mouse_y < y + h)
            return;
    }
}
