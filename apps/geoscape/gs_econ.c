/*
 * Every hour, after the sites' countdown (the original GEOSCAPE.EXE's
 * 0x29bb0, from 0x29c7f): the transfers and purchases, then the bases'
 * manufacture.
 *
 * Transfers (TRANSFER.DAT, 8 bytes: from, to (LOC entries; from 0xfd..0xff
 * a purchase), hours, kind, what, count): the ones due this hour are listed
 * first ("Прибытие": the item, craft, soldier, scientists or engineers, the
 * count, the base; OK / OK - 5 сек); then each one's hours counted down
 * and at 0 it arrives: items into the stores, a craft moved to its new
 * base or a new one made there (as many as bought), a soldier, scientists,
 * engineers, an alien into containment.
 *
 * Manufacture (BPROD.DAT): each item's hours left less its engineers; at 0
 * a unit is made (into the stores, or a craft at the base) and the next
 * one started with its hours from PRODUCT.DAT, its materials taken from the
 * stores and its cost from the funds (LIGLOB.DAT, this month's spending);
 * without them, or with all made, the manufacture ends, and the player is
 * told ("Не хватает специальных материалов / денег для производства",
 * "Завершено производство:").
 *
 * IGLOB.DAT's counts are made again when the state is written (gs_save.c).
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, SOLDIER_SIZE = 68, BASE_SIZE = 292,
    BPROD_SIZE = 350, TRANSFER_SIZE = 8, ASTORE_SIZE = 12, PRODUCT_SIZE = 18,
    TYPE_SIZE = 28,
    LOCS = 50, CRAFTS = 50, BASES = 8, TRANSFERS = 100, PRODUCTS = 35,
    LOC_CRAFT = 2, LOC_XBASE = 3,
};

enum {
    STR_NO_MATERIALS = 174, STR_NO_MONEY = 175, STR_MADE = 176, STR_AT = 178,
    STR_OK = 76, STR_OK_5 = 180, STR_ARRIVALS = 856, STR_ITEM = 97, STR_COUNT = 127,
    STR_DESTINATION = 396, STR_SCIENTISTS = 131, STR_ENGINEERS = 130,
};

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static int32_t get32(const uint8_t *p) { return (int32_t)gs_le32(p); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static uint8_t *transfer(int i) { return gs_state[GS_F_TRANSFER].data + i * TRANSFER_SIZE; }
static const uint8_t *product(int i) { return gs_state[GS_F_PRODUCT].data + i * PRODUCT_SIZE; }

/* the transfers listed this hour, as they were */
/* the transfers arrived this hour, as the original lists them from
 * TRANSFER.DAT (all 100 may) */
static uint8_t arrivals[TRANSFERS][TRANSFER_SIZE];
static uint8_t arrival_type[TRANSFERS]; /* a moved craft's type */
static int16_t arrival_id[TRANSFERS];   /* its number */
static int n_arrivals;

/* a new craft at the base (0x2a320) */
static void new_craft(int type, int base_loc)
{
    int l = 0, c = 0;
    while (l < LOCS && loc(l)[0])
        ++l;
    while (c < CRAFTS && craft(c)[0] != 0xff)
        ++c;
    if (l == LOCS || c == CRAFTS || type < 0 || type > 4)
        return;
    uint8_t *e = loc(l), *b = loc(base_loc), *p = craft(c);
    e[0] = LOC_CRAFT;
    e[1] = (uint8_t)c;
    memcpy(e + 2, b + 2, 4);
    gs_put16(e + 6, 0);
    gs_put16(e + 8, 0);
    e[0x10] &= 0xf8;
    uint8_t *next = gs_state[GS_F_UIGLOB].data + (6 + type) * 2;
    gs_put16(e + 0x0a, (unsigned)get16(next));
    gs_put16(next, (unsigned)(get16(next) + 1));
    e[0x0e] = 0;
    p[1] = 0xff;
    gs_put16(p + 2, 0);
    p[5] = 0xff;
    gs_put16(p + 6, 0);
    gs_put16(p + 8, 0xffff);
    gs_put16(p + 0x0a, 0);
    gs_put16(p + 0x0c, 0);
    gs_put16(p + 0x0e, 0);
    gs_put16(p + 0x12, 0xffff);
    gs_put16(p + 0x18, 0);
    p[4] = 0;
    gs_put16(p + 0x2a, 3);
    p[0] = (uint8_t)type;
    gs_put16(p + 0x1a, (unsigned)base_loc);
    p[0x64] = (uint8_t)((p[0x64] | 1) & 0xa1);
    memset(p + 0x2c, 0, 0x37);
}

