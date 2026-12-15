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
 * Its buttons: the information (its lists, monthly costs, the name typed),
 * building (0x18460), research and manufacture (gs_work.c), transfers,
 * purchase and sales; a facility clicked is dismantled (0x206c0).
 *
 * A new base: its place on the globe, its cost, name and lift
 * (gs_base_new); the soldiers and the crafts in gs_crew.c.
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

static void sprite(int n, int x, int y);

void gs_base_sprite(int n, int x, int y)
{
    if (load())
        sprite(n, x, y);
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

/* a base's people and room (0x1a200, 0x1b0b0, 0x20160, 0x20300, 0x204a0) */
typedef struct {
    int sci_busy, eng_busy, work_used, labs, works, hangars, quarters, stores;
    int crafts, coming, making, soldiers, free_soldiers, sci, eng, people, stored;
} capacity;

static void capacities(int idx, int base_loc, const uint8_t *sizes, capacity *c)
{
    const uint8_t *b = base(idx);
    const uint8_t *pj = gs_state[GS_F_PROJECT].data + idx * 288;
    const uint8_t *bp = gs_state[GS_F_BPROD].data + idx * 350;
    memset(c, 0, sizeof(*c));
    for (int i = 0; i < 96; ++i)
        c->sci_busy += pj[0xc0 + i];
    for (int i = 0; i < 35; ++i) {
        const int n = get16(bp + 0x8c + i * 2);
        if (n) {
            c->eng_busy += n;
            c->work_used += n + get16(gs_state[GS_F_PRODUCT].data + i * 18 + 6);
        }
    }
    c->labs = count_built(b, 2) * 50;
    c->works = count_built(b, 3) * 50;
    c->hangars = count_built(b, 16);
    c->quarters = count_built(b, 1) * 50;
    c->stores = count_built(b, 7) * 500;
    for (int l = 0; l < LOCS; ++l)
        if (loc(l)[0] == 2 &&
            get16(gs_state[GS_F_CRAFT].data + loc(l)[1] * CRAFT_SIZE + 0x1a) == base_loc)
            ++c->crafts;
    c->sci = b[0x5f];
    c->eng = b[0x5e];
    c->people = c->sci + c->eng;
    for (int i = 0; i < 250; ++i) {
        const uint8_t *so = gs_state[GS_F_SOLDIER].data + i * 68;
        if (get16(so) == -1 || get16(so + 2) != base_loc)
            continue;
        ++c->people;
        ++c->soldiers;
        if (get16(so + 4) == -1)
            ++c->free_soldiers;
    }
    for (int i = 0; i < 96; ++i)
        c->stored += sizes[i] * (uint16_t)get16(b + 0x60 + i * 2);
    for (int i = 0; i < 100; ++i) {
        const uint8_t *t = gs_state[GS_F_TRANSFER].data + i * 8;
        const int n = get16(t + 6);
        if (n && t[3] == 1 && t[1] == base_loc)
            ++c->coming;
        if (n && t[3] >= 2 && t[1] == base_loc) {
            c->people += n;
            if (t[3] == 2)
                ++c->soldiers;
            if (t[3] == 3)
                c->sci += n;
            if (t[3] == 4)
                c->eng += n;
        }
        if (n && t[3] == 0 && t[1] == base_loc && get16(t + 4) >= 0 && get16(t + 4) < 96)
            c->stored += sizes[get16(t + 4)] * n;
    }
    for (int i = 0; i < 35; ++i)
        if ((bp[i * 4] | bp[i * 4 + 1] | bp[i * 4 + 2] | bp[i * 4 + 3]) &&
            gs_state[GS_F_PRODUCT].data[i * 18 + 0x0e] >= 0xc8)
            c->making += get16(bp + 0xd2 + i * 2) - get16(bp + 0x118 + i * 2);
}

int gs_base_free_hangars(int idx)
{
    uint8_t sizes[96] = {0};
    int base_loc = 0;
    while (base_loc < LOCS && !(loc(base_loc)[0] == 3 && loc(base_loc)[1] == idx))
        ++base_loc;
    capacity c;
    capacities(idx, base_loc, sizes, &c);
    return c.hangars - (c.crafts + c.coming + c.making);
}

/* -------------------------------------------------- the information's lists */

typedef struct {
    int idx;
    uint8_t sizes[96];
} stores_ctx;

/* "Транспортировка" (0x1dbe0): what is on its way to the base */
static void transfers_header(const gs_list *l)
{
    const char *t = gs_str(&gs_text, 141);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(l->color), t);
    gs_draw_text(&gs_small, l->x + 10, l->y + 24, ink(l->color), gs_str(&gs_text, 97));
    gs_draw_text(&gs_small, l->x + 125, l->y + 24, ink(l->color), gs_str(&gs_text, 127));
    gs_draw_text(&gs_small, l->x + 170, l->y + 24, ink(l->color), gs_str(&gs_text, 142));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), l->color);
}

static const char *craft_type_name(int type)
{
    uint8_t id[2] = {0, 0};
    gs_org_read(0x6211a + type * 28, id, 2);
    return gs_str(&gs_text, get16(id) > 0 ? get16(id) - 1 : 0);
}

static void transfers_row(const gs_list *l, int item, int y)
{
    char s[40];
    const uint8_t *t = gs_state[GS_F_TRANSFER].data + item * 8;
    const int what = get16(t + 4), x = l->x + 10;
    if (t[3] == 0) {
        const int n = gs_org_item_name(what);
        gs_draw_text(&gs_small, x, y, ink(0xdb), n >= 0 ? gs_str(&gs_text, n) : "");
    }
    if (t[3] == 1) {
        int type = what;
        if (t[0] != 0xff)
            type = (int8_t)gs_state[GS_F_CRAFT].data[loc(what)[1] * CRAFT_SIZE];
        const char *name = craft_type_name(type);
        gs_draw_text(&gs_small, x, y, ink(0xdb), name);
        if (t[0] != 0xff) {
            snprintf(s, sizeof(s), "-%d", get16(loc(what) + 0xa));
            gs_draw_text(&gs_small, x + gs_text_width(&gs_small, name), y, ink(0xdb), s);
        }
    }
    if (t[3] == 2) {
        snprintf(s, sizeof(s), "%.25s", (const char *)gs_state[GS_F_SOLDIER].data + what * 68 + 0x10);
        gs_draw_text(&gs_small, x, y, ink(0xdb), s);
    }
    if (t[3] == 3)
        gs_draw_text(&gs_small, x, y, ink(0xdb), gs_str(&gs_text, 131));
    if (t[3] == 4)
        gs_draw_text(&gs_small, x, y, ink(0xdb), gs_str(&gs_text, 130));
    snprintf(s, sizeof(s), "%d", get16(t + 6));
    gs_draw_text(&gs_small, l->x + 0xa5, y, ink(0xdb), s);
    snprintf(s, sizeof(s), "%d", t[2]);
    gs_draw_text(&gs_small, l->x + 0xdc, y, ink(0xdb), s);
}

static void transfers(gs_input *in, int base_loc)
{
    int16_t items[100];
    int n = 0;
    for (int i = 0; i < 100; ++i) {
        const uint8_t *t = gs_state[GS_F_TRANSFER].data + i * 8;
        if (get16(t + 6) && t[1] == base_loc)
            items[n++] = (int16_t)i;
    }
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(6); /* the original's 7th */
    const gs_list l = {.x = 16, .y = 10, .w = 288, .h = 180, .color = 0xf7, .row_h = 8,
                       .top = 32, .bottom = 156, .count = n, .items = items,
                       .header = transfers_header, .row = transfers_row,
                       .buttons = 1, .button = {{24, 166, 272, 16}},
                       .open_steps = 20, .open_x = 144, .open_y = 90, .open_w = 32,
                       .open_h = 20}; /* opened in steps (0x1dc24) */
    int first = 0;
    gs_ui_list(in, &l, &first);
}

/* "Запасы" (0x211b0): the base's stores and the room they take */
static void stores_header(const gs_list *l)
{
    const char *t = gs_str(&gs_text, 134);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(l->color), t);
    gs_draw_text(&gs_small, l->x + 10, l->y + 32, ink(l->color), gs_str(&gs_text, 97));
    gs_draw_text(&gs_small, l->x + l->w / 2 - 8, l->y + 32, ink(l->color), gs_str(&gs_text, 127));
    gs_draw_text(&gs_small, l->x + l->w * 3 / 4, l->y + 32, ink(l->color), gs_str(&gs_text, 335));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), l->color);
}

