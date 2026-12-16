/*
 * A base's soldiers and crafts, as the original GEOSCAPE.EXE's bases'
 * buttons run them.
 *
 * "Солдаты" (0x27670): the base's soldiers (BACK02, the 3rd back palette)
 * with their rank and craft (or wounded); one picked shows its details
 * (0x27af0, BACK06): its rank's badge, missions, kills, craft, days of
 * recovery, psionic training, its abilities with the original's bars (the
 * base value and what it gained since), "<<" and ">>" for the base's
 * others, its armour (0x3fea0: none or one of the base's armours), its
 * name typed by a click on it.
 *
 * "Снаряжать корабль" (0x3d970): the base's crafts (BACK14, the 4th back
 * palette) with their status, weapons, crew and HWPs; one picked shows it
 * (0x3e250): damage and fuel, its picture and its weapons', buttons for
 * each weapon pod (0x3f8c0: a weapon of the stores, the old one and its
 * ammunition back), its crew (0x3eac0: soldiers on and off within its
 * room, back to the craft they were on), its equipment (0x3f160: items and
 * HWPs on and off within its room, 80 items, the HWPs' ammunition) and its
 * soldiers' armour (0x3fe50).
 *
 * The windows opened in steps as the original's (0x24ae0): the craft's
 * window each time it is drawn, the armour's, the weapons' list.
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum {
    BASE_SIZE = 292, LOC_SIZE = 20, CRAFT_SIZE = 104, SOLDIER_SIZE = 68, SOLDIERS = 250,
    LOCS = 50,
};

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t ink(int c) { return (uint8_t)(c - 1); }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *soldier(int i) { return gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE; }
static uint8_t *craft_of(int l) { return gs_state[GS_F_CRAFT].data + loc(l)[1] * CRAFT_SIZE; }
static uint8_t *stores(int idx, int item) { return base(idx) + 0x60 + item * 2; }
static void add_store(int idx, int item, int n)
{
    gs_put16(stores(idx, item), (unsigned)(get16(stores(idx, item)) + n));
}

static int text_at(const gs_font *f, int x, int y, int color, const char *s)
{
    gs_draw_text(f, x, y, ink(color), s);
    return x + gs_text_width(f, s);
}

/* as the original's 0x38f90: 2 pixels after a group's last digit */
static int number_at(const gs_font *f, int x, int y, int color, long v)
{
    return gs_ui_number(f, x, y, ink(color), v);
}

static void centred(const gs_font *f, int y, int color, const char *s)
{
    gs_draw_text(f, 160 - gs_text_width(f, s) / 2, y, ink(color), s);
}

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

static const char *str_by_id(uint32_t table, int i)
{
    uint8_t id[2] = {0, 0};
    gs_org_read(table + i * 2, id, 2);
    return gs_str(&gs_text, get16(id) - 1);
}

/* the craft type's record (0x6211a) and its weapons' (0x62286) */
static void craft_type(int type, uint8_t t[28])
{
    if (type < 0 || !gs_org_read(0x6211a + type * 28, t, 28))
        memset(t, 0, 28);
}

static void craft_weapon(int w, uint8_t c[18])
{
    if (w < 0 || !gs_org_read(0x62286 + w * 18, c, 18))
        memset(c, 0, 18);
}

/* "SKYRANGER-1" (0x39b40) */
static const char *craft_name(int l, char *s, size_t size)
{
    uint8_t t[28];
    craft_type((int8_t)craft_of(l)[0], t);
    snprintf(s, size, "%s-%d", gs_str(&gs_text, get16(t) - 1), get16(loc(l) + 0x0a));
    return s;
}

static bool button_hit(const gs_input *in, int x, int y, int w, int h)
{
    return in->mouse_x >= x && in->mouse_x < x + w && in->mouse_y >= y && in->mouse_y < y + h;
}

/* the first button clicked of n, 0 on Esc, -1 for a click elsewhere */
typedef struct {
    int x, y, w, h;
} box;

static int wait_buttons(gs_input *in, const box *b, int n, int esc)
{
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return esc;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        for (int i = 0; i < n; ++i)
            if (button_hit(in, b[i].x, b[i].y, b[i].w, b[i].h))
                return i + 1;
        return -1;
    }
    return esc;
}

/* ----------------------------------------------------------- soldiers */

typedef struct {
    int idx, base_loc, craft;
} crew_ctx;

/* a soldier's craft column (0x276d0): the craft, wounded or none */
static void craft_column(const uint8_t *so, int x, int y, int color)
{
    char s[40];
    if (get16(so + 4) == -1)
        gs_draw_text(&gs_small, x, y, ink(color), gs_str(&gs_text, get16(so + 0x0c) ? 338 : 308));
    else
        gs_draw_text(&gs_small, x, y, ink(color), craft_name(get16(so + 4), s, sizeof(s)));
}

static void name_of(const uint8_t *so, char *s, size_t size)
{
    snprintf(s, size, "%.25s", (const char *)so + 0x10);
}

