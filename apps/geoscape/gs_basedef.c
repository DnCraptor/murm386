/*
 * A UFO at an X-COM base, as the original GEOSCAPE.EXE takes it (its
 * 0x40b21): the base's defences fire at it (0x322a0); if it lives, the base
 * is defended when a soldier fit for duty is at home (0x44190): the battle
 * is written (0x34910) and its briefing shown; else the base is destroyed
 * (0x17010). The UFO is gone either way, the time at 5 Secs.
 *
 * After a base's defence battle (0x30ce0's branches): lost, the base goes;
 * held, the facilities TACTICAL marked destroyed go, and so do the ones no
 * longer joined to an access lift (0x20e30), the crafts the hangars left
 * cannot hold (0x20160), the research and manufacture the laboratories and
 * workshops left cannot hold (0x1a200, 0x1b0b0), the psionic training
 * without a psionic laboratory (0x33ad0); the radars are counted again
 * (0x205e0).
 *
 * Not done here: the sounds, IGLOB.DAT's counts of UFOs, the end of the
 * game with the last base lost (0x22450: back to the menu instead), the
 * base shown in the bases' screens (none yet), the language 1's suffix to
 * the base's name.
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, SOLDIER_SIZE = 68, BASE_SIZE = 292,
    PROJECT_SIZE = 288, BPROD_SIZE = 350, TRANSFER_SIZE = 8, ASTORE_SIZE = 12,
    FACIL_SIZE = 16, PRODUCT_SIZE = 18, TYPE_SIZE = 28,
    LOCS = 50, SOLDIERS = 250, BASES = 8, TRANSFERS = 100, ASTORES = 50, PRODUCTS = 35,
    LOC_UFO = 1, LOC_CRAFT = 2, LOC_XBASE = 3,
};

/* facilities */
enum {
    F_LIFT = 0, F_LAB = 2, F_WORKSHOP = 3, F_SMALL_RADAR = 4, F_LARGE_RADAR = 5,
    F_GRAV_SHIELD = 12, F_PSI_LAB = 14, F_HYPERWAVE = 15, F_HANGAR = 16,
};

enum {
    STR_IN_ATTACK = 223, STR_DEFENCES = 224, STR_GRAV_SHIELD = 225, STR_FIRING = 226,
    STR_HIT = 227, STR_UFO_DESTROYED = 228, STR_MISSED = 229, STR_BASE_DEFENCE = 241,
    STR_BASE_LABEL = 242, STR_DEFENCE_BRIEF = 243, STR_OK = 76, STR_BASE_DESTROYED = 917,
};

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }
static uint8_t *soldier(int i) { return gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE; }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static const uint8_t *facil(int t) { return gs_state[GS_F_FACIL].data + t * FACIL_SIZE; }

/* the original's colours: glyph value 1 on them */
static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static void back_to_globe(void)
{
    gs_load_palette(0, gs_palette); /* the original's 44bf0(1), when changed */
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
}

/* n of the original's waits for the vertical retrace (70 a second) */
static void wait_retraces(gs_input *in, int n)
{
    const uint32_t until = plat_ms() + (uint32_t)n * 1000u / 70u;
    while (plat_running() && (int32_t)(plat_ms() - until) < 0) {
        plat_poll(in);
        gs_ui_present(in);
    }
}

/* a click in the button, or Esc */
static void wait_button(gs_input *in, int x, int y, int w, int h)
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

/* the base's name: 16 bytes */
static void base_name(int idx, char *s, size_t size)
{
    snprintf(s, size, "%.16s", (const char *)base(idx));
}

/* text broken at spaces into lines of at most w pixels, each centred on cx,
 * the block centred on cy (the original's 0x6d41a, 0x6d41c, 0x6d418) */
