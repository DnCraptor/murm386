/*
 * Native TACTICAL: the inventory (state 2, 0x2f4e0), and the items in the
 * panel's hands (0x446b0).
 *
 * The screen: TAC01.SCR (an SPK); the unit's sections' cells and the
 * ground's (the tables 0x72520 / 0x72588 by UNIREF 0x2e, 0x7242c: row in
 * 8s, column in 16s, section, outline 0..4, 0x30990), the sections'
 * names (0x725f4, ENGLISH2's 0x725e4[]), "ЗЕМЛЯ"; the items there
 * (BIGOBS.PCK by OBDATA 0x14, a hand's centred) and the soldier's figure
 * over them (MAN_<UNIREF 1>[F|M<UNIREF 0x74>].SPK); the name (big), the
 * time units; the item carried by the mouse, its name (0x73f10[], an
 * artefact not yet researched (MISSION.DAT 0x76 + type) unnamed), the
 * clip in it and its rounds.
 * What is shown (0x306e0): the unit's items but clips in weapons; the
 * ground's on the unit's tile put in the first free cells, a page at a
 * time from 0x8e582 (the button at the bottom right: the next page).
 * Taking (0x2fd30) costs nothing; putting (0x2ff50) where it fits
 * (0x30380) and nothing lies (0x304c0) costs the table 0x72624[from][to]
 * of time units; a clip put on a hand's weapon taking it loads it (15);
 * a weapon with a clip put on the figure's unload button (0x30b80) when
 * both hands are free unloads it into them (8). The buttons at the top:
 * OK (or the right button), the previous and the next soldier.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *tac01, *bigobs_pck, *bigobs_tab, *man;
static size_t tac01_size, bigobs_pck_size, bigobs_tab_size, man_size;
static uint8_t tables[2][0x68];  /* 0x72520, 0x72588 */
static uint8_t ground[61 * 4];   /* 0x7242c */
static uint8_t labels[2][24];    /* 0x725f4 */
static int16_t label_str[8];     /* 0x725e4 */
static uint8_t tu_cost[100];     /* 0x72624 */
static int16_t item_str[80];     /* 0x73f10 */

static int unit = -1;            /* 0x8e58a */
static int carried = -1;         /* 0x73436: its type */
static int carried_at;           /* 0x8e57e: its OBPOSREF entry */
static int carried_from;         /* 0x8e584: its section */
static int clip = -1, clip_at;   /* 0x73438, 0x8e57c */
static int rounds = -1;          /* 0x7343a */
static int page, next_page;      /* 0x8e582, 0x8e580 */
static int ammo_weapon, ammo_weapon_type; /* 0x8e586, 0x8e588 */
int tc_inv_mx, tc_inv_my;        /* 0x8e376, 0x8e378 */

bool tc_inv_load(void)
{
    uint8_t b[160];
    tac01 = tc_load("ufograph/tac01.scr", &tac01_size);
    bigobs_pck = tc_load("units/bigobs.pck", &bigobs_pck_size);
    bigobs_tab = tc_load("units/bigobs.tab", &bigobs_tab_size);
    if (!tac01 || !bigobs_pck || !bigobs_tab ||
        !tc_org_read(0x72520L, tables[0], sizeof(tables[0])) ||
        !tc_org_read(0x72588L, tables[1], 0x54) ||
        !tc_org_read(0x7242cL, ground, sizeof(ground)) ||
        !tc_org_read(0x725f4L, labels, sizeof(labels)) ||
        !tc_org_read(0x72624L, tu_cost, sizeof(tu_cost)) || !tc_org_read(0x725e4L, b, 16))
        return false;
    for (int i = 0; i < 8; ++i)
        label_str[i] = (int16_t)tc_le16(b + i * 2);
    if (!tc_org_read(0x73f10L, b, 160))
        return false;
    for (int i = 0; i < 80; ++i)
        item_str[i] = (int16_t)tc_le16(b + i * 2);
    return true;
}

static const uint8_t *table_of(int u)
{
    return tables[tc_uniref[tc_unit_ref[u]][0x2e] ? 1 : 0];
}