static void soldiers_header(const gs_list *l)
{
    centred(&gs_big, 8, 0xdb, gs_str(&gs_text, 803));
    gs_draw_text(&gs_small, 16, 32, ink(l->color), gs_str(&gs_text, 320));
    gs_draw_text(&gs_small, 130, 32, ink(l->color), gs_str(&gs_text, 336));
    gs_draw_text(&gs_small, 232, 32, ink(l->color), gs_str(&gs_text, 337));
    gs_ui_button(16, 176, 288, 16, gs_str(&gs_text, 76), 0xdb);
}

static void soldiers_row(const gs_list *l, int item, int y)
{
    (void)l;
    char s[32];
    const uint8_t *so = soldier(item);
    const int color = get16(so + 4) == -1 ? 0xf7 : 0xdb;
    name_of(so, s, sizeof(s));
    gs_draw_text(&gs_small, 16, y, ink(color), s);
    gs_draw_text(&gs_small, 130, y, ink(color), gs_str(&gs_text, 327 + get16(so)));
    craft_column(so, 232, y, color);
}

/* the original's ability bar (0x28410, 0x28450): its frame, the base value
 * and, 4 darker, what was gained */
static void ability(int y, int label, int value, int base_len, int gained, int frame, int fill)
{
    gs_draw_text(&gs_small, 6, y, ink(0xf2), gs_str(&gs_text, label));
    number_at(&gs_small, 131, y, 0xd1, value);
    const int x = 150, len = (uint8_t)value, b = (uint8_t)base_len, g = (uint8_t)gained;
    for (int i = 0; i < len; ++i) {
        gs_fb[y * GS_W + x + i] = (uint8_t)frame;
        gs_fb[(y + 6) * GS_W + x + i] = (uint8_t)frame;
    }
    for (int j = 0; j < 7; ++j)
        gs_fb[(y + j) * GS_W + x + len] = (uint8_t)frame;
    for (int j = 1; j < 6; ++j) {
        for (int i = 0; i < b; ++i)
            gs_fb[(y + j) * GS_W + x + i] = (uint8_t)fill;
        for (int i = 0; i < g; ++i)
            gs_fb[(y + j) * GS_W + x + b + i] = (uint8_t)(fill - 4);
    }
}

/* the armour (0x3fea0): none or one of the base's three */
static void armour(gs_input *in, int idx, int s)
{
    char name[32];
    uint8_t *so = soldier(s);
    gs_ui_back("GEOGRAPH/BACK14.SCR");
    gs_ui_palette(4); /* the original's 5th */
    gs_ui_window_open(128, 90, 32, 20, 64, 40, 192, 120, 20, 0xdb + 2); /* 0x3fefb */
    centred(&gs_small, 48, 0xd6, gs_str(&gs_text, 350));
    name_of(so, name, sizeof(name));
    centred(&gs_small, 56, 0xd6, name);
    gs_draw_text(&gs_small, 96, 72, ink(0xd6), gs_str(&gs_text, 351));
    gs_draw_text(&gs_small, 176, 72, ink(0xd6), gs_str(&gs_text, 127));
    box b[4] = {{80, 88, 100, 14}};
    int armours[4] = {0}, n = 1;
    gs_ui_button(80, 88, 100, 14, gs_str(&gs_text, 308), 0xd6);
    for (int i = 0, y = 104; i < 3; ++i) {
        const int have = get16(stores(idx, 90 + i));
        if (!have)
            continue;
        gs_ui_button(80, y, 100, 14, gs_str(&gs_text, 352 + i), 0xd6);
        number_at(&gs_big, 216, y, 0xd1, (uint16_t)have);
        b[n] = (box){80, y, 100, 14};
        armours[n++] = i + 1;
        y += 16;
    }
    int pick;
    do
        pick = wait_buttons(in, b, n, 0);
    while (pick < 0);
    if (!pick)
        return;
    if (so[0x3e])
        add_store(idx, 89 + so[0x3e], 1);
    so[0x3e] = (uint8_t)armours[pick - 1];
    if (so[0x3e])
        add_store(idx, 89 + so[0x3e], -1);
}