static void text_block(const gs_font *f, int cx, int w, int cy, int step, uint8_t color,
                       const char *s)
{
    char lines[6][96];
    int n = 0;
    while (*s && n < 6) {
        size_t len = 0, cut = 0;
        char *line = lines[n];
        while (s[len] && len + 1 < sizeof(lines[0])) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (gs_text_width(f, line) > w)
                break;
            if (s[len] == ' ')
                cut = len;
            ++len;
        }
        if (s[len] && cut)
            len = cut;
        line[len] = 0;
        ++n;
        s += len;
        while (*s == ' ')
            ++s;
    }
    int y = cy - n * step / 2;
    for (int i = 0; i < n; ++i, y += step)
        gs_draw_text(f, cx - gs_text_width(f, lines[i]) / 2, y, color, lines[i]);
}

/* ---- the base's defences (0x322a0): -1 the UFO destroyed ---- */

static int defences(gs_input *in, int base_loc, int ufo_loc)
{
    const int idx = loc(base_loc)[1];
    const uint8_t *b = base(idx);
    uint8_t *u = craft(loc(ufo_loc)[1]);
    int shots = 1;
    bool armed = false;
    for (int i = 0; i < 36; ++i) {
        const int t = (int8_t)b[0x16 + i];
        if (b[0x3a + i] || t >= 16 || t == -1)
            continue;
        if (t == F_GRAV_SHIELD)
            shots = 2;
        if (get16(facil(t) + 8))
            armed = true;
    }
    if (!armed)
        return 0;

    const uint8_t color = ink(0xdb);
    char s[64];
    gs_load_palette(1, gs_palette); /* GEODATA/PALETTES.DAT's 2nd (the original's 44bf0(2)) */
    gs_ui_back("GEOGRAPH/BACK04.SCR");
    gs_ui_palette(2); /* BACKPALS.DAT's 3rd */
    gs_ui_window(0, 0, 320, 200, 0xf7 + 2);
    base_name(idx, s, sizeof(s));
    gs_draw_text(&gs_big, 16, 6, color, s);
    gs_draw_text(&gs_big, 16 + gs_text_width(&gs_big, s), 6, color, gs_str(&gs_text, STR_IN_ATTACK));
    gs_ui_present(in);
    wait_retraces(in, 50);
    gs_draw_text(&gs_small, 16, 24, color, gs_str(&gs_text, STR_DEFENCES));
    gs_ui_present(in);
    wait_retraces(in, 50);

    uint8_t hp[2] = {0, 0};
    gs_org_read(0x62126 + (int8_t)u[0] * TYPE_SIZE, hp, 2);
    int y = 40, result = 0;
    for (int shot = 0; shot < shots && result != -1; ++shot) {
        if (shot == 1) {
            gs_draw_text(&gs_small, 16, y, color, gs_str(&gs_text, STR_GRAV_SHIELD));
            gs_ui_present(in);
            y += 8;
            wait_retraces(in, 50);
        }
        for (int i = 0; i < 36 && result != -1; ++i) {
            const int t = (int8_t)b[0x16 + i];
            if (b[0x3a + i] || t >= 16 || t == -1)
                continue;
            const uint8_t *f = facil(t);
            const int power = get16(f + 8);
            if (!power)
                continue;
            gs_draw_text(&gs_small, 16, y, color, gs_str(&gs_text, get16(f) > 0 ? get16(f) - 1 : 0));
            gs_ui_present(in);
            wait_retraces(in, 50);
            gs_draw_text(&gs_small, 150, y, color, gs_str(&gs_text, STR_FIRING));
            gs_ui_present(in);
            wait_retraces(in, 50);
            if (gs_rand(100) < f[0x0a]) {
                gs_draw_text(&gs_small, 220, y, color, gs_str(&gs_text, STR_HIT));
                gs_ui_present(in);
                wait_retraces(in, 50);
                const int damage = gs_rand(power) + power / 2;
                gs_put16(u + 0x0a, (unsigned)(get16(u + 0x0a) + damage));
                if (get16(u + 0x0a) > get16(hp)) {
                    y += 8;
                    gs_draw_text(&gs_small, 16, y, color, gs_str(&gs_text, STR_UFO_DESTROYED));
                    gs_ui_present(in);
                    wait_retraces(in, 20);
                    wait_retraces(in, 20);
                    result = -1;
                    break;
                }
            } else {
                gs_draw_text(&gs_small, 220, y, color, gs_str(&gs_text, STR_MISSED));
                gs_ui_present(in);
                wait_retraces(in, 50);
            }
            y += 8;
            if (y > 150) { /* a fresh page */
                gs_ui_window(0, 0, 320, 200, 0xdb + 2);
                y = 16;
                gs_ui_present(in);
            }
        }
    }
    wait_retraces(in, 50);
    gs_ui_button(100, 170, 120, 18, gs_str(&gs_text, STR_OK), 0xdb);
    wait_button(in, 100, 170, 120, 18);
    back_to_globe();
    return result == -1 ? -1 : get16(u + 0x0a);
}

