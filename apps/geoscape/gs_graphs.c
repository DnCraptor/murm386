/*
 * The sidebar's Graphs, as the original GEOSCAPE.EXE's 0x23ab0 and 0x25db0
 * draw them.
 *
 * Six graphs (GRAPHS.SPK's icons across the top, the last one back to the
 * globe): the UFOs' activity by region and by country (ALIEN.DAT), X-COM's
 * by region and by country (XCOM.DAT), the countries' funding (DIPLOM.DAT),
 * the finances (LIGLOB.DAT: income, spending, maintenance, balance; the
 * score, X-COM's points less the aliens' and the month's own). The last 12
 * months, the oldest first.
 *
 * Down the left the regions (15 and the total), the countries (16 and the
 * total) or the finances' five, each in its own colour, shown pressed when
 * drawn; a click turns one on or off (as the original, by x < 70; the
 * regions' and the finances' flags share one byte as there: the score's is
 * the first country's).
 *
 * The scale: 10 (the funding 50, the finances 250) a line, doubled until
 * the range fits 9 lines; 0 raised by the lines the lowest value needs.
 * A grid of 12x10 cells of 17x14 at (125, 175) up, shaded inside, values
 * left of it, the months' names under it, the year(s) under those. Lines
 * clipped to x 125..315, y 49..175.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MONTH_SIZE = 124, DIPLOM_SIZE = 36, COUNTRIES = 16, REGIONS = 15,
    X0 = 125, Y0 = 175, WIDTH = 208, HEIGHT = 145, COLS = 12, ROWS = 10,
    DX = WIDTH / COLS, DY = HEIGHT / ROWS,
    S_TOTAL = 160, S_INCOME = 161, S_SCORE = 703, S_TITLE = 165,
};

/* the original's 0x6e4f4..0x6e518: the regions' 16 (with the total), the
 * finances' 5 from 16, the countries' 17 (with the total) from 20 */
static uint8_t flags[37];
static int mode = 1; /* 0x67390 */

static uint8_t *reg_on(int k) { return &flags[k]; }
static uint8_t *fin_on(int k) { return &flags[16 + k]; }
static uint8_t *cty_on(int k) { return &flags[20 + k]; }

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static int32_t get32(const uint8_t *p) { return (int32_t)gs_le32(p); }
static uint8_t ink(int c) { return (uint8_t)(c - 1); }
static const char *str_id(int id) { return id > 0 ? gs_str(&gs_text, id - 1) : ""; }

static bool countries_mode(void) { return mode == 2 || mode == 4 || mode == 5; }
static bool regions_mode(void) { return mode == 1 || mode == 3; }

/* ------------------------------------------------------------ the data */

static int32_t points(int file, int m, int c)
{
    return get32(gs_state[file].data + m * MONTH_SIZE + c * 4);
}

static int funding(int c, int m)
{
    return get16(gs_state[GS_F_DIPLOM].data + c * DIPLOM_SIZE + 4 + m * 2);
}

static int32_t liglob(int at, int m) { return get32(gs_state[GS_F_LIGLOB].data + at + m * 4); }

static int32_t income(int m)
{
    int32_t v = 0;
    for (int c = 0; c < COUNTRIES; ++c)
        v += funding(c, m);
    return v;
}

static int32_t score(int m)
{
    int32_t v = 0;
    for (int c = 16; c < 31; ++c)
        v += points(GS_F_XCOM, m, c) - points(GS_F_ALIEN, m, c);
    return v + (uint16_t)get16(gs_state[GS_F_UIGLOB].data + 0x18 + m * 2);
}

static int32_t sum(int file, int m, int from, int to)
{
    int32_t v = 0;
    for (int c = from; c < to; ++c)
        v += points(file, m, c);
    return v;
}