/* a soldier's details (0x27af0) */
static void soldier_info(gs_input *in, int idx, int base_loc, int s)
{
    static const box buttons[4] = {{0, 33, 28, 14}, {30, 33, 48, 14}, {80, 33, 28, 14},
                                   {130, 33, 60, 14}};
    while (plat_running()) {
        uint8_t *so = soldier(s);
        char text[32];
        gs_ui_back("GEOGRAPH/BACK06.SCR");
        memcpy(gs_fb, gs_back, GS_W * GS_H);
        name_of(so, text, sizeof(text));
        gs_draw_text(&gs_big, 40, 9, ink(0xdb), text);
        gs_base_sprite(42 + get16(so), 4, 4);
        gs_ui_button(0, 33, 28, 14, "<<", 0xf7);
        gs_ui_button(30, 33, 48, 14, gs_str(&gs_text, 76), 0xf7);
        gs_ui_button(80, 33, 28, 14, ">>", 0xf7);
        gs_ui_button(130, 33, 60, 14, gs_str(&gs_text, 325), 0xf7);
        if (so[0x3e])
            gs_draw_text(&gs_small, 194, 35, ink(0xd1), gs_str(&gs_text, 351 + so[0x3e]));
        else
            gs_draw_text(&gs_small, 194, 38, ink(0xd1), gs_str(&gs_text, 308));
        int x = text_at(&gs_small, 0, 48, 0xdb, gs_str(&gs_text, 804));
        text_at(&gs_small, x, 48, 0xd1, gs_str(&gs_text, 327 + get16(so)));
        x = text_at(&gs_small, 130, 48, 0xdb, gs_str(&gs_text, 805));
        number_at(&gs_small, x, 48, 0xd1, get16(so + 8));
        x = text_at(&gs_small, 230, 48, 0xdb, gs_str(&gs_text, 806));
        number_at(&gs_small, x, 48, 0xd1, get16(so + 0x0a));
        x = text_at(&gs_small, 0, 56, 0xdb, gs_str(&gs_text, 236));
        if (get16(so + 4) == -1)
            text_at(&gs_small, x, 56, 0xd1, gs_str(&gs_text, 308));
        else
            text_at(&gs_small, x, 56, 0xd1, craft_name(get16(so + 4), text, sizeof(text)));
        if (get16(so + 0x0c)) {
            x = text_at(&gs_small, 130, 56, 0xdb, gs_str(&gs_text, 807));
            x = number_at(&gs_small, x, 56, 0xd1, get16(so + 0x0c));
            text_at(&gs_small, x, 56, 0xd1, gs_str(&gs_text, get16(so + 0x0c) == 1 ? 961 : 962));
        }
        if (so[0x40])
            gs_draw_text(&gs_small, 0, 66, ink(0xf2), gs_str(&gs_text, 963));
        int y = 82;
        ability(y, 808, so[0x2a] + so[0x35], so[0x2a], so[0x35], 0x30, 0x38);
        ability(y += 12, 809, so[0x2c] + so[0x37], so[0x2c], so[0x37], 0x90, 0x98);
        ability(y += 12, 810, so[0x2b] + so[0x36], so[0x2b], so[0x36], 0x20, 0x28);
        ability(y += 12, 811, (11 - so[0x34] + so[0x3d]) * 10, (11 - so[0x34]) * 10,
                so[0x3d] * 10, 0x40, 0x48);
        ability(y += 12, 812, so[0x2d] + so[0x38], so[0x2d], so[0x38], 0x10, 0x18);
        ability(y += 12, 813, so[0x2f] + so[0x3a], so[0x2f], so[0x3a], 0x80, 0x88);
        ability(y += 12, 814, so[0x30] + so[0x3b], so[0x30], so[0x3b], 0xa0, 0xa8);
        ability(y += 12, 815, so[0x2e] + so[0x39], so[0x2e], so[0x39], 0x50, 0x58);
        if (so[0x33]) {
            ability(y += 12, 816, so[0x32], so[0x32], 0, 0xb0, 0xb8);
            ability(y += 12, 817, so[0x33], so[0x33], 0, 0xb0, 0xb8);
        }
        int pick = wait_buttons(in, buttons, 4, 2);
        if (pick < 0) {
            if (in->mouse_y < 26 && in->mouse_x >= 26)
                pick = 5;
            else
                continue;
        }
        if (pick == 2)
            return;
        if (pick == 1 || pick == 3) { /* the base's previous or next soldier */
            for (int k = 0; k < SOLDIERS; ++k) {
                s = pick == 1 ? (s ? s - 1 : SOLDIERS - 1) : (s + 1 == SOLDIERS ? 0 : s + 1);
                if (get16(soldier(s)) != -1 && get16(soldier(s) + 2) == base_loc)
                    break;
            }
        }
        if (pick == 4)
            armour(in, idx, s);
        if (pick == 5)
            gs_ui_edit(in, (char *)so + 0x10, 22, 40, 9, true, 0xdb);
    }
}

void gs_soldiers(gs_input *in, int idx, int base_loc)
{
    int first = 0;
    while (plat_running()) {
        int16_t items[SOLDIERS];
        int n = 0;
        for (int i = 0; i < SOLDIERS; ++i)
            if (get16(soldier(i)) != -1 && get16(soldier(i) + 2) == base_loc)
                items[n++] = (int16_t)i;
        gs_ui_back("GEOGRAPH/BACK02.SCR");
        gs_ui_palette(2); /* the original's 3rd */
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xf2, .row_h = 8,
                           .top = 32, .bottom = 176, .count = n, .items = items,
                           .header = soldiers_header, .row = soldiers_row, .buttons = 1,
                           .button = {{16, 176, 288, 16}}};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button || p.item < 0)
            return;
        soldier_info(in, idx, base_loc, p.item);
    }
}

/* ------------------------------------------------------------- crafts */

