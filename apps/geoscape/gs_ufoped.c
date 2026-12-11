/*
 * The UFOpaedia, as the original GEOSCAPE.EXE's 0x44250 and 0x448b0 draw
 * it.
 *
 * Its menu (0x44250): over BACK01, a window with its nine sections and OK;
 * a section (0x444a0) lists the entries of UP.DAT of that kind already
 * seen (bit 2 of +8), centred; an entry's article (0x448b0) is drawn on
 * its picture GEOGRAPH/UPnnn.SPK (UP.DAT +5, when it has one) by its kind:
 *
 * - X-COM crafts (0x44c80): name, text and the craft's figures placed by
 *   the original's table (0x68832);
 * - craft weapons (0x44f00): damage, range, accuracy, reload time;
 * - HWPs, alien research, UFO components (0x45e70, 0x45cf0, 0x45dd0): BACK10
 *   or the picture, a title and the text;
 * - equipment (0x45080): BACK08, the item's BIGOBS picture, its shots'
 *   accuracy and time units, its ammunition (or its own damage) with their
 *   pictures, the text;
 * - facilities (0x457e0): BACK09, its BASEBITS pictures, build time, cost,
 *   maintenance, defence and hit ratio, the text;
 * - alien life forms (0x45ba0): the race (and "вскрытый"), the text;
 * - UFOs (0x45f00): BACK11, its picture from INTERWIN.DAT, damage capacity,
 *   weapon power and range, speed, its size, the text.
 *
 * Each kind has its buttons' colour and its PALETTES.DAT entry; OK, "<<"
 * and ">>" (the previous and next entry seen, round).
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum { UPS = 113, UP_SIZE = 12, OBDATA_SIZE = 54 };

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t ink(int c) { return (uint8_t)(c - 1); }
static uint8_t *up(int i) { return gs_state[GS_F_UP].data + i * UP_SIZE; }

static int org16(uint32_t a)
{
    uint8_t b[2] = {0, 0};
    gs_org_read(a, b, 2);
    return get16(b);
}

/* a string by the original's 1-based number */
static const char *str_id(int id) { return id > 0 ? gs_str(&gs_text, id - 1) : ""; }

static int text_at(const gs_font *f, int x, int y, int color, const char *s)
{
    gs_draw_text(f, x, y, ink(color), s);
    return x + gs_text_width(f, s);
}

static int number_at(const gs_font *f, int x, int y, int color, long v)
{
    char s[16];
    snprintf(s, sizeof(s), "%ld", v);
    return text_at(f, x, y, color, s);
}

static void centred_at(const gs_font *f, int cx, int y, int color, const char *s)
{
    gs_draw_text(f, cx - gs_text_width(f, s) / 2, y, ink(color), s);
}

/* the original's text (0x38680) within a width: words to the next line;
 * '\n' breaks it, 1 and 2 too and go on in the big or the small font; a line
 * steps 16 big, 8 small; the y after the last (0x6d442) */
static int wrapped(const gs_font *f, int x, int y, int width, int color, const char *s)
{
    char line[160];
    while (*s) {
        size_t n = 0, cut = 0;
        while (s[n] && s[n] != '\n' && s[n] != 1 && s[n] != 2 && n + 1 < sizeof(line)) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (gs_text_width(f, line) > width - 2 && cut)
                break;
            if (s[n] == ' ')
                cut = n;
            ++n;
        }
        const bool broke = s[n] && s[n] != '\n' && s[n] != 1 && s[n] != 2 && cut;
        if (broke)
            n = cut;
        line[n] = 0;
        gs_draw_text(f, x, y, ink(color), line);
        y += f == &gs_big ? 16 : 8;
        s += n;
        if (*s == 1)
            f = &gs_big;
        else if (*s == 2)
            f = &gs_small;
        if (*s == ' ' || *s == '\n' || *s == 1 || *s == 2)
            ++s;
    }
    return y;
}