/* 0x13329: a BIGOBS picture, unclipped below the map */
static void draw_bigob(const uint8_t *p, int x, int y)
{
    const int b = tc_clip_b;
    tc_clip_b = GS_H;
    tc_sprite(p, x, y, 32);
    tc_clip_b = b;
}

static const uint8_t *bigob(int type)
{
    const uint8_t *o = tc_obdata(type);
    if (!o || (size_t)o[0x14] * 2 + 2 > bigobs_tab_size)
        return NULL;
    const unsigned at = tc_le16u(bigobs_tab + o[0x14] * 2);
    return at < bigobs_pck_size ? bigobs_pck + at : NULL;
}

static void put(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

/* 0x30990: a cell's outline */
static void cell(int row, int col, int kind)
{
    const int x = col * 16, y = row * 8;
    const int w = kind == 4 ? 32 : 16, h = kind == 4 ? 48 : 16;
    const bool top = true, left = true;
    const bool right = kind == 1 || kind == 3 || kind == 4;
    const bool bottom = kind == 2 || kind == 3 || kind == 4;
    for (int i = 0; i < w; ++i) {
        if (top)
            put(x + i, y, 8);
        if (bottom)
            put(x + i, y + h - 1, 8);
    }
    for (int i = 1; i < h - (bottom ? 1 : 0); ++i) {
        if (left)
            put(x, y + i, 8);
        if (right)
            put(x + w - 1, y + i, 8);
    }
}

/* where an item lies on the screen: its cell, a hand's centred */
static void item_xy(const uint8_t *e, int type, int *x, int *y)
{
    *x = e[1] * 16;
    *y = e[0] * 8;
    const uint8_t *o = tc_obdata(type);
    if ((e[2] == 2 || e[2] == 3) && o) {
        *x += (2 - o[0x18]) * 8;
        *y += (3 - o[0x19]) * 8;
    }
}

/* 0x33ae0: the unit's first cell of a section */
static int slot_of(int u, int section)
{
    const uint8_t *t = table_of(u);
    for (int k = 0; t[k * 4] != 0xff; ++k)
        if (t[k * 4 + 2] == section)
            return k;
    return 0;
}

/* 0x30380: the item fits the cells from slot k */
static bool fits(int type, int k, const uint8_t *t)
{
    const uint8_t *o = tc_obdata(type), *e = t + k * 4;
    if (!o)
        return false;
    if (e[2] == 2 || e[2] == 3)
        return true;
    int left = o[0x18] * o[0x19];
    for (const uint8_t *c = t; c[0] != 0xff; c += 4) {
        if (c[0] < e[0] || c[1] < e[1])
            continue;
        for (int i = 0; i < o[0x18]; ++i)
            for (int j = 0; j < o[0x19]; ++j)
                if (c[0] == e[0] + j * 2 && c[1] == e[1] + i && --left == 0)
                    return true;
    }
    return false;
}

/* 0x304c0: nothing shown lies there (on the unit when on_unit); a weapon
 * in a hand there kept in ammo_weapon */
static bool free_at(int type, int k, const uint8_t *t, bool on_unit)
{
    const uint8_t *o = tc_obdata(type), *e = t + k * 4;
    if (!o)
        return false;
    const int y0 = e[0] * 8, x0 = e[1] * 16;
    ammo_weapon = -1;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *p = tc_obpos[i];
        if (!(p[0xc] & 4) || p[0] == 0xff || (p[4] != 0xff) != on_unit)
            continue;
        const uint8_t *pt = on_unit ? table_of(unit) : ground, *pe = pt + p[5] * 4;
        if (pe[2] != e[2])
            continue;
        const uint8_t *po = tc_obdata(p[0]);
        if (!po)
            continue;
        const int y1 = pe[0] * 8, x1 = pe[1] * 16;
        for (int a = 0; a < o[0x19]; ++a)
            for (int b = 0; b < o[0x18]; ++b)
                for (int c = 0; c < po[0x19]; ++c)
                    for (int d = 0; d < po[0x18]; ++d)
                        if (y0 + a * 16 == y1 + c * 16 && x0 + b * 16 == x1 + d * 16) {
                            if (pe[2] == 2 || pe[2] == 3) {
                                ammo_weapon = i;
                                ammo_weapon_type = p[0];
                            }
                            return false;
                        }
    }
    return true;
}