/* a soldier fit for duty at the base, in it or in a craft at home (0x44190) */
static bool defended(int base_loc)
{
    for (int i = 0; i < SOLDIERS; ++i) {
        const uint8_t *s = soldier(i);
        if (get16(s) == -1 || get16(s + 2) != base_loc || get16(s + 0x0c))
            continue;
        const int at = get16(s + 4);
        if (at == -1 || (at >= 0 && at < LOCS && (craft(loc(at)[1])[0x64] & 1)))
            return true;
    }
    return false;
}

/* ---- a base lost (0x17010) ---- */

void gs_base_lost(int base_loc)
{
    uint8_t *e = loc(base_loc);
    const int idx = e[1];
    uint8_t *b = base(idx);
    e[0] = 0;
    b[0] = 0;
    b[0x120] |= 1;
    const int z = gs_ufo_zone(get16(e + 2), get16(e + 4));
    if (z >= 0 && z < 12)
        memset(gs_state[GS_F_XBASES].data + z * 4, 0, 4);
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *k = loc(l);
        if (k[0] == LOC_CRAFT && get16(craft(k[1]) + 0x1a) == base_loc) {
            k[0] = 0;
            craft(k[1])[0] = 0xff;
        }
    }
    for (int i = 0; i < SOLDIERS; ++i)
        if (get16(soldier(i)) != -1 && get16(soldier(i) + 2) == base_loc)
            gs_put16(soldier(i), 0xffff);
    memset(gs_state[GS_F_PROJECT].data + idx * PROJECT_SIZE, 0, PROJECT_SIZE);
    uint8_t *bp = gs_state[GS_F_BPROD].data + idx * BPROD_SIZE;
    memset(bp, 0, PRODUCTS * 4);
    for (int i = 0; i < PRODUCTS; ++i) {
        gs_put16(bp + 0x8c + i * 2, 0);
        gs_put16(bp + 0xd2 + i * 2, 0);
        gs_put16(bp + 0x118 + i * 2, 0);
    }
    for (int i = 0; i < TRANSFERS; ++i) {
        uint8_t *t = gs_state[GS_F_TRANSFER].data + i * TRANSFER_SIZE;
        if (!get16(t + 6) || t[1] != base_loc)
            continue;
        const int what = get16(t + 4);
        if (t[3] == 1 && what >= 0 && what < LOCS) { /* a craft: as the original, its */
            const int c = loc(what)[1];                /* record left of type 0 */
            loc(what)[0] = 0;
            craft(c)[0] = 0;
        }
        if (t[3] == 2 && what >= 0 && what < SOLDIERS)
            gs_put16(soldier(what), 0xffff);
        if (t[3] == 1 && what >= 0 && what < ASTORES) /* as the original */
            gs_state[GS_F_ASTORE].data[what * ASTORE_SIZE] = 0;
        gs_put16(t + 6, 0);
    }
    for (int i = 0; i < ASTORES; ++i) {
        uint8_t *a = gs_state[GS_F_ASTORE].data + i * ASTORE_SIZE;
        if (a[0] && a[2] == base_loc)
            a[0] = 0;
    }
}