static void stores_row(const gs_list *l, int item, int y)
{
    char s[16];
    const stores_ctx *c = l->ctx;
    const int name = gs_org_item_name(item);
    gs_draw_text(&gs_small, l->x + 10, y, ink(0xdb), name >= 0 ? gs_str(&gs_text, name) : "");
    const unsigned n = (uint16_t)get16(base(c->idx) + 0x60 + item * 2);
    snprintf(s, sizeof(s), "%u", n);
    gs_draw_text(&gs_small, l->x + l->w / 2 + 12, y, ink(0xdb), s);
    unsigned room = (uint16_t)(c->sizes[item] * n);
    room = room >= 10 ? room / 10 : room != 0;
    snprintf(s, sizeof(s), "%u", room);
    gs_draw_text(&gs_small, l->x + l->w * 3 / 4 + 24, y, ink(0xdb), s);
}

static void stores(gs_input *in, int idx)
{
    static stores_ctx c;
    int16_t items[96];
    int n = 0;
    c.idx = idx;
    if (!gs_org_read(0x65300, c.sizes, sizeof(c.sizes)))
        memset(c.sizes, 0, sizeof(c.sizes));
    for (int i = 0; i < 96; ++i)
        if (get16(base(idx) + 0x60 + i * 2))
            items[n++] = (int16_t)i;
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(0); /* the original's 1st */
    const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                       .top = 32, .bottom = 176, .count = n, .items = items,
                       .header = stores_header, .row = stores_row, .buttons = 1,
                       .button = {{10, 176, 300, 16}}, .ctx = &c};
    int first = 0;
    gs_ui_list(in, &l, &first);
}

/* the base's name typed over itself (0x3dfb0, the big font, 15 bytes):
 * the characters while it is narrower than 14 of them, backspace, a
 * blinking '*', Enter to end */
static void rename_base(gs_input *in, int idx)
{
    gs_ui_edit(in, (char *)base(idx), 15, 8, 8, true, 0xf2);
}

/* ------------------------------------------------------------ purchase */

/* the original's message window (0x391c0): one of its messages (0x680e4)
 * over the screen, OK */
static void message(gs_input *in, int n, int color)
{
    uint8_t id[2] = {0, 0};
    gs_org_read(0x680e4 + n * 2, id, 2);
    gs_ui_window(32, 20, 256, 160, color + 2);
    gs_ui_text_block(&gs_big, 160, 240, 90, 16, ink(color), gs_str(&gs_text, get16(id) - 1));
    gs_ui_button(100, 154, 120, 18, gs_str(&gs_text, 76), color);
    gs_ui_wait_button(in, 100, 154, 120, 18);
}

void gs_base_message(gs_input *in, int n, int color) { message(in, n, color); }

enum { PURCHASES = 91, PURCHASE_SIZE = 20 };

static uint8_t *purchase_entry(int i) { return gs_state[GS_F_PURCHASE].data + i * PURCHASE_SIZE; }

static int32_t get32(const uint8_t *p) { return gs_le32(p); }

/* what the orders cost (0x1cb40) */
static int32_t orders_cost(void)
{
    int32_t total = 0;
    for (int i = 0; i < PURCHASES; ++i)
        total += get32(purchase_entry(i) + 6) * (int32_t)gs_le16u(purchase_entry(i) + 0x10);
    return total;
}

static void purchase_header(const gs_list *l)
{
    char s[24];
    const char *t = gs_str(&gs_text, 123);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(l->color), t);
    int x = text_at(&gs_small, l->x + 10, l->y + 24, l->color, gs_str(&gs_text, 124));
    snprintf(s, sizeof(s), "$%ld", (long)get32(gs_state[GS_F_LIGLOB].data));
    text_at(&gs_small, x, l->y + 24, 0xd1, s);
    x = text_at(&gs_small, l->x + l->w / 2, l->y + 24, l->color, gs_str(&gs_text, 125));
    snprintf(s, sizeof(s), "$%ld", (long)orders_cost());
    text_at(&gs_small, x, l->y + 24, 0xd1, s);
    gs_draw_text(&gs_small, l->x + 10, l->y + 32, ink(l->color), gs_str(&gs_text, 97));
    gs_draw_text(&gs_small, l->x + l->w / 2 - 8, l->y + 32, ink(l->color), gs_str(&gs_text, 126));
    gs_draw_text(&gs_small, l->x + l->w * 3 / 4 + 16, l->y + 32, ink(l->color), gs_str(&gs_text, 127));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), l->color);
    gs_ui_button(l->button[1].x, l->button[1].y, l->button[1].w, l->button[1].h,
                 gs_str(&gs_text, 71), l->color);
}

static void purchase_row(const gs_list *l, int item, int y)
{
    char s[16];
    const uint8_t *e = purchase_entry(item);
    const char *name = "";
    if (e[0] == 0) {
        const int n = gs_org_item_name(e[1]);
        name = n >= 0 ? gs_str(&gs_text, n) : "";
    } else if (e[0] == 1) {
        name = craft_type_name(e[1]);
    } else {
        uint8_t id[2] = {0, 0};
        gs_org_read(0x661fe + e[0] * 2, id, 2);
        name = gs_str(&gs_text, get16(id) - 1);
    }
    gs_draw_text(&gs_small, l->x + 10, y, ink(0xdb), name);
    snprintf(s, sizeof(s), "%ld", (long)get32(e + 6));
    gs_draw_text(&gs_small, l->x + l->w / 2 + 12, y, ink(0xdb), s);
    snprintf(s, sizeof(s), "%u", gs_le16u(e + 0x10));
    gs_draw_text(&gs_small, l->x + l->w * 3 / 4 + 24, y, ink(0xdb), s);
}

/* a free transfer (0x1cbe0) */
static uint8_t *free_transfer(void)
{
    for (int i = 0; i < 100; ++i) {
        uint8_t *t = gs_state[GS_F_TRANSFER].data + i * 8;
        if (!get16(t + 6))
            return t;
    }
    return NULL;
}

static void order(uint8_t *t, int base_loc, const uint8_t *e, int what, int count)
{
    t[0] = 0xff;
    t[1] = (uint8_t)base_loc;
    t[2] = e[0x0e];
    t[3] = e[0];
    gs_put16(t + 4, (unsigned)what);
    gs_put16(t + 6, (unsigned)count);
}

/* "Закупка/Наём" (0x1c110): items, crafts and people ordered for the base,
 * paid on OK and on their way; each kind limited by the room left for it */
static void purchase(gs_input *in, int idx, int base_loc, int month)
{
    uint8_t sizes[96];
    if (!gs_org_read(0x65300, sizes, sizeof(sizes)))
        memset(sizes, 0, sizeof(sizes));
    capacity c;
    capacities(idx, base_loc, sizes, &c);
    const int hangars_free = c.hangars - (c.crafts + c.coming + c.making);
    const int stores_free = (int16_t)c.stores - (int16_t)c.stored;
    const int quarters_free = c.quarters - c.people;
    int crafts = 0, stored = 0, people = 0;
    for (int i = 0; i < PURCHASES; ++i)
        gs_put16(purchase_entry(i) + 0x10, 0);
    int16_t items[PURCHASES];
    int n = 0, first = 0;
    for (int i = 0; i < PURCHASES; ++i)
        if (purchase_entry(i)[0x12])
            items[n++] = (int16_t)i;
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(0); /* the original's 1st */
    const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                       .top = 32, .bottom = 176, .count = n, .items = items,
                       .header = purchase_header, .row = purchase_row, .buttons = 2,
                       .button = {{8, 176, 148, 16}, {164, 176, 148, 16}}, .icons = 2,
                       .icon_x = {234, 246}, .icon_type = {2, 3}};
    while (plat_running()) {
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button == 2)
            break;
        if (p.button == 1) {
            const int32_t total = orders_cost();
            uint8_t *lg = gs_state[GS_F_LIGLOB].data;
            if (total > get32(lg)) {
                message(in, 6, 0xf2);
                continue;
            }
            gs_put32(lg, (uint32_t)(get32(lg) - total));
            gs_put32(lg + 4 + month * 4, (uint32_t)(get32(lg + 4 + month * 4) + total));
            for (int i = 0; i < PURCHASES; ++i) {
                const uint8_t *e = purchase_entry(i);
                const int count = gs_le16u(e + 0x10);
                if (!count)
                    continue;
                if (e[0] == 1) /* the crafts' rents */
                    for (int k = 0; k < count; ++k)
                        for (int j = 0; j < 30; ++j) {
                            uint8_t *r = gs_state[GS_F_LEASE].data + j * 6;
                            if (get16(r))
                                continue;
                            gs_put16(r, 0x24);
                            memcpy(r + 2, e + 6, 4);
                            break;
                        }
                if (e[0] == 2) { /* each soldier its own */
                    for (int k = 0; k < count; ++k) {
                        uint8_t *t = free_transfer();
                        if (!t) {
                            message(in, 7, 0xf2);
                            break;
                        }
                        const int s = gs_new_soldier();
                        if (s < 0) {
                            message(in, 8, 0xf2);
                            continue;
                        }
                        order(t, base_loc, e, s, 1);
                    }
                    continue;
                }
                uint8_t *t = free_transfer();
                if (t)
                    order(t, base_loc, e, e[1], count);
            }
            break;
        }
        if (!p.icon || p.item < 0)
            continue;
        uint8_t *e = purchase_entry(p.item);
        const int count = gs_le16u(e + 0x10);
        if (p.icon == 1) {
            bool ok = true;
            if (e[0] == 1 && crafts >= hangars_free) {
                message(in, 1, 0xf2);
                ok = false;
            }
            if (e[0] == 0 && stored >= stores_free) {
                message(in, 9, 0xf2);
                ok = false;
            }
            if (e[0] > 1 && e[0] < 5 && people >= quarters_free) {
                message(in, 10, 0xf2);
                ok = false;
            }
            if (count == 0xff || !ok)
                continue;
            gs_put16(e + 0x10, (unsigned)count + 1);
            if (orders_cost() > get32(gs_state[GS_F_LIGLOB].data)) {
                message(in, 6, 0xf2);
                gs_put16(e + 0x10, (unsigned)count);
                continue;
            }
            crafts += e[0] == 1;
            if (e[0] == 0)
                stored += sizes[e[1] % 96];
            people += e[0] > 1;
        } else if (count) {
            gs_put16(e + 0x10, (unsigned)count - 1);
            crafts -= e[0] == 1;
            if (e[0] == 0)
                stored -= sizes[e[1] % 96];
            people -= e[0] > 1;
        }
    }
}

