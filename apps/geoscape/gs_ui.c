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

#include <stdio.h>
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
    const bool ok = gs_back && gs_load_scr("GEOGRAPH/BACK01.SCR", gs_back) &&
                    gs_load_font(&gs_big, "GEODATA/BIGLETS.DAT", 16, 16, 10, 0) &&
                    gs_load_font(&gs_small, "GEODATA/SMALLSET.DAT", 8, 9, 5, -1) &&
                    gs_load_strings(&gs_text, "GEODATA/ENGLISH.DAT") &&
                    gs_load_palette(0, gs_palette);
    if (ok)
        gs_font_metrics();
    return ok;
}

/* another window picture (GEOGRAPH/BACK*.SCR) behind the windows */
void gs_ui_back(const char *path)
{
    if (!gs_load_scr(path, gs_back))
        memset(gs_back, 0, GS_W * GS_H);
}

/* an SPK picture onto the screen (0x1278d): words to copy and to skip,
 * read in pieces, none of it kept */
void gs_ui_spk(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    uint8_t w[4];
    size_t at = 0;
    while (fread(w, 1, 4, f) == 4) {
        const unsigned op = gs_le16u(w), c = gs_le16u(w + 2) * 2u;
        if (op == 0xffff) {
            at += c;
        } else if (op == 0xfffe && at + c <= GS_W * GS_H) {
            if (fread(gs_fb + at, 1, c, f) != c)
                break;
            at += c;
        } else {
            break;
        }
    }
    fclose(f);
}