/* 0x306e0: what is shown */
static void show(void)
{
    const uint8_t *p = tc_unipos[unit];
    for (int i = 0; i < TC_ITEMS; ++i)
        tc_obpos[i][0xc] &= ~4;
    next_page = -1;
    bool wrapped = false;
    int i = page;
    for (int n = 0; n < TC_ITEMS; ++n, ++i) {
        if (i == TC_ITEMS) {
            i = 0;
            wrapped = true;
        }
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[0] >= 0x3a)
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        const bool in_weapon = d && d[0x31] && tc_le16(o + 6) != -1;
        if (o[4] == (uint8_t)unit && !in_weapon)
            o[0xc] |= 4;
        if (o[4] != 0xff)
            continue;
        if (o[1] != p[0] || o[2] != p[1] || o[3] != p[2] || tc_le16(o + 6) != -1)
            continue;
        if (wrapped || in_weapon)
            continue;
        for (int k = 0; ground[k * 4] != 0xff; ++k)
            if (fits(o[0], k, ground) && free_at(o[0], k, ground, false)) {
                o[5] = (uint8_t)k;
                o[0xc] |= 4;
                break;
            }
        if (!(o[0xc] & 4) && next_page < 0)
            next_page = i;
    }
}

static void load_man(void)
{
    const uint8_t *ref = tc_uniref[tc_unit_ref[unit]];
    char path[40];
    if (ref[1] < 2)
        snprintf(path, sizeof(path), "ufograph/man_%d%c%d.spk", ref[1], ref[0x73] ? 'f' : 'm',
                 ref[0x74]);
    else
        snprintf(path, sizeof(path), "ufograph/man_%d.spk", ref[1]);
    free(man);
    man = tc_load(path, &man_size);
}

/* the inventory opened for the chosen unit (0x28b60 5) */
void tc_inv_open(void)
{
    const uint8_t *p = tc_unipos[tc_selected], *ref = tc_uniref[tc_unit_ref[tc_selected]];
    if (ref[0x71] || (p[0xa] & 0x40) || !(p[0xa] & 2))
        return;
    unit = tc_selected;
    page = 0;
    carried = clip = rounds = -1;
    show();
    load_man();
    tc_state = 2;
}