/* dots up to x (0x275e0) */
static int dots_to(int x, int to, int y, int color)
{
    const int step = gs_text_width(&gs_small, ".") + 2;
    for (; x < to; x += step)
        gs_draw_text(&gs_small, x, y, ink(color), ".");
    return to;
}

/* GEOGRAPH/UPnnn.SPK onto the screen (0x1278d): words to copy and to skip;
 * read in pieces, none of it kept */
static void spk(int n)
{
    char path[32];
    snprintf(path, sizeof(path), "GEOGRAPH/UP%03d.SPK", n);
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

static void back(const char *path)
{
    gs_ui_back(path);
    memcpy(gs_fb, gs_back, GS_W * GS_H);
}

/* UNITS/BIGOBS.PCK's picture (0x3baa0), 32 wide, read alone: rows
 * skipped, 0xfe runs, 0xff the end */
static void bigob(int n, int x, int y)
{
    static uint8_t p[32 * 48 + 64];
    uint8_t tab[4] = {0, 0, 0, 0};
    if (n < 0 || !gs_read_file("UNITS/BIGOBS.TAB", n * 2L, tab, 2))
        return;
    gs_read_file("UNITS/BIGOBS.TAB", n * 2L + 2, tab + 2, 2); /* none after the last */
    const long from = gs_le16u(tab), to = gs_le16u(tab + 2);
    long len = to > from ? to - from : (long)sizeof(p);
    if (len > (long)sizeof(p))
        len = sizeof(p);
    memset(p, 0xff, sizeof(p));
    FILE *f = fopen("UNITS/BIGOBS.PCK", "rb");
    if (!f)
        return;
    if (fseek(f, from, SEEK_SET) == 0)
        len = (long)fread(p, 1, (size_t)len, f);
    fclose(f);
    const uint8_t *q = p, *end = p + len;
    int cx = 0, cy = *q++;
    while (q < end && *q != 0xff) {
        if (*q == 0xfe) {
            if (q + 1 >= end)
                break;
            cx += q[1];
            q += 2;
            cy += cx / 32;
            cx %= 32;
            continue;
        }
        if ((unsigned)(x + cx) < GS_W && (unsigned)(y + cy) < GS_H)
            gs_fb[(y + cy) * GS_W + x + cx] = *q;
        ++q;
        if (++cx == 32) {
            cx = 0;
            ++cy;
        }
    }
}

/* GEODATA/OBDATA.DAT's record i (54 bytes); a zero one when none */
static const uint8_t *object(int i, uint8_t *o)
{
    memset(o, 0, OBDATA_SIZE);
    if (i >= 0)
        gs_read_file("GEODATA/OBDATA.DAT", (long)i * OBDATA_SIZE, o, OBDATA_SIZE);
    return o;
}

/* an object's picture placed by its size from the top left x, y */
static void object_picture(const uint8_t *o, int x, int y)
{
    bigob(o[0x14], x + (2 - o[0x18]) * 8, y + (3 - o[0x19]) * 8);
}

/* the name of an entry in its section's list (0x446d2) */
static const char *entry_name(int i, char *s, size_t size)
{
    const uint8_t *e = up(i);
    const int link = get16(e + 2);
    switch (e[0]) {
    case 0:
        if (i < 5)
            return str_id(org16(0x6211a + i * 28));
        return str_id(org16(0x62286 + (i - 5) * 18));
    case 1: return gs_str(&gs_text, 525 + link);
    case 2:
    case 3: return gs_item_name(link + 15);
    case 4: return str_id(get16(gs_state[GS_F_FACIL].data + link * 16));
    case 5:
        snprintf(s, size, "%s%s", str_id(org16(0x66164 + link / 2 * 2)),
                 link % 2 ? gs_str(&gs_text, 412) : "");
        return s;
    case 6: return gs_str(&gs_text, link > 99 ? 298 + link : 558 + link);
    case 7: return str_id(org16(0x66188 + link * 2));
    case 8: return gs_str(&gs_text, 689 + link);
    }
    return "";
}

/* ------------------------------------------------------------- articles */

/* an X-COM craft (0x44c80) */
static void craft_article(int i)
{
    const uint8_t *e = up(i);
    const uint32_t row = 0x68832 + i * 14;
    const int text_y = org16(row + 2) & 0xff, stats_y = org16(row + 4); /* +0: not used */
    const int text_x = org16(row + 6), stats_x = org16(row + 8), width = org16(row + 10);
    uint8_t t[28];
    if (!gs_org_read(0x6211a + get16(e + 2) * 28, t, sizeof(t)))
        memset(t, 0, sizeof(t));
    gs_draw_text(&gs_big, 5, 24, ink(0xf0), str_id(get16(t)));
    wrapped(&gs_small, text_x, text_y, width, 0xf0, str_id(get16(e + 6)));
    static const int labels[7] = {413, 414, 415, 416, 417, 418, 419};
    static const int at[7] = {6, 8, 0x0a, 4, 0x0c, 0x18, 0x1a};
    for (int k = 0; k < 7; ++k) {
        const int x = text_at(&gs_small, stats_x, stats_y + k * 8, 0xf0, gs_str(&gs_text, labels[k]));
        number_at(&gs_small, x, stats_y + k * 8, 0xf5, get16(t + at[k]));
    }
}

/* a craft weapon (0x44f00): its figures as the original takes them (the
 * damage's row shows +6, as the accuracy's does) */
static void craft_weapon_article(int i)
{
    uint8_t w[18];
    if (!gs_org_read(0x62286 + (get16(up(i) + 2) - 5) * 18, w, sizeof(w)))
        memset(w, 0, sizeof(w));
    gs_draw_text(&gs_big, 5, 24, ink(0xf0), str_id(get16(w)));
    int x = text_at(&gs_big, 5, 80, 0xf0, gs_str(&gs_text, 420));
    number_at(&gs_big, x, 80, 0xf5, get16(w + 6));
    x = text_at(&gs_big, 5, 96, 0xf0, gs_str(&gs_text, 421));
    x = number_at(&gs_big, x, 96, 0xf5, get16(w + 2));
    text_at(&gs_big, x, 96, 0xf5, gs_str(&gs_text, 422));
    x = text_at(&gs_big, 5, 112, 0xf0, gs_str(&gs_text, 423));
    x = number_at(&gs_big, x, 112, 0xf5, get16(w + 6));
    text_at(&gs_big, x, 112, 0xf5, "%");
    x = text_at(&gs_big, 5, 128, 0xf0, gs_str(&gs_text, 424));
    x = number_at(&gs_big, x, 128, 0xf5, get16(w + 0x0a));
    text_at(&gs_big, x, 128, 0xf5, gs_str(&gs_text, 425));
}

/* a title and the text over BACK10 (0x45e70, 0x45cf0) */
static void text_article(const char *title, const char *text)
{
    back("GEOGRAPH/BACK10.SCR");
    gs_draw_text(&gs_big, 5, 24, ink(0xf5), title);
    wrapped(&gs_small, 10, 48, 300, 0xf0, text);
}

/* an item's damage and its picture (0x45080's ammunition) */
static void damage(const uint8_t *o, int y, bool picture)
{
    centred_at(&gs_small, 238, y + 8, 0xf0, gs_str(&gs_text, 426 + (int8_t)o[0x1f]));
    char s[8];
    snprintf(s, sizeof(s), "%d", o[0x16]);
    centred_at(&gs_big, 238, y + 24, 0x20, s);
    if (picture)
        object_picture(o, 283, y + 1);
}

/* equipment (0x45080) */
static void item_article(int i)
{
    uint8_t ob[OBDATA_SIZE], ammo[OBDATA_SIZE];
    const uint8_t *e = up(i), *o = object(get16(e + 2), ob);
    back("GEOGRAPH/BACK08.SCR");
    wrapped(&gs_big, 5, 24, 150, 0xf0, gs_item_name(get16(e + 2) + 15));
    object_picture(o, 158, 4);
    const bool weapon = o[0x2e] != 0;
    if (weapon) {
        gs_draw_text(&gs_small, 8, 67, ink(0xf0), gs_str(&gs_text, 436));
        gs_draw_text(&gs_small, 80, 67, ink(0xf0), gs_str(&gs_text, 437));
        gs_draw_text(&gs_small, 152, 67, ink(0xf0), gs_str(&gs_text, 438));
        centred_at(&gs_small, 238, 7, 0xf0, gs_str(&gs_text, 439));
        centred_at(&gs_small, 296, 7, 0xf0, gs_str(&gs_text, 440));
        static const int labels[3] = {441, 442, 443};
        int y = 82;
        for (int k = 0; k < 3; ++k) {
            if (o[0x20 + k]) {
                gs_draw_text(&gs_big, 8, y, ink(0xf0), gs_str(&gs_text, labels[k]));
                int x = number_at(&gs_big, 88, y, 0xf5, o[0x20 + k]);
                text_at(&gs_big, x, y, 0xf5, "%");
                x = number_at(&gs_big, 144, y, 0xf5, o[0x23 + k]);
                text_at(&gs_big, x, y, 0xf5, "%");
            }
            y = k == 0 ? 101 : y + 19;
        }
    }
    if (o[0x16]) {
        damage(o, 16, false);
    } else if (weapon) {
        static const int ys[3] = {16, 65, 114};
        for (int k = 0; k < 3; ++k)
            if (o[0x1a + k] != 0xff)
                damage(object(o[0x1a + k], ammo), ys[k], true);
    }
    if (get16(e + 6)) {
        const int y = weapon && o[0x1c] == 0xff ? 138 : 67;
        wrapped(&gs_small, 8, y, 300, 0xf0, str_id(get16(e + 6)));
    }
}

/* a facility (0x457e0) */
static void facility_article(int i)
{
    const uint8_t *e = up(i);
    const int t = get16(e + 2);
    const uint8_t *f = gs_state[GS_F_FACIL].data + t * 16;
    back("GEOGRAPH/BACK09.SCR");
    wrapped(&gs_big, 10, 24, 207, 0xdb, str_id(get16(f)));
    if (t == 16) {
        gs_base_sprite(9, 232, 16);
        gs_base_sprite(10, 264, 16);
        gs_base_sprite(11, 232, 48);
        gs_base_sprite(12, 264, 48);
    } else {
        gs_base_sprite((f[0x0c] & 3) + 1, 248, 32);
        gs_base_sprite(t + 17, 248, 32);
    }
    int x = text_at(&gs_small, 10, 40, 0xdb, gs_str(&gs_text, 444));
    dots_to(x, 150, 40, 0xdb);
    x = number_at(&gs_small, 150, 40, 0xd1, f[4]);
    text_at(&gs_small, x, 40, 0xd1, gs_str(&gs_text, 445));
    x = text_at(&gs_small, 10, 50, 0xdb, gs_str(&gs_text, 446));
    dots_to(x, 150, 50, 0xdb);
    x = text_at(&gs_small, 150, 50, 0xd1, "$");
    number_at(&gs_small, x, 50, 0xd1, (long)get16(f + 2) * 1000);
    x = text_at(&gs_small, 10, 60, 0xdb, gs_str(&gs_text, 447));
    dots_to(x, 150, 60, 0xdb);
    x = text_at(&gs_small, 150, 60, 0xd1, "$");
    number_at(&gs_small, x, 60, 0xd1, (long)f[5] * 1000);
    if (get16(f + 8)) {
        x = text_at(&gs_small, 10, 70, 0xdb, gs_str(&gs_text, 341));
        dots_to(x, 150, 70, 0xdb);
        number_at(&gs_small, 150, 70, 0xd1, get16(f + 8));
        x = text_at(&gs_small, 10, 80, 0xdb, gs_str(&gs_text, 342));
        dots_to(x, 150, 80, 0xdb);
        x = number_at(&gs_small, 150, 80, 0xd1, f[0x0a]);
        text_at(&gs_small, x, 80, 0xd1, "%");
    }
    if (get16(e + 6))
        wrapped(&gs_small, 10, 104, 310, 0xdb, str_id(get16(e + 6)));
}

/* an alien life form (0x45ba0) */
static void alien_article(int i)
{
    char s[64];
    const uint8_t *e = up(i);
    const int y = wrapped(&gs_big, 5, 24, 153, 0xf5, entry_name(i, s, sizeof(s)));
    wrapped(&gs_small, 5, y, 153, 0xf0, str_id(get16(e + 6)));
}

/* a UFO component (0x45dd0) */
static void component_article(int i)
{
    const uint8_t *e = up(i);
    const int link = get16(e + 2), width = org16(0x68876 + link * 2);
    const int y = wrapped(&gs_big, 5, 24, width, 0xf5, str_id(org16(0x66188 + link * 2)));
    wrapped(&gs_small, 5, y, width, 0xf0, str_id(get16(e + 6)));
}

/* a UFO (0x45f00) */
static void ufo_article(int i)
{
    const uint8_t *e = up(i);
    const int link = get16(e + 2);
    uint8_t t[28];
    if (!gs_org_read(0x6211a + (link + 5) * 28, t, sizeof(t)))
        memset(t, 0, sizeof(t));
    back("GEOGRAPH/BACK11.SCR");
    FILE *f = fopen("GEODATA/INTERWIN.DAT", "rb"); /* straight onto the screen */
    if (f) {
        if (fseek(f, 0x5780 + (long)link * 52 * 160, SEEK_SET) == 0)
            for (int r = 0; r < 52; ++r)
                if (fread(gs_fb + (6 + r) * GS_W + 160, 1, 160, f) != 160)
                    break;
        fclose(f);
    }
    static const int labels[4] = {581, 582, 583, 567};
    static const int at[4] = {0x0c, 0x16, 0x14, 6};
    for (int k = 0; k < 4; ++k) {
        const int y = 68 + k * 16;
        const int x = text_at(&gs_big, 10, y, 0x86, gs_str(&gs_text, labels[k]));
        dots_to(x, 190, y, 0x86);
        number_at(&gs_big, 190, y, 0x86, get16(t + at[k]));
    }
    wrapped(&gs_big, 5, 24, 158, 0x86, gs_str(&gs_text, 689 + link));
    wrapped(&gs_small, 10, 140, 300, 0x86, str_id(get16(e + 6)));
}

/* an entry's article (0x448b0) until OK; "<<", ">>" go round the seen ones */
void gs_ufopaedia_article(gs_input *in, int i)
{
    if (!gs_state_loaded() || i < 0 || i >= UPS)
        return;
    int pal = 0;
    while (plat_running()) {
        const uint8_t *e = up(i);
        memset(gs_fb, 0, GS_W * GS_H); /* 0x11861: black under the picture */
        if (e[5])
            spk(e[5]);
        int color = 0x51, entry = 4;
        switch (e[0]) {
        case 0:
            if (i < 5) {
                color = 0xf0;
                craft_article(i);
            } else {
                color = 0x10;
                entry = 5;
                craft_weapon_article(i);
            }
            break;
        case 1: text_article(gs_str(&gs_text, 525 + get16(e + 2)), str_id(get16(e + 6))); break;
        case 2:
        case 3:
            color = 0x90;
            entry = 5;
            item_article(i);
            break;
        case 4:
            color = 0x40;
            entry = 2;
            facility_article(i);
            break;
        case 5: alien_article(i); break;
        case 6: {
            char s[64];
            text_article(entry_name(i, s, sizeof(s)), str_id(get16(e + 6)));
            break;
        }
        case 7: component_article(i); break;
        case 8:
            color = 0x86;
            entry = 1;
            ufo_article(i);
            break;
        }
        gs_ui_button(5, 5, 30, 14, gs_str(&gs_text, 76), color);
        gs_ui_button(40, 5, 30, 14, "<<", color);
        gs_ui_button(75, 5, 30, 14, ">>", color);
        if (pal != entry) {
            gs_load_palette(entry - 1, gs_palette);
            plat_set_palette(gs_palette, 0, 256);
            pal = entry;
        }
        unsigned prev = ~0u;
        int pick = 0;
        while (!pick && plat_running()) {
            plat_poll(in);
            gs_ui_present(in);
            const unsigned clicked = in->buttons & ~prev;
            prev = in->buttons;
            for (int k = 0; k < in->pressed_count; ++k)
                if (in->pressed[k] == GS_KEY_ESC)
                    pick = 1;
            if (!(clicked & GS_MOUSE_LEFT) || in->mouse_y < 5 || in->mouse_y >= 19)
                continue;
            if (in->mouse_x >= 5 && in->mouse_x < 35)
                pick = 1;
            else if (in->mouse_x >= 40 && in->mouse_x < 70)
                pick = 2;
            else if (in->mouse_x >= 75 && in->mouse_x < 105)
                pick = 3;
        }
        if (pick == 1)
            break;
        for (int k = 0; k < UPS; ++k) { /* the previous or next seen */
            i = pick == 2 ? (i ? i - 1 : UPS - 1) : (i + 1 == UPS ? 0 : i + 1);
            if (up(i)[8] & 2)
                break;
        }
    }
    memset(gs_fb, 0, GS_W * GS_H); /* 0x44ba5: black, the first palette again */
    gs_load_palette(0, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
}

/* ---------------------------------------------------------- the menu */

static void section_header(const gs_list *l)
{
    centred_at(&gs_big, 160, l->y + 16, 0x8b, gs_str(&gs_text, 411));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), l->color);
}