/* the soldiers on a craft, its HWPs and the room they take (0x3eb60) */
static void aboard(int l, int *soldiers, int *hwps, int *used)
{
    const uint8_t *c = craft_of(l);
    *soldiers = *hwps = 0;
    for (int i = 0; i < SOLDIERS; ++i)
        *soldiers += get16(soldier(i)) != -1 && get16(soldier(i) + 4) == l;
    for (int i = 0; i < 5; ++i)
        *hwps += c[0x2c + i];
    *used = *soldiers + *hwps * 4;
}

static void crafts_header(const gs_list *l)
{
    const crew_ctx *c = l->ctx;
    char s[20];
    gs_draw_text(&gs_big, 16, 8, ink(l->color), gs_str(&gs_text, 318));
    const int x = text_at(&gs_big, 16, 24, l->color, gs_str(&gs_text, 319));
    snprintf(s, sizeof(s), "%.16s", (const char *)base(c->idx));
    text_at(&gs_big, x, 24, l->color, s);
    gs_draw_text(&gs_small, 16, 40, ink(l->color), gs_str(&gs_text, 320));
    gs_draw_text(&gs_small, 110, 40, ink(l->color), gs_str(&gs_text, 321));
    text_lines(160, 40, l->color, gs_str(&gs_text, 642));
    gs_draw_text(&gs_small, 210, 40, ink(l->color), gs_str(&gs_text, 643));
    gs_draw_text(&gs_small, 268, 40, ink(l->color), gs_str(&gs_text, 644));
    gs_ui_button(16, 176, 288, 16, gs_str(&gs_text, 76), 0xdb);
}

static void crafts_row(const gs_list *l, int item, int y)
{
    (void)l;
    char s[40];
    const uint8_t *c = craft_of(item);
    uint8_t t[28];
    craft_type((int8_t)c[0], t);
    gs_draw_text(&gs_small, 16, y, ink(0xdb), craft_name(item, s, sizeof(s)));
    const int st = get16(c + 0x2a);
    if (st >= 0 && st <= 4)
        gs_draw_text(&gs_small, 110, y, ink(0xdb), gs_str(&gs_text, 268 + st));
    const int weapons = (c[1] != 0xff) + (c[5] != 0xff);
    /* 0x3dec0: the weapons, '/' and the places, as 0x38f90 */
    const int x = number_at(&gs_small, 175, y, 0xdb, weapons);
    gs_draw_text(&gs_small, x, y, ink(0xdb), "/");
    number_at(&gs_small, x + gs_text_width(&gs_small, "/"), y, 0xdb, get16(t + 4));
    if (get16(t + 0x18)) {
        int soldiers, hwps, used;
        aboard(item, &soldiers, &hwps, &used);
        number_at(&gs_small, 222, y, 0xdb, soldiers);
        number_at(&gs_small, 268, y, 0xdb, hwps);
    }
}

/* a weapon pod's weapon (0x3f8c0) */
static void weapons_header(const gs_list *l)
{
    centred(&gs_big, l->y + 8, l->color, gs_str(&gs_text, 345));
    gs_draw_text(&gs_small, l->x + 145, l->y + 24, ink(l->color), gs_str(&gs_text, 346));
    gs_draw_text(&gs_small, l->x + 16, l->y + 32, ink(l->color), gs_str(&gs_text, 347));
    gs_draw_text(&gs_small, l->x + 95, l->y + 32, ink(l->color), gs_str(&gs_text, 127));
    gs_draw_text(&gs_small, l->x + 145, l->y + 32, ink(l->color), gs_str(&gs_text, 348));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 49), l->color);
}

static void weapons_row(const gs_list *l, int item, int y)
{
    const crew_ctx *c = l->ctx;
    uint8_t w[18];
    craft_weapon(item, w);
    gs_draw_text(&gs_small, l->x + 16, y, ink(0xdb), gs_str(&gs_text, get16(w) - 1));
    number_at(&gs_small, l->x + 110, y, 0xdb, (uint16_t)get16(stores(c->idx, item)));
    if (w[0x10])
        number_at(&gs_small, l->x + 160, y, 0xdb, (uint16_t)get16(stores(c->idx, w[0x10])));
    else
        gs_draw_text(&gs_small, l->x + 160, y, ink(0xdb), gs_str(&gs_text, 349));
}