/* series k's value in month m (0x26d26) */
static int32_t value(int k, bool total, int m)
{
    switch (mode) {
    case 1: return total ? sum(GS_F_ALIEN, m, 16, 31) : points(GS_F_ALIEN, m, 16 + k);
    case 2: return total ? sum(GS_F_ALIEN, m, 0, 16) : points(GS_F_ALIEN, m, k);
    case 3: return total ? sum(GS_F_XCOM, m, 16, 31) : points(GS_F_XCOM, m, 16 + k);
    case 4: return total ? sum(GS_F_XCOM, m, 0, 16) : points(GS_F_XCOM, m, k);
    case 5: return total ? income(m) : funding(k, m);
    case 6:
        switch (k) {
        case 0: return income(m);
        case 1: return liglob(4, m) / 1000;    /* spending */
        case 2: return liglob(0x34, m) / 1000; /* maintenance */
        case 3: return liglob(0x64, m) / 1000; /* balance */
        case 4: return score(m);
        }
    }
    return 0;
}

/* the range the scale takes in (0x25e96) */
static void range(int32_t *hi, int32_t *lo)
{
    int32_t max = 0, min = 0;
#define TAKE(v, low)                                                                               \
    do {                                                                                           \
        const int32_t v_ = (v);                                                                    \
        if (v_ > max)                                                                              \
            max = v_;                                                                              \
        if ((low) && v_ < min)                                                                     \
            min = v_;                                                                              \
    } while (0)
    for (int m = 0; m < 12; ++m)
        switch (mode) {
        case 1:
        case 2: {
            const bool total = mode == 1 ? *reg_on(15) : *cty_on(16);
            const int from = mode == 1 ? 16 : 0, to = mode == 1 ? 31 : 16;
            if (total)
                TAKE(sum(GS_F_ALIEN, m, from, to), false);
            else
                for (int c = from; c < to; ++c)
                    TAKE(points(GS_F_ALIEN, m, c), false);
            break;
        }
        case 3:
        case 4: {
            const bool total = mode == 3 ? *reg_on(15) : *cty_on(16);
            const int from = mode == 3 ? 16 : 0, to = mode == 3 ? 31 : 16;
            if (total)
                TAKE(sum(GS_F_XCOM, m, from, to), true);
            for (int c = from; c < to; ++c)
                if (mode == 3 ? *reg_on(c - 16) : *cty_on(c))
                    TAKE(points(GS_F_XCOM, m, c), true);
            break;
        }
        case 5:
            if (*cty_on(16))
                TAKE(income(m), false);
            else
                for (int c = 0; c < COUNTRIES; ++c)
                    if (*cty_on(c))
                        TAKE(funding(c, m), false);
            break;
        case 6:
            if (*fin_on(0))
                TAKE(income(m), false);
            if (*fin_on(1))
                TAKE(liglob(4, m) / 1000, false);
            if (*fin_on(2))
                TAKE(liglob(0x34, m) / 1000, false);
            if (*fin_on(3))
                TAKE(liglob(0x64, m) / 1000, true);
            if (*fin_on(4))
                TAKE(score(m), true);
            break;
        }
#undef TAKE
    *hi = max;
    *lo = min;
}

/* ----------------------------------------------------------- the drawing */

static void put(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

/* a number (0x390a0), small, a 2-pixel gap after each thousands' digit
 * when grouped (0x6d444) */
static void number(int x, int y, int color, long v, bool grouped)
{
    char s[24];
    snprintf(s, sizeof(s), "%ld", v < 0 ? -v : v);
    if (v < 0) {
        gs_draw_text(&gs_small, x, y, ink(color), "-");
        x += gs_text_width(&gs_small, "-");
    }
    const int n = (int)strlen(s);
    for (int i = 0; i < n; ++i) {
        const char d[2] = {s[i], 0};
        gs_draw_text(&gs_small, x, y, ink(color), d);
        x += gs_text_width(&gs_small, d);
        if (grouped && (n - i) % 3 == 1)
            x += 2;
    }
}

/* a line's pixels from one end, without the other (0x2bdd0, 0x2bea0),
 * clipped to the graph */
static void line(int x1, int y1, int x2, int y2, uint8_t c)
{
    const int dx = abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
    const int dy = -abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
    int err = dx + dy;
    while (x1 != x2 || y1 != y2) {
        if (x1 >= X0 && x1 <= 315 && y1 >= 49 && y1 <= Y0)
            gs_fb[y1 * GS_W + x1] = c;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x1 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y1 += sy;
        }
    }
}