bool gs_game_lost(void)
{
    if (!gs_state[GS_F_BASE].data)
        return false;
    for (int i = 0; i < BASES; ++i)
        if (!(base(i)[0x120] & 1))
            return false;
    return true;
}

/* "The aliens have destroyed the undefended base" (0x40b82) */
static void destroyed(gs_input *in, int base_loc)
{
    char s[24];
    gs_ui_back("GEOGRAPH/BACK15.SCR");
    gs_ui_palette(7); /* the original's 8th */
    gs_ui_window(32, 20, 256, 160, 0x86 + 2);
    text_block(&gs_big, 160, 240, 90, 16, ink(0x86), gs_str(&gs_text, STR_BASE_DESTROYED));
    base_name(loc(base_loc)[1], s, sizeof(s));
    gs_ui_text_center(&gs_big, 0, 320, 112, ink(0x86), s);
    gs_ui_button(100, 154, 120, 18, gs_str(&gs_text, STR_OK), 0x86);
    wait_button(in, 100, 154, 120, 18);
    back_to_globe();
}

/* the base defence's briefing (0x34bb6) */
static void briefing(gs_input *in, int idx)
{
    char s[24];
    const uint8_t color = ink(0x86);
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0); /* the original's 1st */
    gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
    gs_draw_text(&gs_big, 16, 24, color, gs_str(&gs_text, STR_BASE_DEFENCE));
    const char *label = gs_str(&gs_text, STR_BASE_LABEL);
    gs_draw_text(&gs_big, 16, 40, color, label);
    base_name(idx, s, sizeof(s));
    gs_draw_text(&gs_big, 16 + gs_text_width(&gs_big, label), 40, color, s);
    const char *t = gs_str(&gs_text, STR_DEFENCE_BRIEF);
    int y = 64;
    while (*t) { /* small text in lines of at most 288 pixels */
        char line[96];
        size_t len = 0, cut = 0;
        while (t[len] && len + 1 < sizeof(line)) {
            line[len] = t[len];
            line[len + 1] = 0;
            if (gs_text_width(&gs_small, line) > 288)
                break;
            if (t[len] == ' ')
                cut = len;
            ++len;
        }
        if (t[len] && cut)
            len = cut;
        line[len] = 0;
        gs_draw_text(&gs_small, 16, y, color, line);
        t += len;
        while (*t == ' ')
            ++t;
        y += 8;
    }
    gs_ui_button(100, 164, 120, 18, gs_str(&gs_text, STR_OK), 0x86);
    wait_button(in, 100, 164, 120, 18);
    back_to_globe();
}

int gs_base_attack(gs_input *in, int ufo_loc)
{
    uint8_t *e = loc(ufo_loc);
    uint8_t *u = craft(e[1]);
    const int base_loc = get16(u + 0x10);
    int r = GS_BASE_HELD;
    if (base_loc >= 0 && base_loc < LOCS && loc(base_loc)[0] == LOC_XBASE &&
        defences(in, base_loc, ufo_loc) != -1) {
        if (defended(base_loc)) {
            const int idx = loc(base_loc)[1];
            gs_music_play(GS_MUSIC_BASE_DEFENCE);
            if (gs_battle_base_defence(idx, ufo_loc)) {
                briefing(in, idx);
                r = GS_BASE_BATTLE;
            } else {
                puts("GEOSCAPE: the battle cannot be written to MISSDAT.");
                gs_music_play(GS_MUSIC_GEOSCAPE);
            }
        } else {
            destroyed(in, base_loc);
            gs_base_lost(base_loc);
            r = GS_BASE_LOST;
        }
    }
    e[0] = 0;
    u[0] = 0xff;
    return r;
}

/* ---- after a base's defence battle ---- */