static void weapon(gs_input *in, int idx, int l, int pod)
{
    static crew_ctx c;
    c.idx = idx;
    int16_t items[6];
    int n = 0, first = 0;
    for (int w = 0; w < 6; ++w)
        if (get16(stores(idx, w)))
            items[n++] = (int16_t)w;
    gs_ui_back("GEOGRAPH/BACK14.SCR");
    gs_ui_palette(4); /* the original's 5th */
    const gs_list wl = {.x = 50, .y = 20, .w = 220, .h = 160, .color = 0xf7, .row_h = 8,
                        .top = 40, .bottom = 136, .count = n, .items = items,
                        .header = weapons_header, .row = weapons_row, .buttons = 1,
                        .button = {{90, 156, 140, 16}}, .ctx = &c,
                        .open_steps = 20, .open_x = 50, .open_y = 64, .open_w = 220,
                        .open_h = 18}; /* opened in steps (0x3fad5) */
    const gs_list_pick p = gs_ui_list(in, &wl, &first);
    if (p.button || p.item < 0 || !get16(stores(idx, p.item)))
        return;
    uint8_t *cr = craft_of(l);
    add_store(idx, p.item, -1);
    if (get16(cr + 0x2a) == 0)
        gs_put16(cr + 0x2a, 4); /* rearming */
    uint8_t *slot = cr + (pod == 1 ? 1 : 5);
    if (*slot != 0xff) { /* the old weapon and its ammunition back */
        uint8_t w[18];
        craft_weapon(*slot, w);
        add_store(idx, *slot, 1);
        int ammo = get16(slot + 1);
        if (w[0x10] == 8)
            ammo /= 50;
        if (w[0x10])
            add_store(idx, w[0x10], ammo);
    }
    *slot = (uint8_t)p.item;
    gs_put16(slot + 1, 0);
}

static void crew_header(const gs_list *l)
{
    const crew_ctx *c = l->ctx;
    char s[40];
    uint8_t t[28];
    craft_type((int8_t)craft_of(c->craft)[0], t);
    int soldiers, hwps, used;
    aboard(c->craft, &soldiers, &hwps, &used);
    const int x = text_at(&gs_big, 16, 8, l->color, gs_str(&gs_text, l->icons ? 339 : 333));
    text_at(&gs_big, x, 8, l->color, craft_name(c->craft, s, sizeof(s)));
    int xx = text_at(&gs_small, 16, 24, l->color, gs_str(&gs_text, 334));
    number_at(&gs_small, xx, 24, 0xd1, get16(t + 0x18) - used);
    xx = text_at(&gs_small, 130, 24, l->color, gs_str(&gs_text, 335));
    number_at(&gs_small, xx, 24, 0xd1, used);
    if (l->icons) { /* the equipment's */
        gs_draw_text(&gs_small, 16, 32, ink(l->color), gs_str(&gs_text, 97));
        gs_draw_text(&gs_small, 160, 32, ink(l->color), gs_str(&gs_text, 134));
        gs_ui_button(16, 176, 288, 16, gs_str(&gs_text, 76), l->color);
        return;
    }
    gs_draw_text(&gs_small, 16, 32, ink(l->color), gs_str(&gs_text, 320));
    gs_draw_text(&gs_small, 130, 32, ink(l->color), gs_str(&gs_text, 336));
    gs_draw_text(&gs_small, 232, 32, ink(l->color), gs_str(&gs_text, 337));
    gs_ui_button(16, 176, 288, 16, gs_str(&gs_text, 76), 0xdb);
}

static int crew_color(const uint8_t *so, int craft)
{
    if (get16(so + 4) == -1)
        return 0xdb;
    return get16(so + 4) == craft ? 0xd1 : 0xf7;
}

static void crew_row(const gs_list *l, int item, int y)
{
    const crew_ctx *c = l->ctx;
    char s[32];
    const uint8_t *so = soldier(item);
    const int color = crew_color(so, c->craft);
    name_of(so, s, sizeof(s));
    gs_draw_text(&gs_small, 16, y, ink(color), s);
    gs_draw_text(&gs_small, 130, y, ink(color), gs_str(&gs_text, 327 + get16(so)));
    craft_column(so, 232, y, color);
}

/* the base's soldiers not away on a craft out (0x3ec10, 0x401b0) */
static int crew_items(int base_loc, int16_t *items)
{
    int n = 0;
    for (int i = 0; i < SOLDIERS; ++i) {
        const uint8_t *so = soldier(i);
        if (get16(so) == -1 || get16(so + 2) != base_loc)
            continue;
        if (get16(so + 4) != -1 && get16(craft_of(get16(so + 4)) + 0x2a) == 1)
            continue;
        items[n++] = (int16_t)i;
    }
    return n;
}

/* the crew (0x3eac0): a soldier on, or off back to the craft it was on */
static void crew(gs_input *in, int idx, int base_loc, int l)
{
    static crew_ctx c;
    c = (crew_ctx){idx, base_loc, l};
    int first = 0;
    while (plat_running()) {
        int16_t items[SOLDIERS];
        const int n = crew_items(base_loc, items);
        gs_ui_back("GEOGRAPH/BACK02.SCR");
        gs_ui_palette(2); /* the original's 3rd */
        const gs_list cl = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xf7, .row_h = 8,
                            .top = 32, .bottom = 176, .count = n, .items = items,
                            .header = crew_header, .row = crew_row, .buttons = 1,
                            .button = {{16, 176, 288, 16}}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &cl, &first);
        if (p.button || p.item < 0) {
            if (p.button)
                return;
            continue;
        }
        uint8_t *so = soldier(p.item);
        if (get16(so + 0x0c))
            continue; /* wounded */
        if (get16(so + 4) == l) {
            const int was = get16(so + 6);
            gs_put16(so + 4, (unsigned)was);
            if (was == l)
                gs_put16(so + 4, 0xffff);
            continue;
        }
        uint8_t t[28];
        craft_type((int8_t)craft_of(l)[0], t);
        int soldiers, hwps, used;
        aboard(l, &soldiers, &hwps, &used);
        if (used >= get16(t + 0x18))
            continue;
        gs_put16(so + 6, (unsigned)get16(so + 4));
        gs_put16(so + 4, (unsigned)l);
    }
}

