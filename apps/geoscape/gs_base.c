/*
 * The bases' screen, as the original GEOSCAPE.EXE draws and runs it (the
 * sidebar's Bases: 0x175c0, a base 0x17670, its picture 0x17900):
 *
 * PALETTES.DAT's 2nd palette, the screen cleared; the base's 6x6 squares at
 * (0, 8), 32 pixels each, from GEOGRAPH/BASEBITS.PCK: the ground (0), a
 * facility's frame by its shape (FACIL.DAT 0x0c, bits 0-1: built 1 + shape,
 * under construction 4 + shape), the corridors to the squares built on its
 * left (7) and above (8), its picture (17 + type) and, under construction,
 * its days left; a hangar's quarters (16..19: built 9..12, under
 * construction 13..16, the days on its last); the crafts at home in its
 * hangars (33 + type). On the right: the base's name, its zone, the funds,
 * the 8 bases' small plans (41, a square of 2x2 pixels each, a hangar's
 * from GEOSCAPE.ORG 0x66754; the base shown in a frame of colour 0x40),
 * the 11 buttons; over a facility, its name at the top.
 *
 * A click on another base's plan shows it; "ГЛОБУС" goes back.
 *
 * "ИНФОРМАЦИЯ ПО БАЗЕ" (0x1cf00): over BACK07, the base's name, the plans,
 * its people (soldiers free / all, engineers and scientists free / all,
 * with those on their way), its room (quarters, stores in tenths,
 * laboratories, workshops, hangars) used and all, its defence, its short
 * and long range radars (the hyperwave decoder counted as one, as the
 * original counts it), each with its bar; another base by its plan, OK.
 *
 * Not done here: the other buttons' screens (a new base,
 * soldiers, craft equipment, building, research, manufacture, transfers,
 * purchase, sales), a click on a facility (0x206c0), the information's
 * buttons (transfers, stores, monthly costs) and its renaming of the base.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, BASE_SIZE = 292, FACIL_SIZE = 16,
    LOCS = 50, CRAFTS = 50, BASES = 8, SPRITES = 64,
};

enum {
    STR_FUNDS = 56, STR_NEW_BASE = 57, STR_INFO = 58, STR_SOLDIERS = 820, STR_EQUIP = 59,
    STR_BUILD = 60, STR_RESEARCH = 61, STR_MAKE = 62, STR_TRANSFER = 63, STR_BUY = 64,
    STR_SELL = 65, STR_GLOBE = 66,
};

static uint8_t *bits;
static size_t bits_size;
static uint16_t offsets[SPRITES];
static int sprites;
static uint8_t hangar_plan[16];
static int current; /* the base shown last (the original's 0x6d38e) */

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static bool load(void)
{
    if (bits)
        return true;
    size_t size = 0;
    bits = gs_load_file("GEOGRAPH/BASEBITS.PCK", &bits_size);
    uint8_t *tab = gs_load_file("GEOGRAPH/BASEBITS.TAB", &size);
    sprites = 0;
    for (size_t i = 0; tab && i + 1 < size && sprites < SPRITES; i += 2)
        offsets[sprites++] = gs_le16u(tab + i);
    free(tab);
    if (!gs_org_read(0x66754, hangar_plan, sizeof(hangar_plan)))
        memset(hangar_plan, 0, sizeof(hangar_plan));
    if (!bits || !sprites) {
        free(bits);
        bits = NULL;
        return false;
    }
    return true;
}