static void arrive(const uint8_t *t)
{
    const int to = t[1], what = get16(t + 4), count = get16(t + 6);
    uint8_t *b = base(loc(to)[1]);
    switch (t[3]) {
    case 0: /* items */
        gs_put16(b + 0x60 + what * 2, (unsigned)(get16(b + 0x60 + what * 2) + count));
        break;
    case 1: /* a craft moved, or bought */
        if (t[0] < 0xfd) {
            uint8_t *e = loc(what), *p = craft(e[1]);
            memcpy(e + 2, loc(to) + 2, 4);
            e[0x0e] = 0;
            gs_put16(p + 0x1a, (unsigned)to);
            gs_put16(p + 0x18, 0);
            p[0x64] = (uint8_t)((p[0x64] | 1) & 0xfd);
        } else {
            for (int i = 0; i < count; ++i)
                new_craft(what, to);
        }
        break;
    case 2: { /* a soldier */
        uint8_t *s = gs_state[GS_F_SOLDIER].data + what * SOLDIER_SIZE;
        gs_put16(s + 2, (unsigned)to);
        s[0x29] = 0;
        break;
    }
    case 3:
        b[0x5f] = (uint8_t)(b[0x5f] + count);
        break;
    case 4:
        b[0x5e] = (uint8_t)(b[0x5e] + count);
        break;
    case 5: { /* an alien */
        uint8_t *a = gs_state[GS_F_ASTORE].data + what * ASTORE_SIZE;
        a[2] = (uint8_t)to;
        a[0x0b] = 0;
        break;
    }
    }
}

static int transfers(gs_craft_event *ev, int n, int max)
{
    n_arrivals = 0;
    for (int i = 0; i < TRANSFERS; ++i) {
        const uint8_t *t = transfer(i);
        if (!get16(t + 6) || t[2] != 1)
            continue;
        memcpy(arrivals[n_arrivals], t, TRANSFER_SIZE);
        if (t[3] == 1 && t[0] != 0xff) {
            const uint8_t *e = loc(get16(t + 4));
            arrival_type[n_arrivals] = craft(e[1])[0];
            arrival_id[n_arrivals] = (int16_t)get16(e + 0x0a);
        }
        ++n_arrivals;
    }
    if (n_arrivals && n < max)
        ev[n++] = (gs_craft_event){GS_CRAFT_EV_TRANSFERS, -1, -1, false, 0, 0, 0};
    for (int i = 0; i < TRANSFERS; ++i) {
        uint8_t *t = transfer(i);
        if (!get16(t + 6) || --t[2])
            continue;
        arrive(t);
        gs_put16(t + 6, 0);
    }
    return n;
}

static int base_loc_of(int idx)
{
    for (int l = 0; l < LOCS; ++l)
        if (loc(l)[0] == LOC_XBASE && loc(l)[1] == idx)
            return l;
    return LOCS;
}