/* --------------------------------------------------------------- sales */

/* how many of a purchase entry the base has to sell (0x1fe00): its stores,
 * its scientists and engineers not at work */
static int for_sale(int entry, int idx)
{
    const uint8_t *e = purchase_entry(entry), *b = base(idx);
    if (e[0] == 0)
        return get16(b + 0x60 + e[1] * 2);
    if (e[0] == 3) {
        int n = b[0x5f];
        for (int i = 0; i < 96; ++i)
            n -= gs_state[GS_F_PROJECT].data[idx * 288 + 0xc0 + i];
        return (int16_t)n;
    }
    if (e[0] == 4) {
        int n = b[0x5e];
        for (int i = 0; i < 35; ++i)
            n -= get16(gs_state[GS_F_BPROD].data + idx * 350 + 0x8c + i * 2);
        return (int16_t)n;
    }
    return 0;
}

typedef struct {
    int idx;
    int32_t total;
} sales_ctx;

static uint8_t *soldier(int i) { return gs_state[GS_F_SOLDIER].data + i * 68; }

static void sales_header(const gs_list *l)
{
    char s[24];
    const sales_ctx *c = l->ctx;
    const char *t = gs_str(&gs_text, 230);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(l->color), t);
    int x = text_at(&gs_small, 10, l->y + 24, l->color, gs_str(&gs_text, 231));
    snprintf(s, sizeof(s), "$%ld", (long)c->total);
    text_at(&gs_small, x, l->y + 24, l->color, s);
    x = text_at(&gs_small, 200, l->y + 24, l->color, gs_str(&gs_text, 232));
    snprintf(s, sizeof(s), "$%ld", (long)get32(gs_state[GS_F_LIGLOB].data));
    text_at(&gs_small, x, l->y + 24, l->color, s);
    gs_draw_text(&gs_small, 10, l->y + 32, ink(l->color), gs_str(&gs_text, 97));
    gs_draw_text(&gs_small, 140, l->y + 32, ink(l->color), gs_str(&gs_text, 127));
    gs_draw_text(&gs_small, 184, l->y + 32, ink(l->color), gs_str(&gs_text, 233));
    gs_draw_text(&gs_small, 280, l->y + 32, ink(l->color), gs_str(&gs_text, 234));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 233), l->color);
    gs_ui_button(l->button[1].x, l->button[1].y, l->button[1].w, l->button[1].h,
                 gs_str(&gs_text, 71), l->color);
}

static void sales_row(const gs_list *l, int item, int y)
{
    char s[40];
    const sales_ctx *c = l->ctx;
    int have, sold;
    const char *price = "$0";
    char money[16];
    if (item < 250) {
        snprintf(s, sizeof(s), "%.25s", (const char *)soldier(item) + 0x10);
        gs_draw_text(&gs_small, 10, y, ink(0xdb), s);
        sold = soldier(item)[0x29] != 0;
        have = 1 - sold;
    } else if (item < 300) {
        const uint8_t *e = loc(item - 250);
        const int type = (int8_t)gs_state[GS_F_CRAFT].data[e[1] * CRAFT_SIZE];
        snprintf(s, sizeof(s), "%s-%d", craft_type_name(type), get16(e + 0xa));
        gs_draw_text(&gs_small, 10, y, ink(0xdb), s);
        sold = e[0xe] != 0;
        have = 1 - sold;
    } else {
        const uint8_t *e = purchase_entry(item - 300);
        const char *name = "";
        if (e[0] == 0) {
            const int n = gs_org_item_name(e[1]);
            name = n >= 0 ? gs_str(&gs_text, n) : "";
        } else if (e[0] == 1) {
            name = craft_type_name(e[1]);
        } else {
            uint8_t id[2] = {0, 0};
            gs_org_read(0x661fe + e[0] * 2, id, 2);
            name = gs_str(&gs_text, get16(id) - 1);
        }
        gs_draw_text(&gs_small, 10, y, ink(0xdb), name);
        sold = gs_le16u(e + 0x10);
        have = for_sale(item - 300, c->idx) - sold;
        snprintf(money, sizeof(money), "$%ld", (long)get32(e + 0xa));
        price = money;
    }
    snprintf(s, sizeof(s), "%d", have);
    gs_draw_text(&gs_small, 166, y, ink(0xdb), s);
    snprintf(s, sizeof(s), "%d", sold);
    gs_draw_text(&gs_small, 228, y, ink(0xdb), s);
    gs_draw_text(&gs_small, 256, y, ink(0xdb), price);
}

/* "Продажа/Увольнение" (0x32830): the base's free soldiers, its crafts,
 * stores and free scientists and engineers marked to go; on OK the money
 * in, the crafts gone (their soldiers off, their load into the stores) */
static void sales(gs_input *in, int idx, int base_loc)
{
    static sales_ctx c;
    c.idx = idx;
    c.total = 0;
    for (int i = 0; i < PURCHASES; ++i)
        gs_put16(purchase_entry(i) + 0x10, 0);
    int first = 0;
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(0); /* the original's 1st */
    while (plat_running()) {
        int16_t items[250];
        int n = 0;
        for (int i = 0; i < 250 && n < 250; ++i) {
            const uint8_t *so = soldier(i);
            if (get16(so) != -1 && get16(so + 4) == -1 && so[0x29] != 1 &&
                get16(so + 2) == base_loc)
                items[n++] = (int16_t)i;
        }
        for (int l = 0; l < LOCS && n < 250; ++l)
            if (loc(l)[0] == 2 && loc(l)[0xe] != 1 &&
                get16(gs_state[GS_F_CRAFT].data + loc(l)[1] * CRAFT_SIZE + 0x1a) == base_loc)
                items[n++] = (int16_t)(250 + l);
        for (int i = 0; i < PURCHASES && n < 250; ++i)
            if (for_sale(i, idx))
                items[n++] = (int16_t)(300 + i);
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                           .top = 36, .bottom = 176, .count = n, .items = items,
                           .header = sales_header, .row = sales_row, .buttons = 2,
                           .button = {{8, 176, 148, 16}, {164, 176, 148, 16}}, .icons = 2,
                           .icon_x = {196, 208}, .icon_type = {2, 3}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button == 2)
            break;
        if (p.button == 1) {
            uint8_t *lg = gs_state[GS_F_LIGLOB].data;
            gs_put32(lg, (uint32_t)(get32(lg) + c.total));
            uint8_t *b = base(idx);
            for (int k = 0; k < LOCS; ++k) {
                uint8_t *e = loc(k);
                if (e[0] != 2 || e[0xe] != 2)
                    continue;
                e[0] = 0;
                uint8_t *cr = gs_state[GS_F_CRAFT].data + e[1] * CRAFT_SIZE;
                cr[0] = 0xff;
                for (int i = 0; i < 250; ++i)
                    if (get16(soldier(i)) != -1 && get16(soldier(i) + 4) == k)
                        gs_put16(soldier(i) + 4, 0xffff);
                for (int i = 0; i < 55; ++i)
                    gs_put16(b + 0x74 + i * 2, (unsigned)(get16(b + 0x74 + i * 2) + cr[0x2c + i]));
            }
            for (int i = 0; i < 250; ++i)
                if (get16(soldier(i)) != -1 && soldier(i)[0x29] == 2)
                    gs_put16(soldier(i), 0xffff);
            b[0x5f] = (uint8_t)(b[0x5f] - gs_le16u(purchase_entry(1) + 0x10));
            b[0x5e] = (uint8_t)(b[0x5e] - gs_le16u(purchase_entry(2) + 0x10));
            for (int i = 0; i < PURCHASES; ++i) {
                const uint8_t *e = purchase_entry(i);
                if (e[0] == 0 && gs_le16u(e + 0x10))
                    gs_put16(b + 0x60 + e[1] * 2,
                             (unsigned)(get16(b + 0x60 + e[1] * 2) - gs_le16u(e + 0x10)));
            }
            break;
        }
        if (!p.icon || p.item < 0)
            continue;
        const int item = p.item;
        if (item < 250) {
            soldier(item)[0x29] = p.icon == 1 ? 2 : 0;
        } else if (item < 300) {
            loc(item - 250)[0xe] = p.icon == 1 ? 2 : 0;
        } else {
            uint8_t *e = purchase_entry(item - 300);
            const int count = gs_le16u(e + 0x10);
            if (p.icon == 1 && count < for_sale(item - 300, idx)) {
                gs_put16(e + 0x10, (unsigned)count + 1);
                c.total += get32(e + 0xa);
            } else if (p.icon == 2 && count) {
                gs_put16(e + 0x10, (unsigned)count - 1);
                c.total -= get32(e + 0xa);
            }
        }
    }
    /* what was not sold no longer marked */
    for (int i = 0; i < 250; ++i)
        if (soldier(i)[0x29] == 2)
            soldier(i)[0x29] = 0;
    for (int k = 0; k < LOCS; ++k)
        if (loc(k)[0xe] == 2)
            loc(k)[0xe] = 0;
}