static void put_px(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

/* a picture of BASEBITS, 32 wide (the original's 0x12913) */
static void sprite(int n, int x, int y)
{
    if (n < 0 || n >= sprites || offsets[n] >= bits_size)
        return;
    const uint8_t *p = bits + offsets[n], *end = bits + bits_size;
    int cx = 0, cy = *p++;
    while (p < end && *p != 0xff) {
        if (*p == 0xfe) {
            if (p + 1 >= end)
                break;
            cx += p[1];
            p += 2;
            cy += cx / 32;
            cx %= 32;
            continue;
        }
        put_px(x + cx, y + cy, *p++);
        if (++cx == 32) {
            cx = 0;
            ++cy;
        }
    }
}

static void number(const gs_font *f, int x, int y, int color, int v)
{
    char s[16];
    snprintf(s, sizeof(s), "%d", v);
    gs_draw_text(f, x, y, ink(color), s);
}

static int cell(const uint8_t *b, int r, int c) { return (int8_t)b[0x16 + r * 6 + c]; }
static int days(const uint8_t *b, int r, int c) { return b[0x3a + r * 6 + c]; }

/* the squares (0x17ef0) */
static void squares(int idx, int base_loc)
{
    const uint8_t *b = base(idx), *facil = gs_state[GS_F_FACIL].data;
    for (int r = 0; r < 6; ++r)
        for (int c = 0; c < 6; ++c) {
            const int x = c * 32, y = 8 + r * 32, t = cell(b, r, c), d = days(b, r, c);
            sprite(0, x, y);
            if (t == -1)
                continue;
            if (t >= 16) { /* a hangar's quarter */
                if (d) {
                    sprite(t - 3, x, y);
                    if (t == 19)
                        number(&gs_big, c * 32 - 11, r * 32, 0xd6, d);
                    continue;
                }
                sprite(t - 7, x, y);
                if ((t == 16 || t == 18) && c > 0 && cell(b, r, c - 1) != -1 && !days(b, r, c - 1))
                    sprite(7, x - 16, y);
                if ((t == 16 || t == 17) && r > 0 && cell(b, r - 1, c) != -1 && !days(b, r - 1, c))
                    sprite(8, x, y - 16);
                continue;
            }
            const int shape = facil[t * FACIL_SIZE + 0x0c] & 3;
            if (d) {
                sprite(4 + shape, x, y);
            } else {
                sprite(1 + shape, x, y);
                if (c > 0 && cell(b, r, c - 1) != -1 && !days(b, r, c - 1))
                    sprite(7, x - 16, y);
                if (r > 0 && cell(b, r - 1, c) != -1 && !days(b, r - 1, c))
                    sprite(8, x, y - 16);
            }
            sprite(t + 17, x, y);
            if (d)
                number(&gs_big, c * 32 + 6, r * 32 + 16, 0xd6, d);
        }
    /* the crafts at home, one a hangar */
    int hr = 0, hc = -1;
    for (int i = 0; i < CRAFTS; ++i) {
        const uint8_t *p = gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE;
        if ((int8_t)p[0] == -1 || p[0] >= 5 || !(p[0x64] & 1) || get16(p + 0x1a) != base_loc)
            continue;
        bool found = false;
        while (hr < 6) {
            if (++hc == 6) {
                ++hr;
                hc = 0;
                if (hr == 6)
                    break;
            }
            if (cell(b, hr, hc) == 16 && !days(b, hr, hc)) {
                found = true;
                break;
            }
        }
        if (found)
            sprite(33 + p[0], hc * 32 + 19, hr * 32 + 20);
    }
}

/* a base's small plan (0x17da0) */
static void plan(int idx, int x, int y)
{
    sprite(41, x, y);
    if (idx >= BASES || (base(idx)[0x120] & 1))
        return;
    const uint8_t *b = base(idx);
    for (int r = 0; r < 6; ++r)
        for (int c = 0; c < 6; ++c) {
            const int t = cell(b, r, c);
            if (t == -1)
                continue;
            const int k = days(b, r, c) ? 0x20 : 0x30, px = x + 2 + c * 2, py = y + 2 + r * 2;
            if (t < 16) {
                put_px(px, py, (uint8_t)(k + 1));
                put_px(px + 1, py, (uint8_t)(k + 3));
                put_px(px, py + 1, (uint8_t)(k + 3));
                put_px(px + 1, py + 1, (uint8_t)(k + 5));
            } else if (t == 16) {
                for (int i = 0; i < 16; ++i)
                    put_px(px + i % 4, py + i / 4, (uint8_t)(hangar_plan[i] + k));
            }
        }
}

/* the 8 plans and the shown one's frame (0x17c50) */
static void plans(int shown)
{
    for (int i = 0; i < BASES; ++i)
        plan(i, 192 + i * 16, 41);
    const int x = 192 + shown * 16;
    for (int i = 0; i < 16; ++i) {
        put_px(x + i, 41, 0x40);
        put_px(x + i, 41 + 15, 0x40);
        put_px(x, 41 + i, 0x40);
        put_px(x + 15, 41 + i, 0x40);
    }
}

static const int labels[11] = {
    STR_NEW_BASE, STR_INFO, STR_SOLDIERS, STR_EQUIP, STR_BUILD, STR_RESEARCH,
    STR_MAKE, STR_TRANSFER, STR_BUY, STR_SELL, STR_GLOBE,
};

/* the base's picture (0x17900) */
static void draw(int idx, int base_loc, const gs_input *in)
{
    char s[24];
    memset(gs_fb, 0, GS_W * GS_H);
    snprintf(s, sizeof(s), "%.16s", (const char *)base(idx));
    gs_draw_text(&gs_big, 193, 0, ink(0xf2), s);
    uint8_t id[2] = {0, 0};
    const int z = gs_ufo_zone(get16(loc(base_loc) + 2), get16(loc(base_loc) + 4));
    gs_org_read(0x66208 + z * 2, id, 2);
    gs_draw_text(&gs_small, 194, 16, ink(0xf7), gs_str(&gs_text, get16(id) > 0 ? get16(id) - 1 : 0));
    const char *funds = gs_str(&gs_text, STR_FUNDS);
    gs_draw_text(&gs_small, 194, 24, ink(0xdb), funds);
    number(&gs_small, 194 + gs_text_width(&gs_small, funds), 24, 0xdb,
           (int)gs_le32(gs_state[GS_F_LIGLOB].data));
    squares(idx, base_loc);
    if (in->mouse_x < 192 && in->mouse_y > 7) {
        const int c = in->mouse_x / 32, r = (in->mouse_y - 8) / 32;
        int t = r < 6 ? cell(base(idx), r, c) : -1;
        if (t != -1) {
            if (t > 16)
                t = 16;
            const int name = get16(gs_state[GS_F_FACIL].data + t * FACIL_SIZE);
            gs_draw_text(&gs_small, 0, 0, ink(0xdb), gs_str(&gs_text, name > 0 ? name - 1 : 0));
        }
    }
    plans(idx);
    for (int i = 0; i < 11; ++i)
        gs_ui_button(192, 58 + i * 13, 128, 12, gs_str(&gs_text, labels[i]), 0xd6);
}

/* ------------------------------------------------------- information */

static int count_built(const uint8_t *b, int type)
{
    int n = 0;
    for (int i = 0; i < 36; ++i)
        n += b[0x16 + i] == type && !b[0x3a + i];
    return n;
}

/* a bar's frame at (x, y): its top and bottom rows, its end (0x1e030) */
static void bar(int x, int y, unsigned len, uint8_t color)
{
    const int n = len > 150 ? 150 : (int)len;
    for (int i = 0; i < n; ++i) {
        put_px(x + i, y + 1, color);
        put_px(x + i, y + 5, color);
    }
    if (n < 150)
        for (int j = 1; j <= 5; ++j)
            put_px(x + n, y + j, color);
}

static void fill(int x, int y, unsigned len, uint8_t color)
{
    const int n = len > 150 ? 150 : (int)len;
    for (int i = 0; i < n; ++i)
        for (int j = 2; j <= 4; ++j)
            put_px(x + i, y + j, color);
}

/* "12:34" from x */
static void pair(int x, int y, int used, int all)
{
    char s[24];
    snprintf(s, sizeof(s), "%d:%d", used, all);
    gs_draw_text(&gs_small, x, y, ink(0xd1), s);
}

static int text_at(const gs_font *f, int x, int y, int color, const char *s)
{
    gs_draw_text(f, x, y, ink(color), s);
    return x + gs_text_width(f, s);
}

/* the original's dots up to x (0x275e0) */
static int dots_to(int x, int to, int y, int color)
{
    const int step = gs_text_width(&gs_small, ".") + 2;
    while (x < to) {
        gs_draw_text(&gs_small, x, y, ink(color), ".");
        x += step;
    }
    return x;
}

/* "$" and the amount from x */
static void cost_at(int x, int y, int color, int32_t v)
{
    char s[16];
    snprintf(s, sizeof(s), "%ld", (long)v);
    text_at(&gs_small, text_at(&gs_small, x, y, color, "$"), y, color, s);
}

/* one row of the monthly costs: name, cost each, how many, cost */
static int32_t cost_row(int y, const char *name, int32_t each, int n)
{
    char s[16];
    int x = text_at(&gs_small, 10, y, 0xdb, name);
    x = text_at(&gs_small, dots_to(x, 135, y, 0xdb), y, 0xdb, "$");
    snprintf(s, sizeof(s), "%ld", (long)each);
    x = text_at(&gs_small, x, y, 0xdb, s);
    dots_to(x, 205, y, 0xdb);
    snprintf(s, sizeof(s), "%d", n);
    x = text_at(&gs_small, 205, y, 0xdb, s);
    cost_at(dots_to(x, 250, y, 0xdb), y, 0xdb, each * n);
    return each * n;
}

/* "Месячные затраты" (0x284b0): the crafts' rent, the salaries, the
 * facilities' maintenance, their total and this month's income */
static void monthly_costs(gs_input *in, int idx, int base_loc, int month)
{
    const uint8_t *b = base(idx);
    int soldiers = 0, rangers = 0, interceptors = 0;
    for (int i = 0; i < 250; ++i) {
        const uint8_t *so = gs_state[GS_F_SOLDIER].data + i * 68;
        soldiers += get16(so) != -1 && get16(so + 2) == base_loc;
    }
    for (int l = 0; l < LOCS; ++l) {
        if (loc(l)[0] != 2)
            continue;
        const uint8_t *c = gs_state[GS_F_CRAFT].data + loc(l)[1] * CRAFT_SIZE;
        if (get16(c + 0x1a) != base_loc)
            continue;
        rangers += c[0] == 0;
        interceptors += c[0] == 3;
    }
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(6); /* the original's 7th */
    gs_ui_window(0, 0, 320, 200, 0xf2 + 2);
    const char *title = gs_str(&gs_text, 954);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, title) / 2, 12, ink(0xf2), title);
    gs_draw_text(&gs_small, 115, 32, ink(0xf2), gs_str(&gs_text, 958));
    gs_draw_text(&gs_small, 195, 32, ink(0xf2), gs_str(&gs_text, 959));
    gs_draw_text(&gs_small, 250, 32, ink(0xf2), gs_str(&gs_text, 960));
    gs_draw_text(&gs_small, 10, 48, ink(0xf2), gs_str(&gs_text, 955));
    int32_t total = cost_row(56, gs_str(&gs_text, 569), 500000, rangers);
    total += cost_row(64, gs_str(&gs_text, 572), 600000, interceptors);
    gs_draw_text(&gs_small, 10, 80, ink(0xf2), gs_str(&gs_text, 956));
    total += cost_row(88, gs_str(&gs_text, 129), 20000, soldiers);
    total += cost_row(96, gs_str(&gs_text, 130), 25000, b[0x5e]);
    total += cost_row(104, gs_str(&gs_text, 131), 30000, b[0x5f]);
    int x = text_at(&gs_small, 10, 120, 0xf2, gs_str(&gs_text, 957));
    int32_t upkeep = 0;
    for (int i = 0; i < 36; ++i) {
        const int t = (int8_t)b[0x16 + i];
        if (t != -1 && t <= 16 && !b[0x3a + i])
            upkeep += gs_state[GS_F_FACIL].data[t * FACIL_SIZE + 5] * 1000;
    }
    total += upkeep;
    cost_at(dots_to(x, 250, 120, 0xdb), 120, 0xdb, upkeep);
    x = text_at(&gs_small, 205, 136, 0xd1, gs_str(&gs_text, 960));
    cost_at(dots_to(x, 250, 136, 0xd1), 136, 0xd1, total);
    int32_t income = 0;
    for (int c = 0; c < 16; ++c)
        income += get16(gs_state[GS_F_DIPLOM].data + c * 36 + 4 + month * 2) * 1000;
    char s[16];
    snprintf(s, sizeof(s), "%ld", (long)income);
    x = text_at(&gs_small, 10, 136, 0xdb, gs_str(&gs_text, 161));
    text_at(&gs_small, text_at(&gs_small, x, 136, 0xdb, "=$"), 136, 0xdb, s);
    gs_ui_button(10, 170, 300, 20, gs_str(&gs_text, 76), 0xf2);
    gs_ui_wait_button(in, 10, 170, 300, 20);
}