void gs_ui_palette(int backpal)
{
    gs_load_backpal(backpal, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
}

/* the buttons drawn since the last window: the original's 0x39280 keeps
 * them (0x6EE18, 0x61E2A their number) for 0x394c0, which sounds the click
 * of the one pressed */
#define BUTTONS 32
static struct {
    int16_t x, y, w, h;
    uint8_t base;
} buttons[BUTTONS];
static int button_count;

static void ui_px(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

void gs_ui_buttons_clear(void) { button_count = 0; }

/* n of the original's retrace waits (70 a second), the frame shown */
static void hold_retraces(int n)
{
    const uint32_t until = plat_ms() + (uint32_t)n * 1000u / 70u;
    do
        plat_present(gs_fb);
    while (plat_running() && (int32_t)(plat_ms() - until) < 0);
}

void gs_ui_clicks(const gs_input *in)
{
    static unsigned prev;
    const unsigned clicked = in->buttons & ~prev;
    prev = in->buttons;
    if (!(clicked & GS_MOUSE_LEFT))
        return;
    for (int i = 0; i < button_count; ++i)
        if (gs_ui_inside(buttons[i].x, buttons[i].y, buttons[i].w, buttons[i].h, in)) {
            /* 0x394c0: the pointer hidden, 2 retraces, the click, the
             * button pressed (0x395e0: 2b + 4 - each pixel) for 10, let go,
             * 10 more */
            const int x = buttons[i].x, y = buttons[i].y, w = buttons[i].w, h = buttons[i].h;
            const uint8_t b2 = (uint8_t)(buttons[i].base * 2 + 4);
            hold_retraces(2);
            gs_sound_play(GS_SND_BUTTON);
            for (int round = 0; round < 2; ++round) {
                for (int j = y; j < y + h && j < GS_H; ++j)
                    for (int k = x; k < x + w && k < GS_W; ++k)
                        gs_fb[j * GS_W + k] = (uint8_t)(b2 - gs_fb[j * GS_W + k]);
                hold_retraces(10);
            }
            return;
        }
}

void gs_ui_window(int x, int y, int w, int h, int border)
{
    button_count = 0;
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

/* a window opened from a small one in steps (0x24ae0): each between drawn
 * and shown, the last the window itself */
void gs_ui_window_open(int x0, int y0, int w0, int h0, int x, int y, int w, int h, int steps,
                       int border)
{
    gs_sound_play(GS_SND_WINDOW);
    for (int k = 0; k <= steps; ++k) {
        gs_ui_window(x0 + (x - x0) * k / steps, y0 + (y - y0) * k / steps,
                     w0 + (w - w0) * k / steps, h0 + (h - h0) * k / steps, border);
        if (k < steps)
            plat_present(gs_fb);
    }
}

/* a number as the original's 0x38f90/0x390a0 draw it: a '-' before it,
 * 2 pixels after each digit that ends a group of three, the last one too,
 * while the original's 0x6d444 is set (its geoscape sets it each frame and
 * clears it only for the sidebar's year and the graphs); the x after it */
int gs_ui_number(const gs_font *f, int x, int y, uint8_t color, long v)
{
    char s[24];
    snprintf(s, sizeof(s), "%ld", v < 0 ? -v : v);
    if (v < 0) {
        gs_draw_text(f, x, y, color, "-");
        x += gs_text_width(f, "-");
    }
    const int n = (int)strlen(s);
    for (int i = 0; i < n; ++i) {
        const char d[2] = {s[i], 0};
        gs_draw_text(f, x, y, color, d);
        x += gs_text_width(f, d);
        if ((n - i) % 3 == 1)
            x += 2;
    }
    return x;
}

/* "$" and the amount, as the original draws money: the text, then 0x38f90 */
int gs_ui_money(const gs_font *f, int x, int y, uint8_t color, long v)
{
    gs_draw_text(f, x, y, color, "$");
    return gs_ui_number(f, x + gs_text_width(f, "$"), y, color, v);
}

void gs_ui_text_center(const gs_font *f, int x, int w, int y, uint8_t color, const char *s)
{
    gs_draw_text(f, x + (w - gs_text_width(f, s) + 1) / 2, y, color, s);
}

void gs_ui_button(int x, int y, int w, int h, const char *label, int base)
{
    int i = 0;
    while (i < button_count && (buttons[i].x != x || buttons[i].y != y))
        ++i;
    if (i < BUTTONS) {
        buttons[i].x = (int16_t)x;
        buttons[i].y = (int16_t)y;
        buttons[i].w = (int16_t)w;
        buttons[i].h = (int16_t)h;
        buttons[i].base = (uint8_t)base;
        if (i == button_count)
            ++button_count;
    }
    /* 0x39280: two rings drawn as the original draws them, the top row
     * and the left column light (b, b+1), the right column and the bottom
     * row dark (b+4, b+3), the corner at the top right dark and the one at
     * the bottom left light; inside b+2; the label at y + h/2 - 4 */
    int px = x, py = y, w1 = w - 1, h1 = h - 1;
    uint8_t light = (uint8_t)base, dark = (uint8_t)(base + 4);
    for (int ring = 0; ring < 2; ++ring) {
        for (int i = 0; i < w1; ++i)
            ui_px(px + i, py, light);
        for (int k = 0; k < h1; ++k)
            ui_px(px + w1, py + k, dark);
        for (int i = 0; i < w1; ++i)
            ui_px(px + w1 - i, py + h1, dark);
        for (int k = 0; k < h1; ++k)
            ui_px(px, py + h1 - k, light);
        ++px, ++py, w1 -= 2, h1 -= 2, ++light, --dark;
    }
    for (int j = 2; j < h - 2; ++j)
        for (int i = 2; i < w - 2; ++i)
            ui_px(x + i, y + j, (uint8_t)(base + 2));
    gs_ui_text_center(&gs_small, x, w, y + h / 2 - 4, (uint8_t)(base - 1), label);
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

/* ------------------------------------------------------------- the list */

/* an arrow (0x1c070): 13x14 from the original's data, pressed inverted */
static void list_arrow(const uint8_t *d, int x, int y, int color, bool pressed)
{
    for (int j = 0; j < 14; ++j)
        for (int i = 0; i < 13; ++i)
            gs_fb[(y + j) * GS_W + x + i] =
                (uint8_t)(pressed ? color + 4 - d[j * 13 + i] : color + d[j * 13 + i]);
}

/* an icon of a row (0x24c00 with 0x61f98): 11x8 */
static void list_icon(const uint8_t *d, int x, int y, int color, bool pressed)
{
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 11; ++i)
            gs_fb[(y + j) * GS_W + x + i] =
                (uint8_t)(pressed ? color + 4 - d[j * 11 + i] : color + d[j * 11 + i]);
}

/* waits ms, or less when the button is let go */
static void list_hold(gs_input *in, uint32_t ms, bool while_held)
{
    const uint32_t end = plat_ms() + ms;
    while (plat_running() && plat_ms() < end) {
        if (while_held) {
            plat_poll(in);
            if (!(in->buttons & GS_MOUSE_LEFT))
                return;
        }
    }
}

gs_list_pick gs_ui_list(gs_input *in, const gs_list *l, int *first)
{
    static uint8_t arrows[2][182], icons[4][88];
    static bool data_read, icon_repeat;
    if (!data_read)
        data_read = gs_org_read(0x61e2c, arrows[0], 182) && gs_org_read(0x61ee2, arrows[1], 182) &&
                    gs_org_read(0x61f98, icons, sizeof(icons));
    const int shown = (l->bottom - l->top - 16) / l->row_h;
    const bool scroll = shown < l->count;
    const int rows_y = l->y + l->top + 8;
    const int ax = l->x + l->w - 20;
    bool up = false, down = false, repeating = false;
    uint32_t next_ms = 0;
    unsigned prev = ~0u;
    gs_list_pick pick = {-1, 0, 0};
    bool opening = l->open_steps > 0;
    if (*first > l->count - shown)
        *first = l->count - shown;
    if (*first < 0)
        *first = 0;
    while (plat_running()) {
        plat_poll(in);
        const int mx = in->mouse_x, my = in->mouse_y;
        if (opening) {
            gs_ui_window_open(l->open_x, l->open_y, l->open_w, l->open_h, l->x, l->y, l->w, l->h,
                              l->open_steps, l->color + 2);
            opening = false;
        } else {
            gs_ui_window(l->x, l->y, l->w, l->h, l->color + 2);
        }
        l->header(l);
        for (int r = *first, y = rows_y; r < l->count && r < *first + shown; ++r, y += l->row_h) {
            l->row(l, l->items[r], y);
            if (data_read)
                for (int i = 0; i < l->icons; ++i)
                    list_icon(icons[l->icon_type[i] & 3], l->icon_x[i], y, l->color, false);
        }
        if (scroll && data_read) {
            if (*first > 0)
                list_arrow(arrows[0], ax, l->y + l->top + 9, l->color, up);
            if (*first + shown < l->count)
                list_arrow(arrows[1], ax, l->y + l->bottom - 19, l->color, down);
        }
        /* the row under the pointer (0x25460): the window's colours lit */
        int hit = -1;
        if (mx > l->x && mx < l->x + l->w - 24 && my > rows_y && my < rows_y + shown * l->row_h &&
            my < rows_y + (l->count - *first) * l->row_h) {
            hit = (my - rows_y) / l->row_h + *first;
            const int y0 = rows_y + (hit - *first) * l->row_h;
            for (int j = 0; j < l->row_h; ++j) {
                uint8_t *p = gs_fb + (y0 + j) * GS_W + l->x + 8;
                for (int i = 0; i < l->w - 32; ++i)
                    if (p[i] >= 0xe0 && p[i] < 0xf0)
                        p[i] = p[i] - 10 < 0xe0 ? 0xe0 : (uint8_t)(p[i] - 10);
            }
        }
        /* an icon pressed: shown pressed, then at once again while held
         * (25 retraces the first time, 1 after) */
        if (hit >= 0 && (in->buttons & GS_MOUSE_LEFT)) {
            for (int i = 0; i < l->icons; ++i) {
                if (mx < l->icon_x[i] || mx >= l->icon_x[i] + 11)
                    continue;
                if (data_read)
                    list_icon(icons[l->icon_type[i] & 3], l->icon_x[i],
                              rows_y + (hit - *first) * l->row_h, l->color, true);
                gs_ui_present(in);
                list_hold(in, icon_repeat ? 14 : 357, !icon_repeat);
                icon_repeat = true;
                pick.item = l->items[hit];
                pick.icon = i + 1;
                return pick;
            }
        }
        icon_repeat = false;
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC) {
                pick.button = l->buttons;
                return pick;
            }
        if (clicked & GS_MOUSE_LEFT)
            for (int i = 0; i < l->buttons; ++i)
                if (mx >= l->button[i].x && mx < l->button[i].x + l->button[i].w &&
                    my >= l->button[i].y && my < l->button[i].y + l->button[i].h) {
                    pick.button = i + 1;
                    return pick;
                }
        /* the arrows: one row at once, then on while held */
        up = down = false;
        if (scroll && (in->buttons & GS_MOUSE_LEFT) && mx > l->x + l->w - 20 &&
            mx < l->x + l->w - 4) {
            if (my > rows_y && my < rows_y + 16 && *first > 0)
                up = true;
            else if (my > l->y + l->bottom - 20 && my < l->y + l->bottom - 4 &&
                     *first + shown < l->count)
                down = true;
        }
        if (!up && !down) {
            repeating = false;
        } else if (plat_ms() >= next_ms || !repeating) {
            *first += up ? -1 : 1;
            next_ms = plat_ms() + (repeating ? 14 : 357); /* 1 and 25 retraces */
            repeating = true;
        }
        if ((clicked & GS_MOUSE_LEFT) && hit >= 0 && mx < l->x + l->w - 8) {
            pick.item = l->items[hit];
            return pick;
        }
    }
    pick.button = l->buttons;
    return pick;
}

/* ------------------------------------------------------- a name typed */

#define KEY_BACKSPACE 14
#define KEY_ENTER 28
#define KEY_KP_ENTER 96

void gs_ui_edit(gs_input *in, char *name, int max, int x, int y, bool big, int color)
{
    const gs_font *f = big ? &gs_big : &gs_small;
    const int cw = big ? 9 : 6, w = max * cw, h = big ? 16 : 8;
    name[max] = 0;
    size_t len = strlen(name);
    const uint32_t start = plat_ms();
    for (bool done = false; !done && plat_running();) {
        plat_poll(in);
        const bool shift = in->keys[42] || in->keys[54];
        for (int i = 0; i < in->pressed_count && !done; ++i) {
            const int k = in->pressed[i];
            if (k == KEY_ENTER || k == KEY_KP_ENTER) {
                done = true;
                break;
            }
            if (k == KEY_BACKSPACE && len)
                name[--len] = 0;
            const char ch = gs_key_char(k, shift);
            if (ch && (int)len < max - 1) {
                name[len++] = ch;
                name[len] = 0;
            }
            if (gs_text_width(f, name) > (max - 1) * cw && len)
                name[--len] = 0;
        }
        for (int j = y; j < y + h && j < GS_H; ++j)
            memcpy(gs_fb + j * GS_W + x, gs_back + j * GS_W + x,
                   (size_t)(x + w <= GS_W ? w : GS_W - x));
        /* on 10 frames of 3 retraces, then 6 off and 6 on */
        const uint32_t t = (plat_ms() - start) * 70 / 3000;
        const bool cursor = t < 10 || ((t - 10) / 6) % 2 == 1;
        char shown[40];
        snprintf(shown, sizeof(shown), "%s%s", name, cursor ? "*" : "");
        gs_draw_text(f, x, y, (uint8_t)(color - 1), shown);
        gs_ui_present(in);
    }
}