void tc_inv_draw(void)
{
    const uint8_t *ref = tc_uniref[tc_unit_ref[unit]], *t = table_of(unit);
    memset(gs_fb, 0, GS_W * GS_H);
    tc_spk(tac01, tac01_size);
    for (int k = 0; ground[k * 4] != 0xff; ++k)
        cell(ground[k * 4], ground[k * 4 + 1], ground[k * 4 + 3]);
    for (int k = 0; t[k * 4] != 0xff; ++k)
        cell(t[k * 4], t[k * 4 + 1], t[k * 4 + 3]);
    const uint8_t *lb = labels[ref[0x2e] ? 1 : 0];
    for (int i = 0; i < 8; ++i)
        if (lb[i * 3])
            tc_text(lb[i * 3 + 1] * 16, lb[i * 3] * 8, 0x40, tc_str(label_str[lb[i * 3 + 2] & 7]),
                    false);
    tc_text(0, 0x8f, 0x40, tc_str(27), false);
    for (int i = 0; i < TC_ITEMS; ++i) { /* 0x2fbf0 */
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || !(o[0xc] & 4))
            continue;
        int x, y;
        item_xy((o[4] == 0xff ? ground : t) + o[5] * 4, o[0], &x, &y);
        draw_bigob(bigob(o[0]), x, y);
    }
    if (man)
        tc_spk(man, man_size);
    char name[26];
    memcpy(name, ref + 0x56, 25);
    name[25] = 0;
    tc_text(0, 0, 0x40, name, true);
    char num[8];
    tc_text(0xfa, 0x18, 0x40, tc_str(24), false);
    snprintf(num, sizeof(num), "%d", ref[0xc]);
    tc_text(0xfa + tc_text_width(tc_str(24), false), 0x18, 0x10, num, false);
    if (clip >= 0) {
        cell(0xb, 0x11, 4);
        const uint8_t *o = tc_obdata(clip);
        if (o)
            draw_bigob(bigob(clip), 0x110 + (2 - o[0x18]) * 8, 0x58 + (3 - o[0x19]) * 8);
    }
    if (carried >= 0) {
        const uint8_t *o = tc_obdata(carried);
        if (o) /* 0x308d0 */
            draw_bigob(bigob(carried), tc_inv_mx - o[0x18] * 8, tc_inv_my - o[0x19] * 8);
        const char *s;
        if (tc_obpos[carried_at][0xc] & 8) {
            const int u = (int8_t)tc_obpos[carried_at][8];
            memcpy(name, tc_uniref[tc_unit_ref[u >= 0 && u < TC_UNITS ? u : 0]] + 0x56, 25);
            s = name;
        } else if (carried >= 0x22 && carried <= 0x31 && !tc_mission[0x76 + carried]) {
            s = tc_str(25);
        } else {
            s = tc_str(carried < 80 ? item_str[carried] : 0);
        }
        tc_text(0, 0x14, 0x30, s, false);
    }
    if (rounds >= 0) {
        const int x = 0x110;
        tc_text(x, 0x40, 0x40, tc_str(26), false);
        snprintf(num, sizeof(num), "%d", rounds);
        tc_text(x + tc_text_width(tc_str(26), false), 0x40, 0x10, num, false);
    }
    tc_message_draw();
}

/* 0x2fd30 */
static void take(int mx, int my)
{
    const uint8_t *t = table_of(unit);
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || !(o[0xc] & 4))
            continue;
        const uint8_t *d = tc_obdata(o[0]), *e = (o[4] == 0xff ? ground : t) + o[5] * 4;
        if (!d)
            continue;
        int x, y;
        item_xy(e, o[0], &x, &y);
        if (!(y < my && my < y + d[0x19] * 16 && x < mx && mx < x + d[0x18] * 16))
            continue;
        uint8_t *ref = tc_uniref[tc_unit_ref[unit]];
        if (e[2] == 3)
            ref[0x35] = 0xff;
        if (e[2] == 2)
            ref[0x36] = 0xff;
        carried_at = i;
        carried_from = e[2];
        carried = o[0];
        o[0] = 0xff;
        clip = -1;
        rounds = d[0x31] ? (int8_t)o[8] : -1;
        for (int k = 0; k < TC_ITEMS; ++k)
            if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == i) {
                clip_at = k;
                clip = tc_obpos[k][0];
                rounds = (int8_t)tc_obpos[k][8];
                break;
            }
        return;
    }
}