/* ------------------------------------------------------------ transfer */

/* small text with '\n' as a new line 8 below */
static void text_lines(int x, int y, int color, const char *s)
{
    char line[64];
    while (*s) {
        size_t n = 0;
        while (s[n] && s[n] != '\n' && n + 1 < sizeof(line)) {
            line[n] = s[n];
            ++n;
        }
        line[n] = 0;
        gs_draw_text(&gs_small, x, y, ink(color), line);
        s += n;
        if (*s == '\n')
            ++s;
        y += 8;
    }
}

/* the distance between two places (0x42fe0): the chord in SINE.DAT's
 * units, rounded down */
static int distance(int lon1, int lat1, int lon2, int lat2)
{
    int p[2][3];
    const int lon[2] = {lon1, lon2}, lat[2] = {lat1, lat2};
    for (int i = 0; i < 2; ++i) { /* 0x43060 */
        int a, c;
        if (lat[i] >= 0) {
            a = gs_cos[lat[i]];
            c = gs_sin[lat[i]];
        } else {
            a = gs_sin[720 + lat[i]];
            c = -gs_sin[-lat[i]];
        }
        p[i][0] = (int16_t)(a * gs_sin[lon[i]] >> 10);
        p[i][1] = c;
        p[i][2] = (int16_t)(a * gs_cos[lon[i]] >> 10);
    }
    const int dx = p[0][0] - p[1][0], dy = p[0][1] - p[1][1], dz = p[0][2] - p[1][2];
    return gs_isqrt((uint32_t)(dx * dx + dy * dy + dz * dz));
}

static uint8_t *alien(int i) { return gs_state[GS_F_ASTORE].data + i * 12; }

typedef struct {
    int idx, dest;
} transfer_ctx;

/* the bases to send to (0x1fae0) */
static void dest_header(const gs_list *l)
{
    char s[24];
    const char *t = gs_str(&gs_text, 149);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(l->color), t);
    const int x = text_at(&gs_small, l->x + 10, l->y + 24, l->color, gs_str(&gs_text, 150));
    snprintf(s, sizeof(s), "$%ld", (long)get32(gs_state[GS_F_LIGLOB].data));
    text_at(&gs_small, x, l->y + 24, 0xd1, s);
    gs_draw_text(&gs_big, l->x + 8, l->y + 34, ink(l->color), gs_str(&gs_text, 68));
    gs_draw_text(&gs_big, l->x + l->w / 2, l->y + 34, ink(l->color), gs_str(&gs_text, 69));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 71), l->color);
}

static void dest_row(const gs_list *l, int item, int y)
{
    char s[20];
    const uint8_t *e = loc(item);
    snprintf(s, sizeof(s), "%.16s", (const char *)base(e[1]));
    gs_draw_text(&gs_small, l->x + 10, y, ink(0xf2), s);
    uint8_t id[2] = {0, 0};
    gs_org_read(0x66208 + gs_ufo_zone(get16(e + 2), get16(e + 4)) * 2, id, 2);
    gs_draw_text(&gs_small, l->x + l->w / 2, y, ink(l->color), gs_str(&gs_text, get16(id) - 1));
}

static void transfer_header(const gs_list *l)
{
    const char *t = gs_str(&gs_text, 147);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(l->color), t);
    gs_draw_text(&gs_small, l->x + 10, l->y + 22, ink(l->color), gs_str(&gs_text, 97));
    gs_draw_text(&gs_small, l->x + l->w / 2 - 10, l->y + 22, ink(l->color), gs_str(&gs_text, 127));
    text_lines(200, l->y + 22, l->color, gs_str(&gs_text, 148));
    text_lines(260, l->y + 22, l->color, gs_str(&gs_text, 853));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 147), 0xf7);
    gs_ui_button(l->button[1].x, l->button[1].y, l->button[1].w, l->button[1].h,
                 gs_str(&gs_text, 71), 0xf7);
}

static const char *entry_name(const uint8_t *e)
{
    if (e[0] == 0) {
        const int n = gs_org_item_name(e[1]);
        return n >= 0 ? gs_str(&gs_text, n) : "";
    }
    if (e[0] == 1)
        return craft_type_name(e[1]);
    uint8_t id[2] = {0, 0};
    gs_org_read(0x661fe + e[0] * 2, id, 2);
    return gs_str(&gs_text, get16(id) - 1);
}

static void transfer_row(const gs_list *l, int item, int y)
{
    char s[48];
    const transfer_ctx *c = l->ctx;
    int have, sent, there = 0;
    if (item < 250) {
        snprintf(s, sizeof(s), "%.25s", (const char *)soldier(item) + 0x10);
        sent = soldier(item)[0x29] != 0;
        have = 1 - sent;
    } else if (item < 300) {
        const uint8_t *e = loc(item - 250);
        const int type = (int8_t)gs_state[GS_F_CRAFT].data[e[1] * CRAFT_SIZE];
        snprintf(s, sizeof(s), "%s-%d", craft_type_name(type), get16(e + 0xa));
        sent = e[0xe] != 0;
        have = 1 - sent;
    } else if (item < 391) {
        const uint8_t *e = purchase_entry(item - 300);
        snprintf(s, sizeof(s), "%s", entry_name(e));
        sent = gs_le16u(e + 0x10);
        have = for_sale(item - 300, c->idx) - sent;
        there = for_sale(item - 300, c->dest);
    } else {
        const uint8_t *a = alien(item - 391);
        snprintf(s, sizeof(s), "%s%s", gs_str(&gs_text, 465 + a[0]), gs_str(&gs_text, 476 + a[1]));
        sent = a[0xb] != 0;
        have = 1 - sent;
    }
    gs_draw_text(&gs_small, 10, y, ink(0xf2), s);
    snprintf(s, sizeof(s), "%d", have);
    gs_draw_text(&gs_small, 172, y, ink(0xf2), s);
    snprintf(s, sizeof(s), "%d", sent);
    gs_draw_text(&gs_small, 230, y, ink(0xf2), s);
    snprintf(s, sizeof(s), "%d", there);
    gs_draw_text(&gs_small, 285, y, ink(0xf2), s);
}

static void send(uint8_t *t, int from, int to, int hours, int kind, int what, int count)
{
    t[0] = (uint8_t)from;
    t[1] = (uint8_t)to;
    t[2] = (uint8_t)hours;
    t[3] = (uint8_t)kind;
    gs_put16(t + 4, (unsigned)what);
    gs_put16(t + 6, (unsigned)count);
}

/* what the transfer costs (0x1ffe0): the distance times 5 per 100 of 5 a
 * soldier (as the original: those with craft -2, none), 25 a craft, 5 a
 * person, 20 an alien corpse... (its class 6), 1 an item */