/* the base's information (0x1cf00): the base to show next */
static int information(gs_input *in, int idx, int month)
{
    char s[24];
    uint8_t sizes[96];
    if (!gs_org_read(0x65300, sizes, sizeof(sizes)))
        memset(sizes, 0, sizeof(sizes));
    unsigned prev = ~0u;
    for (;;) {
        int base_loc = 0;
        while (base_loc < LOCS && !(loc(base_loc)[0] == 3 && loc(base_loc)[1] == idx))
            ++base_loc;
        const uint8_t *b = base(idx);
        /* the counts (0x1a200, 0x1b0b0, 0x20160, 0x20300, 0x204a0) */
        const uint8_t *pj = gs_state[GS_F_PROJECT].data + idx * 288;
        const uint8_t *bp = gs_state[GS_F_BPROD].data + idx * 350;
        int sci_busy = 0, eng_busy = 0, work_used = 0;
        for (int i = 0; i < 96; ++i)
            sci_busy += pj[0xc0 + i];
        for (int i = 0; i < 35; ++i) {
            const int n = get16(bp + 0x8c + i * 2);
            if (n) {
                eng_busy += n;
                work_used += n + get16(gs_state[GS_F_PRODUCT].data + i * 18 + 6);
            }
        }
        const int labs = count_built(b, 2) * 50, works = count_built(b, 3) * 50;
        const int hangars = count_built(b, 16), quarters = count_built(b, 1) * 50;
        int crafts = 0, coming = 0, making = 0;
        for (int l = 0; l < LOCS; ++l)
            if (loc(l)[0] == 2 &&
                get16(gs_state[GS_F_CRAFT].data + loc(l)[1] * CRAFT_SIZE + 0x1a) == base_loc)
                ++crafts;
        int soldiers = 0, free_soldiers = 0, sci = b[0x5f], eng = b[0x5e], people = sci + eng;
        for (int i = 0; i < 250; ++i) {
            const uint8_t *so = gs_state[GS_F_SOLDIER].data + i * 68;
            if (get16(so) == -1 || get16(so + 2) != base_loc)
                continue;
            ++people;
            ++soldiers;
            if (get16(so + 4) == -1)
                ++free_soldiers;
        }
        int stored = 0;
        for (int i = 0; i < 96; ++i)
            stored += sizes[i] * (uint16_t)get16(b + 0x60 + i * 2);
        for (int i = 0; i < 100; ++i) {
            const uint8_t *t = gs_state[GS_F_TRANSFER].data + i * 8;
            const int n = get16(t + 6);
            if (n && t[3] == 1 && t[1] == base_loc)
                ++coming;
            if (n && t[3] >= 2 && t[1] == base_loc) {
                people += n;
                if (t[3] == 2)
                    ++soldiers;
                if (t[3] == 3)
                    sci += n;
                if (t[3] == 4)
                    eng += n;
            }
            if (n && t[3] == 0 && t[1] == base_loc && get16(t + 4) >= 0 && get16(t + 4) < 96)
                stored += sizes[get16(t + 4)] * n;
        }
        for (int i = 0; i < 35; ++i)
            if ((bp[i * 4] | bp[i * 4 + 1] | bp[i * 4 + 2] | bp[i * 4 + 3]) &&
                gs_state[GS_F_PRODUCT].data[i * 18 + 0x0e] >= 0xc8)
                making += get16(bp + 0xd2 + i * 2) - get16(bp + 0x118 + i * 2);
        const int hangars_used = crafts + coming + making;
        const int store_room = (int16_t)(count_built(b, 7) * 500) / 10;
        int store_used = (int16_t)stored / 10;
        if (store_used > store_room)
            store_used = store_room;

        gs_ui_back("GEOGRAPH/BACK07.SCR");
        memcpy(gs_fb, gs_back, GS_W * GS_H);
        snprintf(s, sizeof(s), "%.16s", (const char *)b);
        gs_draw_text(&gs_big, 8, 8, ink(0xf2), s);
        for (int i = 0; i < BASES; ++i)
            plan(i, 182 + i * 16, 8);
        for (int i = 0; i < 16; ++i) {
            put_px(182 + idx * 16 + i, 8, 0x40);
            put_px(182 + idx * 16 + i, 8 + 15, 0x40);
            put_px(182 + idx * 16, 8 + i, 0x40);
            put_px(182 + idx * 16 + 15, 8 + i, 0x40);
        }
        gs_draw_text(&gs_small, 8, 30, ink(0xf2), gs_str(&gs_text, 128));
        gs_draw_text(&gs_small, 8, 41, ink(0xd6), gs_str(&gs_text, 129));
        gs_draw_text(&gs_small, 8, 51, ink(0xd6), gs_str(&gs_text, 130));
        gs_draw_text(&gs_small, 8, 61, ink(0xd6), gs_str(&gs_text, 131));
        pair(126, 41, free_soldiers, soldiers);
        bar(166, 42, (uint8_t)soldiers, 0x15);
        fill(166, 42, (uint8_t)free_soldiers, 0x10);
        pair(126, 51, b[0x5e] - eng_busy, eng);
        bar(166, 52, (uint8_t)eng, 0x15);
        fill(166, 52, (uint8_t)(b[0x5e] - eng_busy), 0x10);
        pair(126, 61, b[0x5f] - sci_busy, sci);
        bar(166, 62, (uint8_t)sci, 0x15);
        fill(166, 62, (uint8_t)(b[0x5f] - sci_busy), 0x10);
        gs_draw_text(&gs_small, 8, 72, ink(0xf2), gs_str(&gs_text, 132));
        for (int i = 0; i < 5; ++i)
            gs_draw_text(&gs_small, 8, 83 + i * 10, ink(0xd6), gs_str(&gs_text, 133 + i));
        const int used[5] = {people, store_used, sci_busy, work_used, hangars_used};
        const int room[5] = {quarters, store_room, labs, works, hangars};
        for (int i = 0; i < 5; ++i) {
            const int y = 83 + i * 10;
            pair(126, y, used[i], room[i]);
            const unsigned scale = i == 4 ? 18 : 0;
            bar(166, y + 1, (uint8_t)(scale ? room[i] * 18 : room[i] / 2), 0x35);
            fill(166, y + 1, (uint8_t)(scale ? used[i] * 18 : used[i] / 2), 0x30);
        }
        int defence = 0, small = 0, large = 0;
        for (int i = 0; i < 36; ++i) {
            const int t = (int8_t)b[0x16 + i];
            if (b[0x3a + i] || t == -1 || t >= 16)
                continue;
            defence += get16(gs_state[GS_F_FACIL].data + t * FACIL_SIZE + 8);
            small += t == 4;
            large += t == 5 || t == 15; /* the hyperwave decoder too, as the original */
        }
        gs_draw_text(&gs_small, 8, 138, ink(0xd6), gs_str(&gs_text, 139));
        snprintf(s, sizeof(s), "%d", (int16_t)defence);
        gs_draw_text(&gs_small, 126, 138, ink(0xd1), s);
        bar(166, 139, (uint8_t)((int16_t)defence / 8), 0x25);
        fill(166, 139, (uint8_t)((int16_t)defence / 8), 0x20);
        gs_draw_text(&gs_small, 8, 153, ink(0xd6), gs_str(&gs_text, 138));
        /* the radars' numbers go at 136 in language 1, here always 0 */
        snprintf(s, sizeof(s), "%d", small);
        gs_draw_text(&gs_small, 126, 153, ink(0xd1), s);
        bar(166, 154, (uint8_t)(small * 25), 0x85);
        fill(166, 154, (uint8_t)(small * 25), 0x80);
        gs_draw_text(&gs_small, 8, 163, ink(0xd6), gs_str(&gs_text, 933));
        snprintf(s, sizeof(s), "%d", large);
        gs_draw_text(&gs_small, 126, 163, ink(0xd1), s);
        bar(166, 164, (uint8_t)(large * 25), 0x85);
        fill(166, 164, (uint8_t)(large * 25), 0x80);
        gs_ui_button(10, 180, 30, 14, gs_str(&gs_text, 76), 0xf7);
        gs_ui_button(46, 180, 80, 14, gs_str(&gs_text, 140), 0xf7);
        gs_ui_button(132, 180, 80, 14, gs_str(&gs_text, 934), 0xf7);
        gs_ui_button(218, 180, 92, 14, gs_str(&gs_text, 954), 0xf7);

        for (int next = -2; next == -2 && plat_running();) {
            plat_poll(in);
            gs_ui_present(in);
            const unsigned clicked = in->buttons & ~prev;
            prev = in->buttons;
            for (int i = 0; i < in->pressed_count; ++i)
                if (in->pressed[i] == GS_KEY_ESC)
                    return idx;
            if (!(clicked & GS_MOUSE_LEFT))
                continue;
            const int x = in->mouse_x, y = in->mouse_y;
            if (x >= 182 && x < 310 && y >= 8 && y < 24) { /* another base */
                const int i = (x - 182) / 16;
                if (i != idx && i < BASES && !(base(i)[0x120] & 1)) {
                    idx = i;
                    next = i;
                }
            } else if (y >= 180 && y < 194 && x >= 10 && x < 40) {
                return idx; /* OK */
            } else if (y >= 180 && y < 194 && x >= 218 && x < 310) {
                monthly_costs(in, idx, base_loc, month);
                next = idx;
            }
        }
        if (!plat_running())
            return idx;
    }
}