static void section_row(const gs_list *l, int item, int y)
{
    (void)l;
    char s[64];
    centred_at(&gs_small, 160, y, 0x86, entry_name(item, s, sizeof(s)));
}

/* a section's entries seen (0x444a0) */
static void section(gs_input *in, int kind)
{
    int first = 0;
    while (plat_running()) {
        int16_t items[UPS];
        int n = 0;
        for (int i = 0; i < UPS; ++i)
            if (up(i)[0] == kind && (up(i)[8] & 2))
                items[n++] = (int16_t)i;
        back("GEOGRAPH/BACK01.SCR");
        gs_ui_palette(0);
        const gs_list l = {.x = 32, .y = 10, .w = 256, .h = 180, .color = 0xf0, .row_h = 8,
                           .top = 32, .bottom = 156, .count = n, .items = items,
                           .header = section_header, .row = section_row, .buttons = 1,
                           .button = {{48, 166, 224, 16}}};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button)
            return;
        if (p.item >= 0)
            gs_ufopaedia_article(in, p.item);
    }
}

/* the sidebar's UFOpaedia (0x44250) */
void gs_ufopaedia(gs_input *in)
{
    if (!gs_state_loaded())
        return;
    while (plat_running()) {
        back("GEOGRAPH/BACK01.SCR");
        gs_ui_palette(0);
        gs_ui_window(32, 10, 256, 180, 0xf0 + 2);
        centred_at(&gs_big, 160, 33, 0x8b, gs_str(&gs_text, 401));
        for (int k = 0; k < 10; ++k)
            gs_ui_button(48, 50 + 13 * k, 224, 12, gs_str(&gs_text, k < 9 ? 402 + k : 76), 0x86);
        unsigned prev = ~0u;
        int pick = -1;
        while (pick < 0 && plat_running()) {
            plat_poll(in);
            gs_ui_present(in);
            const unsigned clicked = in->buttons & ~prev;
            prev = in->buttons;
            for (int k = 0; k < in->pressed_count; ++k)
                if (in->pressed[k] == GS_KEY_ESC)
                    pick = 9;
            if (!(clicked & GS_MOUSE_LEFT) || in->mouse_x < 48 || in->mouse_x >= 272 ||
                in->mouse_y < 50)
                continue;
            const int k = (in->mouse_y - 50) / 13;
            if (k < 10 && (in->mouse_y - 50) % 13 < 12)
                pick = k;
        }
        if (pick == 9 || pick < 0)
            return;
        section(in, pick);
    }
}