static int32_t transfer_cost(int idx, int dest_loc, const uint8_t *classes)
{
    int from = 0;
    while (from < LOCS && !(loc(from)[0] == 3 && loc(from)[1] == idx))
        ++from;
    const uint8_t *d = loc(dest_loc), *f = loc(from < LOCS ? from : 0);
    const int units = distance(get16(d + 2), get16(d + 4), get16(f + 2), get16(f + 4)) * 5;
    int32_t sum = 0;
    for (int i = 0; i < 250; ++i)
        if (get16(soldier(i)) != -1 && get16(soldier(i) + 4) == -2)
            sum += 5;
    for (int k = 0; k < LOCS; ++k)
        if (loc(k)[0] && loc(k)[0xe])
            sum += 25;
    for (int i = 0; i < PURCHASES; ++i) {
        const uint8_t *e = purchase_entry(i);
        const int n = gs_le16u(e + 0x10);
        if (!n)
            continue;
        if (e[0])
            sum += n * 5;
        else
            sum += classes[e[1] % 96] == 6 ? n * 20 : n;
    }
    return (int32_t)units * sum / 100;
}

/* the confirmation: true on OK */
static bool transfer_confirm(gs_input *in, int dest, int32_t cost)
{
    char s[64];
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(6); /* the original's 7th */
    gs_ui_window(0, 60, 320, 80, 0xd6 + 2);
    snprintf(s, sizeof(s), "%s%.16s", gs_str(&gs_text, 851), (const char *)base(dest));
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, s) / 2, 75, ink(0xdb), s);
    int x = text_at(&gs_big, 110, 95, 0xdb, gs_str(&gs_text, 151));
    snprintf(s, sizeof(s), "$%ld", (long)cost);
    text_at(&gs_big, x, 95, 0xf2, s);
    gs_ui_button(16, 115, 128, 16, gs_str(&gs_text, 76), 0xf7);
    gs_ui_button(176, 115, 128, 16, gs_str(&gs_text, 49), 0xf7);
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return false;
        if (!(clicked & GS_MOUSE_LEFT) || in->mouse_y < 115 || in->mouse_y >= 131)
            continue;
        if (in->mouse_x >= 16 && in->mouse_x < 144)
            return true;
        if (in->mouse_x >= 176 && in->mouse_x < 304)
            return false;
    }
    return false;
}

/* "Транспортировка" (0x1e820): another base chosen, then soldiers, crafts
 * (their soldiers with them), stores, free scientists and engineers and
 * live aliens marked within the room there; on OK and its cost paid,
 * each on its way for 6 hours and a 200th of the distance */
static void transfer(gs_input *in, int idx, int base_loc)
{
    static transfer_ctx c;
    uint8_t sizes[96], classes[96];
    if (!gs_org_read(0x65300, sizes, sizeof(sizes)))
        memset(sizes, 0, sizeof(sizes));
    if (!gs_org_read(0x652a0, classes, sizeof(classes)))
        memset(classes, 0, sizeof(classes));
    c.idx = idx;
    for (int i = 0; i < PURCHASES; ++i)
        gs_put16(purchase_entry(i) + 0x10, 0);
    int first = 0;
    while (plat_running()) {
        /* the base to send to */
        int16_t bases[LOCS];
        int nb = 0, dfirst = 0;
        for (int k = 0; k < LOCS; ++k)
            if (loc(k)[0] == 3 && loc(k)[1] != idx)
                bases[nb++] = (int16_t)k;
        gs_ui_back("GEOGRAPH/BACK13.SCR");
        gs_ui_palette(4); /* the original's 5th */
        const gs_list dl = {.x = 20, .y = 30, .w = 280, .h = 140, .color = 0xd6, .row_h = 8,
                            .top = 42, .bottom = 116, .count = nb, .items = bases,
                            .header = dest_header, .row = dest_row, .buttons = 1,
                            .button = {{28, 146, 264, 16}}};
        const gs_list_pick d = gs_ui_list(in, &dl, &dfirst);
        if (d.button || d.item < 0)
            break;
        const int dest_loc = d.item;
        c.dest = loc(dest_loc)[1];
        capacity dc;
        capacities(c.dest, dest_loc, sizes, &dc);
        int hangars = dc.hangars - (dc.crafts + dc.coming + dc.making);
        int quarters = dc.quarters - dc.people;
        int stores = (int16_t)dc.stores - (int16_t)dc.stored;
        const bool containment = count_built(base(c.dest), 8) > 0;
        bool done = false;
        while (!done && plat_running()) {
            int16_t items[250];
            int n = 0;
            for (int i = 0; i < 250 && n < 250; ++i) {
                const uint8_t *so = soldier(i);
                if (get16(so) != -1 && get16(so + 4) == -1 && so[0x29] != 1 &&
                    get16(so + 2) == base_loc)
                    items[n++] = (int16_t)i;
            }
            for (int k = 0; k < LOCS && n < 250; ++k) {
                const uint8_t *cr = gs_state[GS_F_CRAFT].data + loc(k)[1] * CRAFT_SIZE;
                if (loc(k)[0] == 2 && loc(k)[0xe] != 1 && get16(cr + 0x1a) == base_loc &&
                    (cr[0x64] & 1))
                    items[n++] = (int16_t)(250 + k);
            }
            for (int i = 0; i < PURCHASES && n < 250; ++i)
                if (for_sale(i, idx))
                    items[n++] = (int16_t)(300 + i);
            for (int i = 0; i < 50 && n < 250; ++i)
                if (alien(i)[0] && alien(i)[2] == base_loc)
                    items[n++] = (int16_t)(391 + i);
            gs_ui_back("GEOGRAPH/BACK13.SCR");
            gs_ui_palette(0); /* the original's 1st */
            const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                               .top = 32, .bottom = 176, .count = n, .items = items,
                               .header = transfer_header, .row = transfer_row, .buttons = 2,
                               .button = {{8, 176, 148, 16}, {164, 176, 148, 16}}, .icons = 2,
                               .icon_x = {200, 212}, .icon_type = {2, 3}, .ctx = &c};
            const gs_list_pick p = gs_ui_list(in, &l, &first);
            if (p.button == 2) {
                done = true;
                break;
            }
            if (p.button == 1) {
                const int32_t cost = transfer_cost(idx, dest_loc, classes);
                if (!transfer_confirm(in, c.dest, cost))
                    continue;
                uint8_t *lg = gs_state[GS_F_LIGLOB].data;
                if (cost > get32(lg)) {
                    message(in, 6, 0xf2);
                    continue;
                }
                gs_put32(lg, (uint32_t)(get32(lg) - cost));
                const uint8_t *f = loc(base_loc), *t = loc(dest_loc);
                const int hours =
                    (int16_t)distance(get16(t + 2), get16(t + 4), get16(f + 2), get16(f + 4)) * 5 /
                        1000 + 6;
                for (int i = 0; i < 250; ++i) {
                    uint8_t *so = soldier(i);
                    if (get16(so) == -1 || so[0x29] != 2)
                        continue;
                    so[0x29] = 1;
                    uint8_t *tr = free_transfer();
                    if (!tr) {
                        so[0x29] = 0;
                        continue;
                    }
                    send(tr, base_loc, dest_loc, hours, 2, i, 1);
                    so[0x40] = 0;
                    gs_put16(so + 2, 0xffff);
                }
                for (int k = 0; k < LOCS; ++k) {
                    uint8_t *e = loc(k);
                    if (e[0xe] != 2 || !e[0])
                        continue;
                    e[0xe] = 1;
                    uint8_t *tr = free_transfer();
                    if (!tr) {
                        e[0xe] = 0;
                        continue;
                    }
                    send(tr, base_loc, dest_loc, hours, 1, k, 1);
                    gs_put16(gs_state[GS_F_CRAFT].data + e[1] * CRAFT_SIZE + 0x1a, 0xffff);
                    for (int i = 0; i < 250; ++i) { /* its soldiers with it */
                        uint8_t *so = soldier(i);
                        if (get16(so) == -1 || get16(so + 4) != k)
                            continue;
                        so[0x29] = 1;
                        uint8_t *ts = free_transfer();
                        if (!ts) {
                            so[0x29] = 0;
                            gs_put16(so + 4, 0xffff);
                            continue;
                        }
                        send(ts, base_loc, dest_loc, hours, 2, i, 1);
                        so[0x40] = 0;
                        gs_put16(so + 2, 0xffff);
                    }
                }
                for (int i = 0; i < PURCHASES; ++i) {
                    const uint8_t *e = purchase_entry(i);
                    const int count = gs_le16u(e + 0x10);
                    uint8_t *tr = count ? free_transfer() : NULL;
                    if (!tr)
                        continue;
                    send(tr, base_loc, dest_loc, hours, e[0], e[1], count);
                    uint8_t *b = base(idx); /* 0x1ff40 */
                    if (e[0] == 0)
                        gs_put16(b + 0x60 + e[1] * 2, (unsigned)(get16(b + 0x60 + e[1] * 2) - count));
                    if (e[0] == 3)
                        b[0x5f] = (uint8_t)(b[0x5f] - count);
                    if (e[0] == 4)
                        b[0x5e] = (uint8_t)(b[0x5e] - count);
                }
                for (int i = 0; i < 50; ++i) {
                    uint8_t *a = alien(i);
                    if (a[0xb] != 2 || !a[0])
                        continue;
                    a[0xb] = 1;
                    uint8_t *tr = free_transfer();
                    if (!tr) {
                        a[0xb] = 0;
                        continue;
                    }
                    send(tr, base_loc, dest_loc, hours, 5, i, 1);
                    a[2] = 0xff;
                }
                for (int i = 0; i < PURCHASES; ++i)
                    gs_put16(purchase_entry(i) + 0x10, 0);
                continue;
            }
            if (!p.icon || p.item < 0)
                continue;
            const int item = p.item;
            if (p.icon == 1) {
                if (item < 250) {
                    if (quarters) {
                        soldier(item)[0x29] = 2;
                        --quarters;
                    } else {
                        message(in, 4, 0xf2);
                    }
                } else if (item < 300) {
                    int aboard = 0;
                    for (int i = 0; i < 250; ++i) /* 0x21170 */
                        aboard += get16(soldier(i)) != -1 && get16(soldier(i) + 4) == item - 250;
                    if (!hangars) {
                        message(in, 2, 0xf2);
                    } else if (aboard > quarters) {
                        message(in, 15, 0xf2);
                    } else {
                        loc(item - 250)[0xe] = 2;
                        --hangars;
                        quarters -= aboard;
                    }
                } else if (item < 391) {
                    uint8_t *e = purchase_entry(item - 300);
                    const int count = gs_le16u(e + 0x10);
                    if (count >= for_sale(item - 300, idx))
                        continue;
                    if (item - 300 == 1 || item - 300 == 2) {
                        if (quarters) {
                            gs_put16(e + 0x10, (unsigned)count + 1);
                            --quarters;
                        } else {
                            message(in, 4, 0xf2);
                        }
                    } else if (sizes[e[1] % 96] <= stores) {
                        gs_put16(e + 0x10, (unsigned)count + 1);
                        stores -= sizes[e[1] % 96];
                    } else {
                        message(in, 9, 0xf2);
                    }
                } else if (containment) {
                    alien(item - 391)[0xb] = 2;
                } else {
                    message(in, 14, 0xf2);
                }
            } else {
                if (item < 250) {
                    soldier(item)[0x29] = 0;
                    ++quarters; /* as the original, marked or not */
                } else if (item < 300) {
                    int aboard = 0;
                    for (int i = 0; i < 250; ++i)
                        aboard += get16(soldier(i)) != -1 && get16(soldier(i) + 4) == item - 250;
                    loc(item - 250)[0xe] = 0;
                    ++hangars;
                    quarters += aboard;
                } else if (item < 391) {
                    uint8_t *e = purchase_entry(item - 300);
                    const int count = gs_le16u(e + 0x10);
                    if (!count)
                        continue;
                    if (item - 300 == 1 || item - 300 == 2)
                        ++quarters;
                    else
                        stores += sizes[e[1] % 96];
                    gs_put16(e + 0x10, (unsigned)count - 1);
                } else {
                    alien(item - 391)[0xb] = 0;
                }
            }
        }
        break;
    }
    /* what was not sent no longer marked */
    for (int i = 0; i < 250; ++i)
        if (soldier(i)[0x29] == 2)
            soldier(i)[0x29] = 0;
    for (int k = 0; k < LOCS; ++k)
        if (loc(k)[0xe] == 2)
            loc(k)[0xe] = 0;
    for (int i = 0; i < 50; ++i)
        if (alien(i)[0xb] == 2)
            alien(i)[0xb] = 0;
}