/* 0x2ff50 */
static void put_down(int mx, int my)
{
    const uint8_t *d = tc_obdata(carried);
    if (!d)
        return;
    const int ay = my - d[0x19] * 8 + 7, ax = mx - d[0x18] * 8 + 7;
    uint8_t *ref = tc_uniref[tc_unit_ref[unit]];
    for (int side = 0; side < 2; ++side) {
        const uint8_t *t = side ? table_of(unit) : ground;
        for (int k = 0; t[k * 4] != 0xff; ++k) {
            const uint8_t *e = t + k * 4;
            const int y = e[0] * 8, x = e[1] * 16;
            const bool hand = e[2] == 2 || e[2] == 3;
            const int h = hand ? 48 : 16, w = hand ? 32 : 16;
            if (!(y < ay && ay < y + h && x < ax && ax < x + w))
                continue;
            if (!fits(carried, k, t))
                continue;
            uint8_t *o = tc_obpos[carried_at];
            if (free_at(carried, k, t, side)) {
                const int cost = tu_cost[carried_from * 10 + e[2]];
                if (cost == 0xff)
                    continue;
                if (cost > ref[0xc]) {
                    tc_message(1);
                    continue;
                }
                tc_sound(0x1e); /* 0x3011d */
                ref[0xc] = (uint8_t)(ref[0xc] - cost);
                if (e[2] == 3)
                    ref[0x35] = (uint8_t)carried;
                if (e[2] == 2)
                    ref[0x36] = (uint8_t)carried;
                o[0] = (uint8_t)carried;
                o[5] = (uint8_t)k;
                if (side) {
                    o[4] = (uint8_t)unit;
                } else {
                    const uint8_t *p = tc_unipos[unit];
                    o[4] = 0xff;
                    o[0xc] |= tc_side == 0 ? 1 : 2;
                    o[1] = p[0];
                    o[2] = p[1];
                    o[3] = p[2];
                    tc_items_fall((int8_t)o[1], (int8_t)o[2], (int8_t)o[3]); /* 0x301e5: 0x26da0 */
                    o[0xb] = (uint8_t)tc_floor_height((int8_t)o[1], (int8_t)o[2], (int8_t)o[3]);
                }
                carried = clip = rounds = -1;
                return;
            }
            if (ammo_weapon < 0)
                continue;
            /* a clip on a weapon in a hand */
            const uint8_t *w8 = tc_obdata(ammo_weapon_type);
            if (!w8 || (w8[0x1a] != carried && w8[0x1b] != carried && w8[0x1c] != carried)) {
                tc_message(5);
                continue;
            }
            bool loaded = false;
            for (int i = 0; i < TC_ITEMS; ++i)
                if (tc_obpos[i][0] != 0xff && tc_le16(tc_obpos[i] + 6) == ammo_weapon)
                    loaded = true;
            if (loaded) {
                tc_message(6);
                continue;
            }
            if (ref[0xc] <= 14) {
                tc_message(1);
                continue;
            }
            tc_sound(0x1d); /* 0x302c9 */
            ref[0xc] = (uint8_t)(ref[0xc] - 15);
            o[0] = (uint8_t)carried;
            o[6] = (uint8_t)ammo_weapon;
            o[7] = 0;
            o[5] = (uint8_t)k;
            o[0xc] &= ~4;
            o[4] = side ? (uint8_t)unit : 0xff;
            carried = clip = rounds = -1;
            return;
        }
    }
}

/* 0x30b80 */
static void unload(int mx, int my)
{
    if (clip < 0 || my < 0x20 || my > 0x38 || mx < 0xec || mx > 0x13f)
        return;
    uint8_t *ref = tc_uniref[tc_unit_ref[unit]];
    if (ref[0x35] != 0xff || ref[0x36] != 0xff)
        return;
    if (ref[0xc] < 8) {
        tc_message(1);
        return;
    }
    ref[0xc] = (uint8_t)(ref[0xc] - 8);
    ref[0x36] = (uint8_t)carried;
    ref[0x35] = (uint8_t)clip;
    uint8_t *w = tc_obpos[carried_at], *c = tc_obpos[clip_at];
    w[0] = (uint8_t)carried;
    w[5] = (uint8_t)slot_of(unit, 2);
    w[4] = (uint8_t)unit;
    c[5] = (uint8_t)slot_of(unit, 3);
    c[4] = (uint8_t)unit;
    c[6] = c[7] = 0xff;
    c[0xc] |= 4;
    carried = clip = rounds = -1;
    show();
}

/* the previous / the next of X-COM's soldiers */
static void other(int step)
{
    int u = unit;
    for (int n = 0; n < TC_UNITS; ++n) {
        u = (u + step + TC_UNITS) % TC_UNITS;
        const uint8_t *p = tc_unipos[u];
        if ((p[0xa] & 2) && p[9] == 0 && !(p[0xa] & 4))
            break;
    }
    tc_select(u);
    tc_view_on((int8_t)tc_unipos[u][0], (int8_t)tc_unipos[u][1], (int8_t)tc_unipos[u][2]);
    unit = u;
    page = 0;
    show();
    load_man();
}