/* the radars and the hyperwave decoder (0x205e0) */
static void radars(int idx)
{
    uint8_t *b = base(idx);
    int small = 0, large = 0, hyper = 0;
    for (int i = 0; i < 36; ++i) {
        if (b[0x3a + i])
            continue;
        if (b[0x16 + i] == F_SMALL_RADAR)
            small = 1;
        if (b[0x16 + i] == F_LARGE_RADAR)
            large = 2;
        if (b[0x16 + i] == F_HYPERWAVE)
            hyper = 1;
    }
    gs_put16(b + 0x12, (unsigned)(large * 10));
    gs_put16(b + 0x10, (unsigned)(small * 10 + large * 10));
    gs_put16(b + 0x14, (unsigned)(hyper * 100));
}

/* the facilities joined to an access lift (0x20e30): 36 passes of the
 * spread, a hangar's parts (16..19) under construction joined to its others */
static void joined(const uint8_t *b, int16_t *conn)
{
    /* conn[8 + r * 6 + c]: the original writes past the rows' ends */
    int16_t *at = conn + 8;
    for (int i = 0; i < 36; ++i)
        at[i] = b[0x16 + i] == F_LIFT;
    for (int pass = 0; pass < 36; ++pass)
        for (int r = 0; r < 6; ++r)
            for (int c = 0; c < 6; ++c) {
                const int i = r * 6 + c;
                if (!at[i])
                    continue;
                if (!b[0x3a + i]) {
                    if (r + 1 < 6 && b[0x16 + i + 6] != 0xff)
                        at[i + 6] = 1;
                    if (r - 1 >= 0 && b[0x16 + i - 6] != 0xff)
                        at[i - 6] = 1;
                    if (c + 1 < 6 && b[0x16 + i + 1] != 0xff)
                        at[i + 1] = 1;
                    if (c - 1 >= 0 && b[0x16 + i - 1] != 0xff)
                        at[i - 1] = 1;
                    continue;
                }
                const int t = (int8_t)b[0x16 + i];
                if (t == 16)
                    at[i + 1] = at[i + 6] = at[i + 7] = 1;
                if (t == 17)
                    at[i - 1] = at[i + 6] = at[i + 5] = 1;
                if (t == 18)
                    at[i + 1] = at[i - 6] = at[i - 5] = 1;
                if (t == 19)
                    at[i - 1] = at[i - 6] = at[i - 7] = 1;
            }
}

static bool any(const uint8_t *b, int type)
{
    for (int i = 0; i < 36; ++i)
        if (b[0x16 + i] == type)
            return true;
    return false;
}

static int built(const uint8_t *b, int type)
{
    int n = 0;
    for (int i = 0; i < 36; ++i)
        n += b[0x16 + i] == type && !b[0x3a + i];
    return n;
}

/* hangars less the crafts based, coming and being made (0x20160) */
static int hangars_free(int base_loc)
{
    const int idx = loc(base_loc)[1];
    int used = 0;
    for (int l = 0; l < LOCS; ++l)
        if (loc(l)[0] == LOC_CRAFT && get16(craft(loc(l)[1]) + 0x1a) == base_loc)
            ++used;
    for (int i = 0; i < TRANSFERS; ++i) {
        const uint8_t *t = gs_state[GS_F_TRANSFER].data + i * TRANSFER_SIZE;
        if (get16(t + 6) && t[3] == 1 && t[1] == base_loc)
            ++used;
    }
    const uint8_t *bp = gs_state[GS_F_BPROD].data + idx * BPROD_SIZE;
    for (int i = 0; i < PRODUCTS; ++i)
        if ((bp[i * 4] | bp[i * 4 + 1] | bp[i * 4 + 2] | bp[i * 4 + 3]) &&
            gs_state[GS_F_PRODUCT].data[i * PRODUCT_SIZE + 0x0e] >= 0xc8)
            used += get16(bp + 0xd2 + i * 2) - get16(bp + 0x118 + i * 2);
    return built(base(idx), F_HANGAR) - used;
}

/* the laboratories' room less the scientists at work (0x1a200) */
static int labs_free(int idx)
{
    const uint8_t *p = gs_state[GS_F_PROJECT].data + idx * PROJECT_SIZE;
    int used = 0;
    for (int i = 0; i < 96; ++i)
        used += p[0xc0 + i];
    return built(base(idx), F_LAB) * 50 - used;
}