/* --------------------------------------------------------------- build */

static uint8_t *facil(int t) { return gs_state[GS_F_FACIL].data + t * FACIL_SIZE; }

typedef struct {
    int idx, base_loc;
} build_ctx;

/* the name of the facility under the pointer at the top left (0x18460) */
static void hover_name(int idx, const gs_input *in)
{
    for (int y = 0; y < 8; ++y)
        memset(gs_fb + y * GS_W, 0, 120);
    if (in->mouse_x >= 192 || in->mouse_y <= 8)
        return;
    int t = cell(base(idx), (in->mouse_y - 8) / 32, in->mouse_x / 32);
    if (t == -1)
        return;
    if (t > 16)
        t = 16;
    gs_draw_text(&gs_small, 0, 0, ink(0xd6), gs_str(&gs_text, get16(facil(t)) - 1));
}

static gs_input *build_input;

static void build_header(const gs_list *l)
{
    const build_ctx *c = l->ctx;
    const char *t = gs_str(&gs_text, 77);
    gs_draw_text(&gs_big, 256 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(0xd1), t);
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), l->color);
    squares(c->idx, c->base_loc);
    hover_name(c->idx, build_input);
}

static void build_row(const gs_list *l, int item, int y)
{
    gs_draw_text(&gs_small, l->x + 10, y, ink(l->color), gs_str(&gs_text, get16(facil(item)) - 1));
}

/* a facility's square(s) free and next to a built one (0x18460) */
static bool place(int idx, int t, int r, int c)
{
    uint8_t *b = base(idx);
    const int d = facil(t)[4];
    bool ok = false;
#define BUILT(rr, cc) (cell(b, rr, cc) != -1 && !days(b, rr, cc))
    if (t == 16) { /* a hangar: 2x2 */
        if (r >= 5 || c >= 5 || cell(b, r, c) != -1 || cell(b, r, c + 1) != -1 ||
            cell(b, r + 1, c) != -1 || cell(b, r + 1, c + 1) != -1)
            return false;
        ok = (r > 0 && BUILT(r - 1, c)) || (r < 4 && BUILT(r + 2, c)) ||
             (c > 0 && BUILT(r, c - 1)) || (c < 4 && BUILT(r, c + 2)) ||
             (r > 0 && BUILT(r - 1, c + 1)) || (r < 4 && BUILT(r + 2, c + 1)) ||
             (c > 0 && BUILT(r + 1, c - 1)) || (c < 4 && BUILT(r + 1, c + 2));
        if (!ok)
            return false;
        for (int i = 0; i < 4; ++i) {
            b[0x16 + (r + i / 2) * 6 + c + i % 2] = (uint8_t)(16 + i);
            b[0x3a + (r + i / 2) * 6 + c + i % 2] = (uint8_t)d;
        }
        return true;
    }
    if (cell(b, r, c) != -1)
        return false;
    ok = (r > 0 && BUILT(r - 1, c)) || (r < 5 && BUILT(r + 1, c)) || (c > 0 && BUILT(r, c - 1)) ||
         (c < 5 && BUILT(r, c + 1));
#undef BUILT
    if (!ok)
        return false;
    b[0x16 + r * 6 + c] = (uint8_t)t;
    b[0x3a + r * 6 + c] = (uint8_t)d;
    return true;
}