/* the grid, its scale, the months and the series (0x25db0) */
static void graph(int month, int year)
{
    int32_t max, min;
    range(&max, &min);
    int32_t step = mode < 5 ? 10 : mode == 5 ? 50 : 250;
    while (max - min > (ROWS - 1) * step)
        step *= 2;
    int zero = 0; /* the lines under 0 */
    while (zero * step < (min < 0 ? -min : min))
        ++zero;
    const int w = (COLS - 1) * DX, h = (ROWS - 1) * DY;
    for (int i = 0; i < w; ++i) /* the axes */
        put(X0 + i, Y0, 0x25);
    for (int i = 0; i < h; ++i)
        put(X0, Y0 - i, 0x25);
    for (int c = 1; c < COLS; ++c) /* the grid */
        for (int i = 0; i < h; ++i)
            put(X0 + c * DX, Y0 - i, 0xa0);
    for (int r = 1; r < ROWS; ++r)
        for (int i = 0; i < w; ++i)
            put(X0 + i, Y0 - r * DY, 0xa0);
    for (int c = 0; c < COLS - 1; ++c) /* each cell shaded inwards */
        for (int r = 0; r < ROWS - 1; ++r)
            for (int k = 1; k < 5; ++k) {
                const int x = X0 + c * DX, y = Y0 - r * DY;
                const uint8_t col = (uint8_t)(0xa0 + k);
                for (int j = k; j < DY - k; ++j) {
                    put(x + k, y - j, col);
                    put(x + DX - k, y - j, col);
                }
                for (int i = k; i <= DX - k; ++i) {
                    put(x + i, y - k, col);
                    put(x + i, y - (DY - k), col);
                }
            }
    for (int r = 0; r < ROWS; ++r) { /* the values */
        const long v = (long)(r - zero) * step;
        int digits = 1;
        for (long t = 10; (v < 0 ? -v : v) >= t; t *= 10)
            ++digits;
        number(X0 - (v < 0 ? 13 : 8) - 5 * (digits - 1), Y0 - 4 - r * DY, 0x68, v, true);
    }
    for (int c = 0, m = (month + 1) % 12; c < COLS; ++c, m = (m + 1) % 12) { /* the months */
        const char *s = str_id(627 + m);
        gs_draw_text(&gs_small, X0 - 1 + c * DX - gs_text_width(&gs_small, s) / 2, Y0 + 8,
                     ink(0x68), s);
    }
    if (month == 11) { /* the year(s) */
        number(X0, Y0 + 16, 0x68, year, false);
    } else {
        number(X0, Y0 + 16, 0x68, year - 1, false);
        number(X0 + (COLS - 1) * DX - 18, Y0 + 16, 0x68, year, false);
    }
    const int n = mode == 6 ? 5 : regions_mode() ? 16 : 17;
    for (int k = 0; k < n; ++k) { /* the series on, each in its colour */
        const bool on = mode == 6 ? *fin_on(k) : regions_mode() ? *reg_on(k) : *cty_on(k);
        if (!on)
            continue;
        const bool total = k == n - 1 && mode != 6;
        const uint8_t col = (uint8_t)(0x10 + 8 * k);
        int m = (month + 1) % 12;
        int32_t prev = value(k, total, m);
        for (int c = 0; c < COLS - 1; ++c) {
            m = (m + 1) % 12;
            const int32_t cur = value(k, total, m);
            const int y1 = Y0 - prev * DY / step - zero * DY;
            const int y2 = Y0 - cur * DY / step - zero * DY;
            line(X0 + c * DX, y1, X0 + (c + 1) * DX, y2, col);
            prev = cur;
        }
    }
}