static int manufacture(int month, gs_craft_event *ev, int n, int max)
{
    uint8_t *lg = gs_state[GS_F_LIGLOB].data;
    for (int k = 0; k < BASES; ++k) {
        uint8_t *b = base(k);
        if (b[0x120] & 1)
            continue;
        uint8_t *bp = gs_state[GS_F_BPROD].data + k * BPROD_SIZE;
        for (int i = 0; i < PRODUCTS; ++i) {
            int32_t left = get32(bp + i * 4);
            if (!left)
                continue;
            left -= get16(bp + 0x8c + i * 2);
            gs_put32(bp + i * 4, (uint32_t)left);
            if (left > 0)
                continue;
            const uint8_t *pr = product(i);
            left += (uint16_t)get16(pr + 4);
            gs_put32(bp + i * 4, (uint32_t)(left > 0 ? left : 1));
            gs_put16(bp + 0x118 + i * 2, (unsigned)(get16(bp + 0x118 + i * 2) + 1));
            const int cls = pr[0x0e];
            if (cls < 0xc8) {
                gs_put16(b + 0x60 + cls * 2, (unsigned)(get16(b + 0x60 + cls * 2) + 1));
            } else {
                const int l = base_loc_of(k);
                if (l < LOCS)
                    new_craft(cls - 0xc8, l);
            }
            int why = -1;
            if (get16(bp + 0x118 + i * 2) < get16(bp + 0xd2 + i * 2)) {
                int need = 0;
                for (int m = 0; m < 3; ++m)
                    if (pr[8 + m] != 0xff && (uint16_t)get16(b + 0x60 + pr[8 + m] * 2) < pr[0x0b + m])
                        need = 1;
                if (get32(lg) < get32(pr))
                    need = 2;
                if (!need) {
                    for (int m = 0; m < 3; ++m)
                        if (pr[8 + m] != 0xff)
                            gs_put16(b + 0x60 + pr[8 + m] * 2,
                                     (unsigned)(get16(b + 0x60 + pr[8 + m] * 2) - pr[0x0b + m]));
                    gs_put32(lg, (uint32_t)(get32(lg) - get32(pr)));
                    uint8_t *spent = lg + 4 + month * 4;
                    gs_put32(spent, (uint32_t)(get32(spent) + get32(pr)));
                    continue;
                }
                why = need == 1 ? 0 : 1;
            } else {
                why = 2;
            }
            gs_put32(bp + i * 4, 0);
            gs_put16(bp + 0x8c + i * 2, 0);
            gs_put16(bp + 0x118 + i * 2, 0);
            gs_put16(bp + 0xd2 + i * 2, 0);
            if (n < max)
                ev[n++] = (gs_craft_event){GS_CRAFT_EV_PRODUCTION, k, i, false, why, 0, 0};
        }
    }
    return n;
}

int gs_econ_hour(int month, gs_craft_event *ev, int n, int max)
{
    if (!gs_state_loaded() || month < 0 || month > 11)
        return n;
    n = transfers(ev, n, max);
    return manufacture(month, ev, n, max);
}

/* ------------------------------------------------------------- windows */

static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static void back_to_globe(void)
{
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
}

/* a craft type's or an item's name (0x17540) */
static const char *item_name(int cls)
{
    if (cls >= 0xc8) {
        uint8_t id[2] = {0, 0};
        gs_org_read(0x6211a + (cls - 0xc8) * TYPE_SIZE, id, 2);
        return gs_str(&gs_text, get16(id) > 0 ? get16(id) - 1 : 0);
    }
    const int s = gs_org_item_name(cls);
    return s >= 0 ? gs_str(&gs_text, s) : "";
}

static void base_name(int idx, char *s, size_t size)
{
    snprintf(s, size, "%.16s", (const char *)base(idx));
}

static void arrivals_header(const gs_list *l) /* 0x2ea23 */
{
    const uint8_t color = ink(0x86);
    gs_ui_text_center(&gs_big, 0, 320, l->y + 8, color, gs_str(&gs_text, STR_ARRIVALS));
    gs_draw_text(&gs_small, l->x + 10, l->y + 24, color, gs_str(&gs_text, STR_ITEM));
    gs_draw_text(&gs_small, l->x + 150, l->y + 24, color, gs_str(&gs_text, STR_COUNT));
    gs_draw_text(&gs_small, l->x + 205, l->y + 24, color, gs_str(&gs_text, STR_DESTINATION));
    for (int i = 0; i < 2; ++i)
        gs_ui_button(l->button[i].x, l->button[i].y, l->button[i].w, l->button[i].h,
                     gs_str(&gs_text, i ? STR_OK_5 : STR_OK), 0x86);
}