/* where to build it: true when a click was taken (placed or not) */
static void placing(gs_input *in, int idx, int base_loc, int t, int month)
{
    const uint8_t *f = facil(t);
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(6); /* the original's 7th */
    gs_ui_window(192, 40, 128, 160, 0xdb + 2);
    gs_draw_text(&gs_small, 202, 50, ink(0xdb), gs_str(&gs_text, get16(f) - 1));
    gs_draw_text(&gs_small, 202, 62, ink(0xdb), gs_str(&gs_text, 72));
    char s[24];
    snprintf(s, sizeof(s), "$%ld", (long)get16(f + 2) * 1000);
    gs_draw_text(&gs_big, 202, 70, ink(0xd1), s);
    gs_draw_text(&gs_small, 202, 90, ink(0xdb), gs_str(&gs_text, 73));
    number(&gs_big, 202, 98, 0xd1, f[4]);
    snprintf(s, sizeof(s), "%d", f[4]);
    gs_draw_text(&gs_big, 202 + gs_text_width(&gs_big, s), 98, ink(0xd1), gs_str(&gs_text, 74));
    gs_draw_text(&gs_small, 202, 118, ink(0xdb), gs_str(&gs_text, 75));
    snprintf(s, sizeof(s), "$%ld", (long)f[5] * 1000);
    gs_draw_text(&gs_big, 202, 126, ink(0xd1), s);
    gs_ui_button(200, 176, 112, 16, gs_str(&gs_text, 71), 0xdb);
    unsigned prev = ~0u;
    bool blink = false;
    uint32_t blink_ms = plat_ms();
    while (plat_running()) {
        plat_poll(in);
        squares(idx, base_loc);
        hover_name(idx, in);
        const int mx = in->mouse_x, my = in->mouse_y;
        if (plat_ms() - blink_ms >= 28) { /* every other retrace */
            blink = !blink;
            blink_ms = plat_ms();
        }
        if (mx < 192 && my > 8 && blink) {
            const int size = t == 16 ? 64 : 32;
            const int c = mx / 32, r = (my - 8) / 32;
            if (t != 16 || (r < 5 && c < 5))
                for (int i = 0; i < size; ++i) {
                    put_px(c * 32 + i, 8 + r * 32, 0x10);
                    put_px(c * 32 + i, 8 + r * 32 + size - 1, 0x10);
                    put_px(c * 32, 8 + r * 32 + i, 0x10);
                    put_px(c * 32 + size - 1, 8 + r * 32 + i, 0x10);
                }
        }
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        if (mx >= 200 && mx < 312 && my >= 176 && my < 192)
            return;
        if (mx >= 192 || my < 8)
            continue;
        uint8_t *lg = gs_state[GS_F_LIGLOB].data;
        const int32_t cost = get16(f + 2) * 1000;
        if (cost > gs_le32(lg)) {
            message(in, 6, 0xf2);
            return;
        }
        if (!place(idx, t, (my - 8) / 32, mx / 32)) {
            message(in, 3, 0xf2);
            return;
        }
        /* as the original: the month's expenditure by the thousands' number */
        gs_put32(lg, (uint32_t)(gs_le32(lg) - cost));
        gs_put32(lg + 4 + month * 4, (uint32_t)(gs_le32(lg + 4 + month * 4) + get16(f + 2)));
        return;
    }
}

/* "Строить модуль" (0x18460): the facilities available, then where */
static void build(gs_input *in, int idx, int base_loc, int month)
{
    static build_ctx c;
    c.idx = idx;
    c.base_loc = base_loc;
    build_input = in;
    int first = 0;
    bool again = false; /* opened in steps the first time only (0x18ef9) */
    while (plat_running()) {
        int16_t items[17];
        int n = 0;
        for (int t = 1; t < 17; ++t)
            if (facil(t)[0x0c] & 4)
                items[n++] = (int16_t)t;
        gs_ui_back("GEOGRAPH/BACK05.SCR");
        gs_ui_palette(6); /* the original's 7th */
        const gs_list l = {.x = 192, .y = 40, .w = 128, .h = 160, .color = 0xd6, .row_h = 8,
                           .top = 16, .bottom = 136, .count = n, .items = items,
                           .header = build_header, .row = build_row, .buttons = 1,
                           .button = {{200, 176, 112, 16}}, .ctx = &c,
                           .open_steps = again ? 0 : 15, .open_x = 192, .open_y = 104,
                           .open_w = 128, .open_h = 16};
        again = true;
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button || p.item < 0)
            break;
        placing(in, idx, base_loc, p.item, month);
        draw(idx, base_loc, in);
    }
    memset(gs_fb, 0, GS_W * GS_H); /* 0x1264c */
}

/* ------------------------------------------------------------ dismantle */

/* the squares reached from the lift (0x20e30): through built facilities;
 * a hangar under construction reaches its own quarters only */
static void reach(const uint8_t *b, bool r[6][6])
{
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j)
            r[i][j] = cell(b, i, j) == 0;
    for (int pass = 0; pass < 36; ++pass)
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) {
                if (!r[i][j])
                    continue;
                if (!days(b, i, j)) {
                    if (i + 1 < 6 && cell(b, i + 1, j) != -1)
                        r[i + 1][j] = true;
                    if (i > 0 && cell(b, i - 1, j) != -1)
                        r[i - 1][j] = true;
                    if (j + 1 < 6 && cell(b, i, j + 1) != -1)
                        r[i][j + 1] = true;
                    if (j > 0 && cell(b, i, j - 1) != -1)
                        r[i][j - 1] = true;
                    continue;
                }
                const int t = cell(b, i, j);
                if (t < 16)
                    continue;
                const int r0 = i - (t >= 18), c0 = j - (t == 17 || t == 19);
                for (int k = 0; k < 4; ++k)
                    if (r0 + k / 2 >= 0 && r0 + k / 2 < 6 && c0 + k % 2 >= 0 && c0 + k % 2 < 6)
                        r[r0 + k / 2][c0 + k % 2] = true;
            }
}

/* "Демонтировать" a facility clicked (0x206c0): not when what it holds
 * would have no room left (the original's message 12) or when the others
 * would be cut off from the lift (13); the lift only alone, the base gone
 * with it. True when the base is gone */
static bool dismantle(gs_input *in, int idx, int base_loc, int r, int c)
{
    uint8_t *b = base(idx);
    const int t = cell(b, r, c);
    if (t == -1)
        return false;
    uint8_t sizes[96] = {0};
    capacity cp;
    capacities(idx, base_loc, sizes, &cp);
    bool blocked = false, full = false;
    if (t == 0) {
        for (int i = 0; i < 36; ++i)
            if ((int8_t)b[0x16 + i] > 0)
                blocked = full = true;
    } else if (!days(b, r, c)) {
        if (t == 1 && cp.quarters - cp.people < 50)
            full = true;
        if (t == 2 && cp.labs - cp.sci_busy < 50)
            full = true;
        if (t == 3 && cp.works - cp.work_used < 50)
            full = true;
        if (t == 7) {
            if (!gs_org_read(0x65300, sizes, sizeof(sizes)))
                memset(sizes, 0, sizeof(sizes));
            capacities(idx, base_loc, sizes, &cp);
            if ((int16_t)cp.stores - (int16_t)cp.stored < 500)
                full = true;
        }
        if (t == 8)
            for (int i = 0; i < 50; ++i) {
                const uint8_t *a = gs_state[GS_F_ASTORE].data + i * 12;
                if (a[0] && a[2] == base_loc)
                    full = true;
            }
        if (t == 14)
            for (int i = 0; i < 250; ++i) {
                const uint8_t *so = gs_state[GS_F_SOLDIER].data + i * 68;
                if (get16(so) != -1 && get16(so + 2) == base_loc && so[0x40])
                    full = true;
            }
        if (t >= 16 && cp.hangars - (cp.crafts + cp.coming + cp.making) == 0)
            full = true;
        blocked = full;
    }
    /* the others still reached without it */
    int cells[4][2] = {{r, c}, {r, c}, {r, c}, {r, c}};
    int n = 1;
    if (t >= 16) {
        const int dc = (t == 16 || t == 18) ? 1 : -1, dr = t < 18 ? 1 : -1;
        cells[1][1] = c + dc;
        cells[2][0] = r + dr;
        cells[3][0] = r + dr;
        cells[3][1] = c + dc;
        n = 4;
    }
    int8_t saved[4];
    for (int i = 0; i < n; ++i) {
        saved[i] = (int8_t)b[0x16 + cells[i][0] * 6 + cells[i][1]];
        b[0x16 + cells[i][0] * 6 + cells[i][1]] = 0xff;
    }
    bool rr[6][6];
    reach(b, rr);
    for (int i = 0; i < 6 && !blocked; ++i)
        for (int j = 0; j < 6; ++j)
            if (cell(b, i, j) != -1 && !rr[i][j])
                blocked = true;
    for (int i = n - 1; i >= 0; --i)
        b[0x16 + cells[i][0] * 6 + cells[i][1]] = (uint8_t)saved[i];
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(6); /* the original's 7th */
    if (blocked) {
        message(in, full ? 12 : 13, 0xf2);
        return false;
    }
    gs_ui_window(20, 60, 152, 80, 0xf2 + 2);
    const char *q = gs_str(&gs_text, 848);
    gs_draw_text(&gs_small, 96 - gs_text_width(&gs_small, q) / 2, 75, ink(0xdb), q);
    const char *name = gs_str(&gs_text, get16(facil(t >= 16 ? 16 : t)) - 1);
    gs_draw_text(&gs_small, 96 - gs_text_width(&gs_small, name) / 2, 85, ink(0xdb), name);
    gs_ui_button(36, 115, 44, 16, gs_str(&gs_text, 76), 0xf7);
    gs_ui_button(112, 115, 44, 16, gs_str(&gs_text, 49), 0xf7);
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return false;
        if (!(clicked & GS_MOUSE_LEFT) || in->mouse_y < 115 || in->mouse_y >= 131)
            continue;
        if (in->mouse_x >= 112 && in->mouse_x < 156)
            return false;
        if (in->mouse_x < 36 || in->mouse_x >= 80)
            continue;
        for (int i = 0; i < n; ++i)
            b[0x16 + cells[i][0] * 6 + cells[i][1]] = 0xff;
        if (t != 0)
            return false;
        b[0] = 0; /* the lift: the base gone */
        b[0x120] |= 1;
        loc(base_loc)[0] = 0;
        return true;
    }
    return false;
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
        capacity c;
        capacities(idx, base_loc, sizes, &c);
        const int sci_busy = c.sci_busy, eng_busy = c.eng_busy, work_used = c.work_used;
        const int labs = c.labs, works = c.works, hangars = c.hangars, quarters = c.quarters;
        const int crafts = c.crafts, coming = c.coming, making = c.making;
        const int soldiers = c.soldiers, free_soldiers = c.free_soldiers, sci = c.sci, eng = c.eng;
        const int people = c.people, stored = c.stored;
        const int hangars_used = crafts + coming + making;
        const int store_room = (int16_t)c.stores / 10;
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
            } else if (y >= 180 && y < 194 && x >= 46 && x < 126) {
                transfers(in, base_loc);
                next = idx;
            } else if (y >= 180 && y < 194 && x >= 132 && x < 212) {
                stores(in, idx);
                next = idx;
            } else if (y >= 180 && y < 194 && x >= 218 && x < 310) {
                monthly_costs(in, idx, base_loc, month);
                next = idx;
            } else if (x < 172 && y < 32) {
                rename_base(in, idx);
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
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        if (in->mouse_x < 192 && in->mouse_y >= 8) { /* a facility (0x17c41) */
            if (dismantle(in, idx, base_loc, (in->mouse_y - 8) / 32, in->mouse_x / 32))
                return -1;
            return idx;
        }
        if (in->mouse_x < 192)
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
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 0) {
            /* a new base (0x17810): the money and a free one, then the globe */
            if (gs_le32(gs_state[GS_F_LIGLOB].data) < 25000)
                continue;
            for (int i = 0; i < BASES; ++i)
                if (base(i)[0x120] & 1)
                    return -2;
            continue;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 1)
            return information(in, idx, month);
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 2) {
            gs_soldiers(in, idx, base_loc);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 3) {
            gs_crafts(in, idx, base_loc);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 4) {
            build(in, idx, base_loc, month);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 5) {
            gs_research(in, idx);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 6) {
            gs_manufacture(in, idx);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 7) {
            transfer(in, idx, base_loc);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 8) {
            purchase(in, idx, base_loc, month);
            return idx;
        }
        if (y >= 58 && (y - 58) % 13 < 12 && (y - 58) / 13 == 9) {
            sales(in, idx, base_loc);
            return idx;
        }
    }
    return -1;
}