/* the workshops' room less the engineers and the items' room (0x1b0b0) */
static int workshops_free(int idx)
{
    const uint8_t *bp = gs_state[GS_F_BPROD].data + idx * BPROD_SIZE;
    int used = 0;
    for (int i = 0; i < PRODUCTS; ++i) {
        const int n = get16(bp + 0x8c + i * 2);
        if (n)
            used += n + get16(gs_state[GS_F_PRODUCT].data + i * PRODUCT_SIZE + 6);
    }
    return built(base(idx), F_WORKSHOP) * 50 - used;
}

/* what the base left cannot hold goes (0x33ad0) */
static void trim(int base_loc, int idx)
{
    int deficit = hangars_free(base_loc);
    for (int pass = 0; deficit < 0 && pass < 3;) {
        bool gone = false;
        for (int l = 0; l < LOCS; ++l) {
            uint8_t *e = loc(l);
            if (e[0] != LOC_CRAFT)
                continue;
            uint8_t *p = craft(e[1]);
            if (get16(p + 0x1a) != base_loc)
                continue;
            if (e[0x0e]) { /* on its way here */
                e[0] = 0;
                p[0] = 0xff;
                ++deficit;
                gone = true;
            } else if (pass == 1 && (p[0x64] & 1)) { /* at home: its crew stays */
                e[0] = 0;
                p[0] = 0xff;
                ++deficit;
                gone = true;
                for (int i = 0; i < SOLDIERS; ++i)
                    if (get16(soldier(i)) != -1 && get16(soldier(i) + 4) == l)
                        gs_put16(soldier(i) + 4, 0xffff);
            } else if (pass == 2) { /* out: its crew with it */
                e[0] = 0;
                p[0] = 0xff;
                ++deficit;
                gone = true;
                for (int i = 0; i < SOLDIERS; ++i)
                    if (get16(soldier(i)) != -1 && get16(soldier(i) + 4) == l)
                        gs_put16(soldier(i), 0xffff);
            }
        }
        if (!gone)
            ++pass;
    }
    if (labs_free(idx) < 0)
        memset(gs_state[GS_F_PROJECT].data + idx * PROJECT_SIZE + 0xc0, 0, 96);
    if (workshops_free(idx) < 0)
        memset(gs_state[GS_F_BPROD].data + idx * BPROD_SIZE + 0x8c, 0, PRODUCTS * 2);
    if (!any(base(idx), F_PSI_LAB)) /* built or not, as the original */
        for (int i = 0; i < SOLDIERS; ++i)
            if (get16(soldier(i)) != -1 && get16(soldier(i) + 2) == base_loc)
                soldier(i)[0x40] = 0;
}

void gs_base_after_defence(int base_loc, const uint8_t *mission, bool held)
{
    const int z = gs_ufo_zone(get16(loc(base_loc) + 2), get16(loc(base_loc) + 4));
    if (z >= 0 && z < 12) /* the aliens look for it again */
        gs_put16(gs_state[GS_F_XBASES].data + z * 4, 0);
    if (!held) {
        gs_base_lost(base_loc);
        return;
    }
    const int idx = loc(base_loc)[1];
    uint8_t *b = base(idx);
    for (int i = 0; i < 36; ++i) { /* marked by TACTICAL (MISSION.DAT 0x50) */
        const int t = (int8_t)b[0x16 + i];
        if (t == -1 || b[0x3a + i] || !((t >= 2 && t <= 6) || (t >= 9 && t <= 15)))
            continue;
        if (!get16(mission + 0x50 + i * 2))
            b[0x16 + i] = 0xff;
    }
    int16_t conn[8 + 36 + 8];
    memset(conn, 0, sizeof(conn));
    joined(b, conn);
    for (int i = 0; i < 36; ++i)
        if (b[0x16 + i] != 0xff && !conn[8 + i])
            b[0x16 + i] = 0xff;
    trim(base_loc, idx);
    radars(idx);
}