/* an item's UFOpaedia article researched (0x6d30a, by 0x2e5a0) */
static bool article_known(int up)
{
    if (up <= 0x21 || up >= 0x32)
        return false;
    for (int t = 0; t < 96; ++t) {
        const uint8_t *r = gs_state[GS_F_RESEARCH].data + t * 22;
        if (r[6] == 3 && r[7] == up && (r[0x0a] & 1))
            return true;
    }
    return false;
}

static void equipment_row(const gs_list *l, int item, int y)
{
    const crew_ctx *c = l->ctx;
    uint8_t cls = 0;
    gs_org_read(0x652a0 + 10 + item, &cls, 1);
    int color = 0xdb, x = 16;
    if (cls == 4) {
        color = 0xf7;
        x += 8;
    }
    const int load = craft_of(c->craft)[0x2c + item];
    if (load)
        color = 0xd1;
    const int name = gs_org_item_name(10 + item);
    gs_draw_text(&gs_small, x, y, ink(color), name >= 0 ? gs_str(&gs_text, name) : "");
    number_at(&gs_small, 170, y, color, (uint16_t)get16(stores(c->idx, 10 + item)));
    number_at(&gs_small, 255, y, color, load);
}

/* the stores' room left (0x204a0) */
static int free_stores(int idx, int base_loc)
{
    uint8_t sizes[96];
    if (!gs_org_read(0x65300, sizes, sizeof(sizes)))
        memset(sizes, 0, sizeof(sizes));
    const uint8_t *b = base(idx);
    int room = 0, stored = 0;
    for (int i = 0; i < 36; ++i)
        room += b[0x16 + i] == 7 && !b[0x3a + i] ? 500 : 0;
    for (int i = 0; i < 96; ++i)
        stored += sizes[i] * (uint16_t)get16(b + 0x60 + i * 2);
    for (int i = 0; i < 100; ++i) {
        const uint8_t *t = gs_state[GS_F_TRANSFER].data + i * 8;
        const int n = get16(t + 6), what = get16(t + 4);
        if (n && t[3] == 0 && t[1] == base_loc && what >= 0 && what < 96)
            stored += sizes[what] * n;
    }
    return (int16_t)room - (int16_t)stored;
}

/* the equipment (0x3f160): items and HWPs on and off */
static void equipment(gs_input *in, int idx, int base_loc, int l)
{
    static crew_ctx c;
    c = (crew_ctx){idx, base_loc, l};
    uint8_t *cr = craft_of(l), *b = base(idx);
    int total = 0;
    for (int i = 5; i < 55; ++i)
        total += cr[0x2c + i];
    int first = 0;
    while (plat_running()) {
        int16_t items[52];
        int n = 0;
        for (int i = 0; i < 52; ++i) {
            uint8_t cls = 0;
            gs_org_read(0x652a0 + 10 + i, &cls, 1);
            if (!get16(stores(idx, 10 + i)) && !cr[0x2c + i])
                continue;
            if (cls <= 1 || cls >= 6 || i == 50)
                continue;
            if (i >= 39 && i <= 56 && !article_known(i - 5))
                continue;
            items[n++] = (int16_t)i;
        }
        gs_ui_back("GEOGRAPH/BACK04.SCR");
        gs_ui_palette(2); /* the original's 3rd */
        const gs_list el = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xf2, .row_h = 8,
                            .top = 32, .bottom = 176, .count = n, .items = items,
                            .header = crew_header, .row = equipment_row, .buttons = 1,
                            .button = {{16, 176, 288, 16}}, .icons = 2, .icon_x = {210, 221},
                            .icon_type = {0, 1}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &el, &first);
        if (p.button)
            return;
        if (!p.icon || p.item < 0)
            continue;
        const int i = p.item;
        if (p.icon == 1 && cr[0x2c + i]) { /* off */
            uint8_t sizes[96];
            if (!gs_org_read(0x65300, sizes, sizeof(sizes)))
                memset(sizes, 0, sizeof(sizes));
            if (sizes[i] > free_stores(idx, base_loc)) { /* as the original: by i */
                gs_base_message(in, 9, 0xf2);
                continue;
            }
            --cr[0x2c + i];
            if (i >= 5)
                --total;
            add_store(idx, 10 + i, 1);
            if (i == 0)
                gs_put16(b + 0x11a, (unsigned)get16(b + 0x11a) + 30);
            if (i == 1)
                gs_put16(b + 0x11c, (unsigned)get16(b + 0x11c) + 8);
            if (i == 4)
                gs_put16(b + 0x11e, (unsigned)get16(b + 0x11e) + 8);
        }
        if (p.icon == 2 && get16(stores(idx, 10 + i))) { /* on */
            if (i < 5) { /* a HWP: its room, the craft's HWPs, its ammunition */
                uint8_t t[28];
                craft_type((int8_t)cr[0], t);
                int soldiers, hwps, used;
                aboard(l, &soldiers, &hwps, &used);
                if (used + 4 > get16(t + 0x18) || hwps >= get16(t + 0x1a))
                    continue;
                static const int ammo_at[5] = {0x11a, 0x11c, 0, 0, 0x11e};
                static const int ammo_need[5] = {30, 8, 0, 0, 8};
                static const int ammo_msg[5] = {16, 17, 0, 0, 18};
                if (ammo_need[i]) {
                    if ((uint16_t)get16(b + ammo_at[i]) < ammo_need[i]) {
                        gs_base_message(in, ammo_msg[i], 0xf2);
                        continue;
                    }
                    gs_put16(b + ammo_at[i], (unsigned)(get16(b + ammo_at[i]) - ammo_need[i]));
                }
                ++cr[0x2c + i];
                add_store(idx, 10 + i, -1);
            } else if (total == 80) {
                gs_base_message(in, 11, 0xf2);
            } else {
                ++cr[0x2c + i];
                add_store(idx, 10 + i, -1);
                ++total;
            }
        }
    }
}