/* one base shown: the base to show next, -1 back to the globe (0x17670) */
static int show(gs_input *in, int idx, int month)
{
    int base_loc = 0;
    while (base_loc < LOCS && !(loc(base_loc)[0] == 3 && loc(base_loc)[1] == idx))
        ++base_loc;
    if (base_loc == LOCS)
        return -1;
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        draw(idx, base_loc, in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return -1;
        if (!(clicked & GS_MOUSE_LEFT) || in->mouse_x < 192)
            continue;
        const int x = in->mouse_x, y = in->mouse_y;
        if (y >= 41 && y < 58) { /* another base's plan */
            const int i = (x - 192) / 16;
            if (i != idx && i < BASES && !(base(i)[0x120] & 1))
                return i;
            continue;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 10)
            return -1; /* the globe */
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 1)
            return information(in, idx, month);
    }
    return -1;
}

void gs_bases(gs_input *in, int month)
{
    if (!gs_state_loaded() || !load())
        return;
    if (current < 0 || current >= BASES || (base(current)[0x120] & 1)) {
        current = 0;
        while (current < BASES && (base(current)[0x120] & 1))
            ++current;
        if (current == BASES)
            return;
    }
    gs_load_palette(1, gs_palette); /* PALETTES.DAT's 2nd (0x44bf0(2)) */
    plat_set_palette(gs_palette, 0, 256);
    for (int next = current; next != -1;) {
        current = next;
        next = show(in, current, month);
    }
    gs_load_palette(0, gs_palette);
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
}