/* a button shown pressed (0x396a0): its colours turned over */
static void pressed(int x, int y, int w, int h, int color)
{
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i)
            gs_fb[j * GS_W + i] = (uint8_t)(color * 2 + 4 - gs_fb[j * GS_W + i]);
}

static void toggle(int x, int y, int w, const char *label, int color, bool on)
{
    gs_ui_button(x, y, w, 11, label, color);
    if (on)
        pressed(x, y, w, 11, color);
}

static void draw(int month, int year)
{
    memset(gs_fb, 0, GS_W * GS_H);
    if (countries_mode()) {
        for (int k = 0; k < COUNTRIES; ++k)
            toggle(0, k * 11, 70, str_id(get16(gs_state[GS_F_DIPLOM].data + k * DIPLOM_SIZE)),
                   0x10 + 8 * k, *cty_on(k));
        toggle(0, 176, 70, gs_str(&gs_text, S_TOTAL), 0x90, *cty_on(16));
    } else if (regions_mode()) {
        uint8_t ids[REGIONS * 2];
        if (!gs_org_read(0x66208, ids, sizeof(ids)))
            memset(ids, 0, sizeof(ids));
        for (int k = 0; k < REGIONS; ++k)
            toggle(0, k * 11, 80, str_id(get16(ids + k * 2)), 0x10 + 8 * k, *reg_on(k));
        toggle(0, 165, 80, gs_str(&gs_text, S_TOTAL), 0x88, *reg_on(15));
    } else {
        static const int labels[5] = {S_INCOME, S_INCOME + 1, S_INCOME + 2, S_INCOME + 3, S_SCORE};
        for (int k = 0; k < 5; ++k)
            toggle(0, k * 11, 80, gs_str(&gs_text, labels[k]), 0x10 + 8 * k, *fin_on(k));
    }
    gs_ui_spk("GEOGRAPH/GRAPHS.SPK");
    const char *title = gs_str(&gs_text, mode < 5 ? S_TITLE - 1 + mode : mode == 5 ? S_INCOME : S_TITLE + 4);
    gs_draw_text(&gs_big, 208 - gs_text_width(&gs_big, title) / 2, 28, ink(0x89), title);
    if (mode >= 5) { /* "$1000" (0x606c8) */
        char s[16] = "";
        gs_org_read(0x606c8, s, sizeof(s) - 1);
        gs_draw_text(&gs_small, 113 - gs_text_width(&gs_small, s) / 2, 30, ink(0x89), s);
    }
    graph(month, year);
}

void gs_graphs(gs_input *in, int month, int year)
{
    if (!gs_state_loaded() || month < 0 || month > 11)
        return;
    gs_load_palette(2, gs_palette); /* the original's 3rd */
    plat_set_palette(gs_palette, 0, 256);
    unsigned prev = ~0u;
    bool redraw = true;
    while (plat_running()) {
        if (redraw)
            draw(month, year);
        redraw = false;
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        bool esc = false;
        for (int i = 0; i < in->pressed_count; ++i)
            esc |= in->pressed[i] == GS_KEY_ESC;
        if (esc)
            break;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        const int x = in->mouse_x, y = in->mouse_y, k = y / 11;
        if (x < 70) { /* a series on or off */
            uint8_t *f = NULL;
            if (countries_mode() && k < 17)
                f = cty_on(k);
            else if (regions_mode() && k < 16)
                f = reg_on(k);
            else if (mode == 6 && k < 5)
                f = fin_on(k);
            if (f) {
                *f = !*f;
                redraw = true;
            }
        }
        if (x > 96 && y < 32) { /* the icons: a graph, the globe */
            const int m = (x - 64) / 32;
            if (m == 7)
                break;
            mode = m;
            redraw = true;
        }
    }
    memset(gs_fb, 0, GS_W * GS_H);
    gs_load_palette(0, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
}