/* a click in the inventory (0x2f4e0) */
void tc_inv_click(int mx, int my, unsigned clicked)
{
    if (clicked & GS_MOUSE_LEFT) {
        if (carried < 0 && my < 0x16) {
            if (mx >= 0x111 && mx <= 0x128) {
                other(-1);
                return;
            }
            if (mx >= 0x129 && mx <= 0x140) {
                other(1);
                return;
            }
            if (mx >= 0xec && mx <= 0x110)
                goto done;
        }
        if (carried < 0) {
            take(mx, my);
        } else {
            put_down(mx, my);
            if (carried >= 0)
                unload(mx, my);
        }
        if (mx > 0x11f && my > 0x88 && my < 0x98) {
            page = next_page >= 0 ? next_page : 0;
            show();
        }
        return;
    }
    if ((clicked & GS_MOUSE_RIGHT) && carried < 0)
        goto done;
    return;
done:
    tc_state = 1;
    tc_select(unit);
}

/* 0x44910: the rounds in the unit's weapon of type in a hand (3 the
 * left, 2 the right): -1 none shown */
static int hand_rounds(int u, int type, int section)
{
    const uint8_t *t = table_of(u);
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] != (uint8_t)type || o[4] != (uint8_t)u || t[o[5] * 4 + 2] != section)
            continue;
        const uint8_t *d = tc_obdata(type);
        if (!d || (int8_t)d[0x1f] != -1 || !d[0x30])
            return -1;
        for (int k = 0; k < TC_ITEMS; ++k)
            if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == i)
                return (int8_t)tc_obpos[k][8];
        return 0;
    }
    return -1;
}

/* 0x34312: the unit's item in a hand (0 the section 3, 1 the 2), -1 */
int tc_inv_hand(int u, int hand)
{
    const uint8_t *t = table_of(u);
    const bool any = tc_uniref[tc_unit_ref[u]][0x71] != 0;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != (uint8_t)u || tc_le16(o + 6) != -1)
            continue;
        if (any || t[o[5] * 4 + 2] == 3 - hand)
            return i;
    }
    return -1;
}

int tc_inv_section(int u, int slot)
{
    return table_of(u)[(slot & 0x1f) * 4 + 2];
}

int tc_inv_clip(int item)
{
    for (int k = 0; k < TC_ITEMS; ++k)
        if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == item)
            return k;
    return -1;
}

/* BIGOBS' picture i */
static const uint8_t *bigob_pic(int i)
{
    if ((size_t)i * 2 + 2 > bigobs_tab_size)
        return NULL;
    const unsigned at = tc_le16u(bigobs_tab + i * 2);
    return at < bigobs_pck_size ? bigobs_pck + at : NULL;
}

/* 0x446b0: the items in the chosen unit's hands on the panel; for a kind's
 * own weapon (UNIREF 0x75) its picture in the right hand (0x4477a) and its
 * rounds (UNIREF 0x76) */
void tc_inv_hands(void)
{
    if (tc_selected < 0)
        return;
    const uint8_t *ref = tc_uniref[tc_unit_ref[tc_selected]];
    static const int16_t hx[2] = {8, 0x118};
    for (int h = 0; h < 2; ++h) {
        if (h && ref[0x75] != 0xff) {
            static const uint8_t pic[8] = {0x28, 0x2a, 0x36, 0x2b, 0x2b, 0x26, 0x22, 0x22};
            const uint8_t *g = bigob_pic(pic[ref[0x75] & 7]);
            if (g && ref[0x75] < 8)
                draw_bigob(g, 0x118, 0x94);
            if (ref[0x76])
                tc_number(0x118, 0x94, ref[0x76], 1);
            continue;
        }
        const int type = h ? ref[0x36] : ref[0x35];
        const uint8_t *o = tc_obdata(type);
        if (!o)
            continue;
        draw_bigob(bigob(type), hx[h] + (2 - o[0x18]) * 8, 0x94 + (3 - o[0x19]) * 8);
        const int r = hand_rounds(tc_selected, type, h ? 2 : 3);
        if (r >= 0)
            tc_number(hx[h], 0x94, r, 1);
    }
}