static bool bases_from(gs_input *in, int month)
{
    bool new_base = false;
    for (int next = current; next >= 0;) {
        current = next;
        /* PALETTES.DAT's 2nd (0x44bf0(2)), again after each screen (0x175c0) */
        gs_load_palette(1, gs_palette);
        plat_set_palette(gs_palette, 0, 256);
        next = show(in, current, month);
        new_base = next == -2;
    }
    gs_load_palette(0, gs_palette);
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
    return new_base;
}

bool gs_bases(gs_input *in, int month)
{
    if (!gs_state_loaded() || !load())
        return false;
    if (current < 0 || current >= BASES || (base(current)[0x120] & 1)) {
        current = 0;
        while (current < BASES && (base(current)[0x120] & 1))
            ++current;
        if (current == BASES)
            return false;
    }
    return bases_from(in, month);
}

/* a new base's place clicked on the globe (0x1e0b0): its cost by the zone,
 * OK paid, the base made empty, its name typed, its lift placed; then the
 * bases' screen for it. False when not taken there (the place still to
 * choose) */
bool gs_base_new(gs_input *in, int lon, int lat, int month)
{
    if (!gs_state_loaded() || !load() || !gs_globe_on_land(lon, lat))
        return false;
    const int zone = gs_ufo_zone(lon, lat);
    uint8_t c4[4] = {0};
    gs_org_read(0x66718 + zone * 4, c4, 4);
    const int32_t cost = gs_le32(c4);
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0); /* the original's 1st */
    gs_ui_window(16, 64, 224, 72, 0xf0 + 2);
    char s[24];
    int x = 68 + gs_text_width(&gs_small, gs_str(&gs_text, 143));
    gs_draw_text(&gs_small, 68, 80, ink(0xf0), gs_str(&gs_text, 143));
    snprintf(s, sizeof(s), "%ld", (long)cost);
    gs_draw_text(&gs_small, x, 80, ink(0x8b), s);
    x = 68 + gs_text_width(&gs_small, gs_str(&gs_text, 144));
    gs_draw_text(&gs_small, 68, 90, ink(0xf0), gs_str(&gs_text, 144));
    uint8_t id[2] = {0, 0};
    gs_org_read(0x66208 + zone * 2, id, 2);
    gs_draw_text(&gs_small, x, 90, ink(0x8b), gs_str(&gs_text, get16(id) - 1));
    gs_ui_button(68, 104, 50, 12, gs_str(&gs_text, 76), 0xf0);
    gs_ui_button(138, 104, 50, 12, gs_str(&gs_text, 49), 0xf0);
    unsigned prev = ~0u;
    for (;;) {
        if (!plat_running())
            return false;
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        bool esc = false;
        for (int i = 0; i < in->pressed_count; ++i)
            esc |= in->pressed[i] == GS_KEY_ESC;
        if (esc)
            return false;
        if (!(clicked & GS_MOUSE_LEFT) || in->mouse_y < 104 || in->mouse_y >= 116)
            continue;
        if (in->mouse_x >= 138 && in->mouse_x < 188)
            return false;
        if (in->mouse_x >= 68 && in->mouse_x < 118)
            break;
    }
    uint8_t *lg = gs_state[GS_F_LIGLOB].data;
    if (gs_le32(lg) < cost) {
        message(in, 6, 0x8b);
        return false;
    }
    int idx = -1, l = -1;
    for (int i = 0; i < BASES && idx < 0; ++i)
        if (base(i)[0x120] & 1)
            idx = i;
    for (int k = 0; k < LOCS && l < 0; ++k) /* 0x16330 */
        if (!loc(k)[0])
            l = k;
    if (idx < 0 || l < 0)
        return false;
    uint8_t *e = loc(l), *b = base(idx);
    e[0] = 3;
    e[1] = (uint8_t)idx;
    gs_put16(e + 2, (unsigned)lon);
    gs_put16(e + 4, (unsigned)lat);
    e[0x10] &= 0xfc;
    gs_put16(b + 0x10, 0);
    gs_put16(b + 0x12, 0);
    gs_put16(b + 0x14, 0);
    b[0x5e] = b[0x5f] = 0;
    b[0x120] &= 0xfe;
    memset(b + 0x16, 0xff, 36);
    memset(b + 0x3a, 0xff, 36);
    memset(b + 0x60, 0, 96 * 2);
    memset(gs_state[GS_F_PROJECT].data + idx * 288, 0, 288);
    memset(gs_state[GS_F_BPROD].data + idx * 350, 0, 350);
    gs_put32(lg, (uint32_t)(gs_le32(lg) - cost));
    gs_put32(lg + 4 + month * 4, (uint32_t)(gs_le32(lg + 4 + month * 4) + cost));
    /* its name */
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
    gs_ui_window_open(96, 90, 32, 20, 32, 60, 192, 80, 20, 0x86 + 2); /* 0x1e69a */
    const char *q = gs_str(&gs_text, 145);
    gs_draw_text(&gs_big, 128 - gs_text_width(&gs_big, q) / 2, 76, ink(0x86), q);
    b[0] = 0;
    gs_ui_edit(in, (char *)b, 15, 54, 108, true, 0x86);
    /* its lift */
    gs_load_palette(1, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
    prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        squares(idx, l);
        for (int y = 0; y < 8; ++y)
            memset(gs_fb + y * GS_W, 0, 192);
        gs_draw_text(&gs_small, 10, 0, ink(0xdb), gs_str(&gs_text, 146));
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        if ((clicked & GS_MOUSE_LEFT) && in->mouse_y > 8 && in->mouse_x < 192) {
            const int r = (in->mouse_y - 8) / 32, c = in->mouse_x / 32;
            b[0x16 + r * 6 + c] = 0;
            b[0x3a + r * 6 + c] = 0;
            break;
        }
    }
    current = idx;
    bases_from(in, month);
    return true;
}