static void armours_header(const gs_list *l)
{
    gs_draw_text(&gs_big, 16, 8, ink(l->color), gs_str(&gs_text, 355));
    gs_draw_text(&gs_small, 16, 32, ink(l->color), gs_str(&gs_text, 320));
    gs_draw_text(&gs_small, 130, 32, ink(l->color), gs_str(&gs_text, 337));
    gs_draw_text(&gs_small, 200, 32, ink(l->color), gs_str(&gs_text, 356));
    gs_ui_button(16, 176, 288, 16, gs_str(&gs_text, 76), l->color);
}

static void armours_row(const gs_list *l, int item, int y)
{
    const crew_ctx *c = l->ctx;
    char s[40];
    const uint8_t *so = soldier(item);
    const int color = crew_color(so, c->craft);
    name_of(so, s, sizeof(s));
    gs_draw_text(&gs_small, 16, y, ink(color), s);
    if (get16(so + 4) == -1)
        gs_draw_text(&gs_small, 130, y, ink(color), gs_str(&gs_text, 308));
    else
        gs_draw_text(&gs_small, 130, y, ink(color), craft_name(get16(so + 4), s, sizeof(s)));
    if (so[0x3e])
        gs_draw_text(&gs_small, 200, y, ink(color), str_by_id(0x6619a, so[0x3e]));
    else
        gs_draw_text(&gs_small, 200, y, ink(color), gs_str(&gs_text, 308));
}

/* the soldiers' armour (0x3fe50) */
static void armours(gs_input *in, int idx, int base_loc, int l)
{
    static crew_ctx c;
    c = (crew_ctx){idx, base_loc, l};
    int first = 0;
    while (plat_running()) {
        int16_t items[SOLDIERS];
        const int n = crew_items(base_loc, items);
        gs_ui_back("GEOGRAPH/BACK14.SCR");
        gs_ui_palette(4); /* the original's 5th */
        const gs_list al = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                            .top = 32, .bottom = 176, .count = n, .items = items,
                            .header = armours_header, .row = armours_row, .buttons = 1,
                            .button = {{16, 176, 288, 16}}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &al, &first);
        if (p.button)
            return;
        if (p.item >= 0)
            armour(in, idx, p.item);
    }
}

/* icons in a row from x 96 within 220 pixels (0x3e6aa) */
static int icons(int frame, int n, int x, int y, int step)
{
    for (int i = 0; i < n; ++i, x += step)
        gs_base_sprite(frame, x, y);
    return x;
}

static int icon_step(int n)
{
    int step = 10;
    while (step * n > 220)
        --step;
    return step;
}