static void arrivals_row(const gs_list *l, int r, int ry) /* 0x2eb7b */
{
    const uint8_t row_color = ink(0x8b);
    const int x = l->x;
    char s[40];
    const uint8_t *t = arrivals[r];
    const int what = get16(t + 4);
    if (t[3] == 0)
        gs_draw_text(&gs_small, x + 10, ry, row_color, item_name(what));
    if (t[3] == 1) {
        const int type = t[0] != 0xff ? (int8_t)arrival_type[r] : what;
        const char *name = item_name(0xc8 + type);
        gs_draw_text(&gs_small, x + 10, ry, row_color, name);
        if (t[0] != 0xff) {
            snprintf(s, sizeof(s), "-%d", arrival_id[r]);
            gs_draw_text(&gs_small, x + 10 + gs_text_width(&gs_small, name), ry, row_color, s);
        }
    }
    if (t[3] == 2) {
        snprintf(s, sizeof(s), "%.25s",
                 (const char *)gs_state[GS_F_SOLDIER].data + what * SOLDIER_SIZE + 0x10);
        gs_draw_text(&gs_small, x + 10, ry, row_color, s);
    }
    if (t[3] == 3)
        gs_draw_text(&gs_small, x + 10, ry, row_color, gs_str(&gs_text, STR_SCIENTISTS));
    if (t[3] == 4)
        gs_draw_text(&gs_small, x + 10, ry, row_color, gs_str(&gs_text, STR_ENGINEERS));
    snprintf(s, sizeof(s), "%d", get16(t + 6));
    gs_draw_text(&gs_small, x + 175, ry, row_color, s);
    base_name(loc(t[1])[1], s, sizeof(s));
    gs_draw_text(&gs_small, x + 200, ry, row_color, s);
}

/* "Прибытие" (0x2e900 in the original's list window 0x24c00, from 0x29cb5):
 * the arrived transfers, scrolled by the list's arrows, the window opened
 * in steps at each showing; true for OK - 5 сек */
bool gs_econ_arrivals(gs_input *in)
{
    int16_t items[TRANSFERS];
    for (int r = 0; r < n_arrivals; ++r)
        items[r] = (int16_t)r;
    int first = 0;
    bool five = false;
    while (plat_running()) {
        gs_ui_back("GEOGRAPH/BACK13.SCR");
        gs_ui_palette(6); /* the original's 7th */
        const gs_list l = {.x = 0, .y = 10, .w = 320, .h = 180, .color = 0x86, .row_h = 8,
                           .top = 32, .bottom = 156, .count = n_arrivals, .items = items,
                           .header = arrivals_header, .row = arrivals_row, .buttons = 2,
                           .button = {{8, 166, 148, 16}, {160, 166, 148, 16}},
                           .open_steps = 20, .open_x = 144, .open_y = 90, .open_w = 32,
                           .open_h = 20};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button) {
            five = p.button == 2;
            break;
        }
    }
    back_to_globe();
    return five;
}

/* the manufacture's end (0x2a8d0) */
void gs_econ_production(gs_input *in, int why, int base_idx, int item)
{
    char s[256], name[24];
    base_name(base_idx, name, sizeof(name));
    snprintf(s, sizeof(s), "%s%s%s%s", gs_str(&gs_text, STR_NO_MATERIALS + why),
             item_name(product(item)[0x0e]), gs_str(&gs_text, STR_AT), name);
    gs_ui_back("GEOGRAPH/BACK17.SCR");
    gs_ui_palette(6); /* the original's 7th */
    gs_ui_window(32, 20, 256, 160, 0xf0 + 2);
    gs_ui_text_block(&gs_big, 160, 240, 90, 16, ink(0xf0), s);
    gs_ui_button(100, 154, 120, 18, gs_str(&gs_text, STR_OK), 0x86);
    gs_ui_wait_button(in, 100, 154, 120, 18);
    back_to_globe();
}