/* a craft (0x3e250) */
static void craft(gs_input *in, int idx, int base_loc, int l)
{
    while (plat_running()) {
        uint8_t *cr = craft_of(l);
        if (get16(cr + 0x2a) == 1)
            return; /* out */
        uint8_t t[28];
        craft_type((int8_t)cr[0], t);
        char s[40];
        gs_ui_back("GEOGRAPH/BACK14.SCR");
        gs_ui_palette(3); /* the original's 4th */
        /* opened again at each drawing, as the original's loop does (0x3e2cd) */
        gs_ui_window_open(128, 90, 32, 20, 0, 0, 320, 200, 20, 0xdb + 2);
        centred(&gs_big, 8, 0xdb, craft_name(l, s, sizeof(s)));
        int x = text_at(&gs_small, 24, 24, 0xdb, gs_str(&gs_text, 645));
        x = number_at(&gs_small, x, 24, 0xd1, get16(t + 0x0c) ? get16(cr + 0x0a) * 100 / get16(t + 0x0c) : 0);
        text_at(&gs_small, x, 24, 0xd1, "%");
        x = text_at(&gs_small, 232, 24, 0xdb, gs_str(&gs_text, 306));
        x = number_at(&gs_small, x, 24, 0xd1, get16(t + 0x0a) ? get16(cr + 0x18) * 100 / get16(t + 0x0a) : 0);
        text_at(&gs_small, x, 24, 0xd1, "%");
        gs_base_sprite(33 + (int8_t)cr[0], 144, 48);
        for (int pod = 0; pod < 2; ++pod) {
            const int w = (int8_t)cr[pod ? 5 : 1];
            if (w == -1)
                continue;
            uint8_t cw[18];
            craft_weapon(w, cw);
            const int wx = pod ? 204 : 56;
            gs_draw_text(&gs_small, wx, 48, ink(0xd6), gs_str(&gs_text, get16(cw) - 1));
            x = text_at(&gs_small, wx, 64, 0xdb, gs_str(&gs_text, 322));
            number_at(&gs_small, x, 64, 0xd6, get16(cr + (pod ? 6 : 2)));
            x = text_at(&gs_small, wx, 72, 0xdb, gs_str(&gs_text, 326));
            number_at(&gs_small, x, 72, 0xd6, get16(cw + 0x0c));
            gs_base_sprite(48 + w, pod ? 184 : 121, 63);
        }
        box b[6];
        int ids[6], n = 0;
        if (get16(t + 4)) {
            gs_ui_button(24, 48, 24, 32, "1", 0xdb);
            b[n] = (box){24, 48, 24, 32};
            ids[n++] = 1;
        }
        if (get16(t + 4) == 2) {
            gs_ui_button(272, 48, 24, 32, "2", 0xdb);
            b[n] = (box){272, 48, 24, 32};
            ids[n++] = 2;
        }
        if (get16(t + 0x18)) {
            int soldiers, hwps, used;
            aboard(l, &soldiers, &hwps, &used);
            gs_ui_button(24, 96, 64, 16, gs_str(&gs_text, 323), 0xdb);
            b[n] = (box){24, 96, 64, 16};
            ids[n++] = 3;
            icons(38, soldiers, 96, 96, icon_step(soldiers));
            gs_ui_button(24, 120, 64, 16, gs_str(&gs_text, 324), 0xdb);
            b[n] = (box){24, 120, 64, 16};
            ids[n++] = 4;
            int items = 0;
            for (int i = 5; i < 55; ++i)
                items += cr[0x2c + i];
            items /= 4;
            const int step = icon_step(items + hwps);
            x = icons(39, items, 96, 120, step);
            icons(40, hwps, x, 120, step);
            gs_ui_button(24, 144, 64, 16, gs_str(&gs_text, 325), 0xdb);
            b[n] = (box){24, 144, 64, 16};
            ids[n++] = 5;
        }
        gs_ui_button(128, 168, 64, 24, gs_str(&gs_text, 76), 0xdb);
        b[n] = (box){128, 168, 64, 24};
        ids[n++] = 6;
        int pick;
        do
            pick = wait_buttons(in, b, n, n);
        while (pick < 0 && plat_running());
        if (pick <= 0)
            return;
        switch (ids[pick - 1]) {
        case 1: weapon(in, idx, l, 1); break;
        case 2: weapon(in, idx, l, 2); break;
        case 3: crew(in, idx, base_loc, l); break;
        case 4: equipment(in, idx, base_loc, l); break;
        case 5: armours(in, idx, base_loc, l); break;
        default: return;
        }
    }
}

void gs_crafts(gs_input *in, int idx, int base_loc)
{
    static crew_ctx c;
    c = (crew_ctx){idx, base_loc, -1};
    for (int i = 0; i < SOLDIERS; ++i) /* the craft each was on: none yet */
        if (get16(soldier(i)) != -1)
            gs_put16(soldier(i) + 6, 0xffff);
    int first = 0;
    while (plat_running()) {
        int16_t items[LOCS];
        int n = 0;
        for (int k = 0; k < LOCS; ++k)
            if (loc(k)[0] == 2 && get16(craft_of(k) + 0x2a) != -1 &&
                get16(craft_of(k) + 0x1a) == base_loc)
                items[n++] = (int16_t)k;
        gs_ui_back("GEOGRAPH/BACK14.SCR");
        gs_ui_palette(3); /* the original's 4th */
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xf2, .row_h = 8,
                           .top = 50, .bottom = 176, .count = n, .items = items,
                           .header = crafts_header, .row = crafts_row, .buttons = 1,
                           .button = {{16, 176, 288, 16}}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button)
            return;
        if (p.item >= 0)
            craft(in, idx, base_loc, p.item);
    }
}
