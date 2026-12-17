/*
 * Native GEOSCAPE: interceptions, as the original's GEOSCAPE.EXE runs them
 * (its code read; OpenXcom's DogfightState for the names).
 *
 * Up to 4 at once, each a record of INTER.DAT (142 bytes; 0x00 1 free,
 * 0x06 the craft's LOC entry, 0x08 the craft, 0x0A the UFO's LOC entry,
 * 0x0C 5 - the UFO's size, 0x0E the window open, 0x12/0x14 its place,
 * 0x16/0x18 the message and its time, 0x1A the attack (standoff,
 * cautious, standard, aggressive, disengage), 0x1C the distance, 0x1E the
 * distance wanted, 0x20 the closing speed, 0x24 the shots of the 2 weapons
 * (15 each), 0x60/0x62 the weapons, 0x64/0x66 their reloading, 0x68 a hit
 * on the UFO, 0x6A the UFO going down, 0x6C its shot, 0x6E the craft lost,
 * 0x70 the UFO's picture shown, 0x72/0x74 the craft's and the UFO's types;
 * the original's pointers at 0x76.. are not kept).
 *
 * A craft reaching the UFO it follows, faster than it and in the air,
 * starts one: the geoscape stands while a window is open (minimised, its
 * craft's icon on the left, the interception stands too). Each frame (2
 * retraces, as the original's loop waits them at 0x2f12a before each
 * pass, its drawing's own time not counted) the shots fly (missiles and
 * shells 16 or 24 a frame, beams at once), the weapons fire within range
 * at the attack's rate, the distance follows the one wanted (its speed
 * -2..4), the UFO fires within its range, breaks off after its time
 * (shorter with the difficulty) when faster. A hit: (accuracy/2) / size * 3
 * + accuracy/2 in %, (damage + 0..damage) / 2; the UFO destroyed at its
 * damage capacity, down at half (a crash site on land). The UFO's shot:
 * 60%, 0..its power; the craft breaks off at half, is lost at its damage
 * capacity. X-COM's score (XCOM.DAT): the UFO's, half for a crash, the
 * craft's (negative) when lost. A UFO brought down may end its mission
 * (60% less 4% a difficulty step), half the times to start again in
 * another zone.
 *
 * Drawn from GEODATA/INTERWIN.DAT (the window 160x96, its top, the UFOs'
 * pictures, its bottom), GEOGRAPH/INTICON.PCK (craft icons, weapons) and
 * the UFO and shot shapes of GEOSCAPE.ORG, on the radar's colours 0x70..
 * 0x7F that turn each frame, as the original does.
 *
 * The sounds as the original's (gs_sound.c): a weapon's as it fires, a hit
 * on either side, the UFO's end, the craft's.
 * No hyperwave decoder's message here: the original has it only in the
 * "UFO seen" window (gs_craft.c).
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SLOTS = 4, SLOT_SIZE = 142, LOC_SIZE = 20, CRAFT_SIZE = 104, TYPE_SIZE = 28,
    TYPES = 13, WEAPONS = 6, WEAPON_SIZE = 18, LOCS = 50, CRAFTS = 50, BASE_SIZE = 292,
    WIN_W = 160, WIN_H = 96, SPRITE = 169, SPRITES = 9,
    LOC_UFO = 1, LOC_CRAFT = 2, LOC_CRASH = 5,
    RADAR = 0x70,
};

/* GEOSCAPE.ORG's tables */
static uint8_t types[TYPE_SIZE * TYPES];       /* name, score, ?, speed, .., damage, size,
                                                  fire rate, escape time, range, power */
static uint8_t weapons[WEAPON_SIZE * WEAPONS]; /* name, range, accuracy, damage, ... */
static uint8_t ufo_shapes[SPRITE * SPRITES];
static uint8_t shot_shapes[18 * WEAPONS];
static int16_t shot_speed[4], reload[24], messages[14];
static bool loaded;

static uint8_t *interwin, *icons;
static size_t icons_size;
static uint16_t icon_offsets[32];
static int icon_count;

static int radar_cycle = 0x7f;
static int month;
static unsigned frame_count;
static bool blink;

static int16_t get16(const uint8_t *p) { return (int16_t)gs_le16(p); }
static void put16(uint8_t *p, int v) { gs_put16(p, (unsigned)(uint16_t)v); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }
static uint8_t *slot(int i) { return gs_state[GS_F_INTER].data + i * SLOT_SIZE; }
static const uint8_t *type_of(int t) { return types + (t >= 0 && t < TYPES ? t : 0) * TYPE_SIZE; }
static const uint8_t *weapon(int w) { return weapons + (w >= 0 && w < WEAPONS ? w : 0) * WEAPON_SIZE; }

/* the slot's craft and UFO records */
static uint8_t *s_craft(const uint8_t *s) { return craft(loc(get16(s + 6))[1]); }
static uint8_t *s_ufo(const uint8_t *s) { return craft(loc(get16(s + 0x0a))[1]); }

bool gs_dogfight_init(void)
{
    if (!gs_state_loaded() || gs_state[GS_F_INTER].size < SLOTS * SLOT_SIZE)
        return false;
    if (!loaded) {
        int16_t numbers[27];
        loaded = gs_org_dogfight(types, weapons, ufo_shapes, shot_shapes, numbers, messages);
        if (!loaded)
            return false;
        memcpy(shot_speed, numbers, sizeof(shot_speed));
        memcpy(reload, numbers + 3, sizeof(reload));
    }
    return true;
}

static bool load_pictures(void)
{
    if (interwin && icons)
        return true;
    size_t size = 0;
    interwin = gs_load_file("GEODATA/INTERWIN.DAT", &size);
    if (interwin && size < 0x5780 + 8 * 52 * WIN_W) {
        free(interwin);
        interwin = NULL;
    }
    icons = gs_load_file("GEOGRAPH/INTICON.PCK", &icons_size);
    uint8_t *tab = gs_load_file("GEOGRAPH/INTICON.TAB", &size);
    icon_count = 0;
    for (size_t i = 0; tab && i + 1 < size && icon_count < 32; i += 2)
        icon_offsets[icon_count++] = gs_le16u(tab + i);
    free(tab);
    return interwin && icons;
}

int gs_dogfight_count(void)
{
    if (!gs_state_loaded() || gs_state[GS_F_INTER].size < SLOTS * SLOT_SIZE)
        return 0;
    int n = 0;
    for (int i = 0; i < SLOTS; ++i)
        n += !get16(slot(i));
    return n;
}

static int open_count(void)
{
    int n = 0;
    for (int i = 0; i < SLOTS; ++i)
        n += !get16(slot(i)) && get16(slot(i) + 0x0e) == 1;
    return n;
}

/* the crafts following UFO u home, as the original sends them */
static void followers_home(int u)
{
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *e = loc(l);
        if (e[0] != LOC_CRAFT || e[1] >= CRAFTS)
            continue;
        uint8_t *p = craft(e[1]);
        if (p[4] != 1 || get16(p + 0x10) != u)
            continue;
        put16(p + 0x0e, get16(type_of(p[0]) + 6));
        e[0x10] |= 2;
        put16(p + 0x10, get16(p + 0x1a));
    }
}

static void end_slot(uint8_t *s)
{
    put16(s, 1);
    put16(s_craft(s) + 0x12, -1);
}

/* -------------------------------------------------------------- engage */

int gs_dogfight_engage(int craft_loc, int ufo_loc)
{
    if (!gs_dogfight_init())
        return -1;
    uint8_t *p = craft(loc(craft_loc)[1]), *u = craft(loc(ufo_loc)[1]);
    int free_slot = -1;
    for (int i = 0; i < SLOTS && free_slot < 0; ++i)
        if (get16(slot(i)) == 1)
            free_slot = i;
    if (free_slot < 0 || get16(p + 0x0e) <= get16(u + 0x0e) || !get16(p + 0x0c))
        return -1;
    uint8_t *s = slot(free_slot);
    bool engaged = false;
    for (int i = 0; i < SLOTS; ++i)
        if (i != free_slot && !get16(slot(i)) && get16(slot(i) + 0x0a) == ufo_loc)
            engaged = true;
    memset(s, 0, SLOT_SIZE);
    put16(s + 0x02, p[0]);
    put16(s + 0x04, get16(loc(craft_loc) + 0x0a));
    put16(s + 0x06, craft_loc);
    put16(s + 0x08, loc(craft_loc)[1]);
    put16(s + 0x0a, ufo_loc);
    put16(s + 0x0c, 5 - get16(type_of(u[0]) + 0x0e));
    put16(s + 0x0e, 1);
    put16(s + 0x16, 1);
    put16(s + 0x18, 50);
    put16(s + 0x1c, 640);
    put16(s + 0x1e, 560);
    put16(s + 0x22, get16(p + 0x0e));
    put16(s + 0x60, (int8_t)p[1]);
    put16(s + 0x62, (int8_t)p[5]);
    put16(s + 0x72, p[0]);
    put16(s + 0x74, u[0]);
    if (!engaged) {
        const int escape = get16(type_of(u[0]) + 0x12);
        put16(u + 0x26, 0);
        put16(u + 0x28, escape - gs_difficulty() * 30 + gs_rand((uint16_t)escape));
    }
    put16(p + 0x12, free_slot);
    if (get16(type_of(p[0]) + 6) >= get16(u + 0x0e))
        put16(p + 0x0e, get16(u + 0x0e));
    return free_slot;
}

/* ------------------------------------------------------------ the fight */

/* the craft's shot w reaching the UFO */
static void craft_hits(uint8_t *s, int w)
{
    const uint8_t *wr = weapon(get16(s + 0x60 + w * 2));
    const int accuracy = get16(wr + 4) / 2;
    uint8_t *u = s_ufo(s);
    const uint8_t *ut = type_of(u[0]);
    if (get16(s + 0x6a))
        return;
    const int size = 5 - get16(s + 0x0c);
    const int chance = (int16_t)(accuracy / (size ? size : 1)) * 3 + accuracy;
    if (gs_rand(100) >= chance)
        return;
    int sound = GS_SND_UFO_HIT;
    const int damage = get16(wr + 6);
    put16(s + 0x16, 6);
    put16(s + 0x18, 50);
    put16(s + 0x68, 4);
    put16(u + 0x0a, get16(u + 0x0a) + (int16_t)((damage + gs_rand((uint16_t)damage)) / 2));
    const int score = get16(ut + 2), u_loc = get16(s + 0x0a);
    int down = 0;
    if (get16(u + 0x0a) >= get16(ut + 0x0c)) { /* destroyed */
        down = 0x58 + get16(s + 0x0c) * 2;
        sound = GS_SND_UFO_DOWN;
        put16(s + 0x16, 7);
        put16(s + 0x18, 50);
        gs_xcom_score(get16(loc(u_loc) + 2), get16(loc(u_loc) + 4), score, month);
        loc(u_loc)[0] = 0;
        u[0] = 0xff;
        followers_home(u_loc);
    } else if (get16(u + 0x0a) > get16(ut + 0x0c) / 2) { /* coming down */
        down = 0x58 + get16(s + 0x0c) * 2;
        sound = GS_SND_UFO_DOWN;
        put16(s + 0x16, 8);
        put16(s + 0x18, 50);
        gs_xcom_score(get16(loc(u_loc) + 2), get16(loc(u_loc) + 4), score / 2, month);
    }
    if (down)
        for (int i = 0; i < SLOTS; ++i)
            if (get16(slot(i) + 0x0a) == u_loc) {
                put16(slot(i) + 0x68, 8);
                put16(slot(i) + 0x6a, down);
            }
    gs_sound_play(sound);
}

/* the UFO's shot at the craft */
static void ufo_fires(uint8_t *s)
{
    uint8_t *p = s_craft(s), *u = s_ufo(s);
    const uint8_t *ct = type_of(p[0]);
    put16(s + 0x16, 10);
    put16(s + 0x18, 50);
    if (gs_rand(100) <= 40)
        return;
    const int damage = gs_rand((uint16_t)get16(type_of(u[0]) + 0x16));
    if (!damage) { /* a hit for nothing still sounds (0x30c18) */
        gs_sound_play(GS_SND_CRAFT_HIT);
        return;
    }
    put16(p + 0x0a, get16(p + 0x0a) + damage);
    put16(s + 0x16, 11);
    if (get16(p + 0x0a) > get16(ct + 0x0c) / 2 && get16(s + 0x1a) <= 2)
        put16(s + 0x1a, 0);
    if (get16(p + 0x0a) <= get16(ct + 0x0c)) {
        gs_sound_play(GS_SND_CRAFT_HIT);
        return;
    }
    /* lost */
    const int l = get16(s + 6);
    put16(p + 0x0a, get16(ct + 0x0c));
    put16(s + 0x1a, 0);
    put16(s + 0x6e, 80);
    put16(s + 0x16, 12);
    loc(l)[0] = 0;
    p[0] = 0xff;
    gs_xcom_score(get16(loc(get16(s + 0x0a)) + 2), get16(loc(get16(s + 0x0a)) + 4),
                  get16(ct + 2), month);
    gs_sound_play(GS_SND_CRAFT_LOST);
}

static int attack_distance(uint8_t *s)
{
    const uint8_t *p = s_craft(s);
    int r[2];
    for (int w = 0; w < 2; ++w) {
        r[w] = 560;
        const int t = get16(s + 0x60 + w * 2);
        if (t != -1 && get16(p + (w ? 6 : 2)))
            r[w] = get16(weapon(t) + 2) * 8;
    }
    switch (get16(s + 0x1a)) {
    case 0:
        return 560;
    case 1: { /* cautious: the longer range */
        int d = r[0];
        if (d == 560 || r[1] > r[0])
            d = r[1];
        if (r[1] == 560)
            d = r[0];
        return d;
    }
    case 2:
        return r[0] < r[1] ? r[0] : r[1];
    case 3:
        return 64;
    case 4:
        return 632;
    default:
        return get16(s + 0x1e);
    }
}

static void tick(uint8_t *s, int index, int ufo_turn)
{
    uint8_t *p = s_craft(s), *u = s_ufo(s);
    const uint8_t *ut = type_of(u[0]), *ct = type_of(p[0]);

    /* the shots */
    for (int w = 0; w < 2; ++w) {
        const int t = get16(s + 0x60 + w * 2);
        const uint8_t *wr = weapon(t);
        for (int i = 0; i < 15; ++i) {
            uint8_t *q = s + 0x24 + (w * 15 + i) * 2;
            int v = get16(q);
            if (!v)
                continue;
            if (t < 4) {
                v = (int16_t)(v + shot_speed[t < 0 ? 0 : t] + get16(s + 0x20));
                if (v >= get16(s + 0x1c)) {
                    craft_hits(s, w);
                    v = 0;
                }
                if (v >= get16(wr + 2) * 8)
                    v = 0;
            } else {
                if (v == 16)
                    craft_hits(s, w);
                v /= 2;
            }
            put16(q, v);
        }
    }
    if (get16(s + 0x64))
        put16(s + 0x64, get16(s + 0x64) - 1);
    if (get16(s + 0x66))
        put16(s + 0x66, get16(s + 0x66) - 1);

    /* firing */
    const int mode = get16(s + 0x1a);
    if (!get16(s + 0x6a) && !get16(s + 0x6e) && mode > 0 && mode < 4)
        for (int w = 0; w < 2; ++w) {
            const int t = get16(s + 0x60 + w * 2);
            if (t == -1 || get16(s + 0x1c) / 8 > get16(weapon(t) + 2) || get16(s + 0x64 + w * 2))
                continue;
            uint8_t *ammo = p + (w ? 6 : 2);
            if (!get16(ammo))
                continue;
            for (int i = 0; i < 15; ++i) {
                uint8_t *q = s + 0x24 + (w * 15 + i) * 2;
                if (get16(q))
                    continue;
                put16(ammo, get16(ammo) - 1);
                gs_sound_play(GS_SND_WEAPON + t);
                put16(q, t < 4 ? 1 : 16);
                put16(s + 0x64 + w * 2, reload[t * 3 + mode]);
                break;
            }
        }

    /* the distance */
    int speed = get16(s + 0x20);
    if (!get16(u + 0x28)) { /* the UFO breaks off */
        put16(p + 0x0e, get16(ct + 6));
        if (get16(ct + 6) > get16(u + 0x0e))
            put16(p + 0x0e, get16(u + 0x0e));
        if (get16(u + 0x0e) > get16(p + 0x0e))
            speed = 8;
    }
    const int dist = (int16_t)(get16(s + 0x1c) + speed);
    const int want = get16(s + 0x1e);
    put16(s + 0x1c, dist);
    if (dist < want) {
        if (get16(s + 0x20) * 8 > want - dist) {
            put16(s + 0x20, get16(s + 0x20) - 1);
        } else {
            put16(s + 0x20, get16(s + 0x20) + 1);
            if (get16(s + 0x20) > 4)
                put16(s + 0x20, 4);
        }
    } else if (dist > want) {
        if (get16(s + 0x20) * 8 >= want - dist) {
            put16(s + 0x20, get16(s + 0x20) - 1);
            if (get16(s + 0x20) < -2)
                put16(s + 0x20, -2);
        } else {
            put16(s + 0x20, get16(s + 0x20) + 1);
            if (!get16(s + 0x20))
                put16(s + 0x20, -1);
        }
    } else {
        put16(s + 0x20, 0);
    }
    put16(s + 0x1e, attack_distance(s));

    /* disengaging */
    if (get16(s + 0x68)) {
        put16(s + 0x68, get16(s + 0x68) - 1);
    } else if (get16(s + 0x1a) == 4 && get16(s + 0x1c) >= 592 && !get16(s + 0x6a)) {
        end_slot(s);
        gs_craft_go_home(get16(s + 6));
        return;
    }
    if (!get16(u + 0x28) && get16(s + 0x1c) > 960 && !get16(s + 0x6a)) {
        end_slot(s); /* the UFO away */
        return;
    }

    /* the UFO's timers, once a frame for all its interceptions */
    if (!(u[0x64] & 0x20)) {
        if (get16(u + 0x26))
            put16(u + 0x26, get16(u + 0x26) - 1);
        u[0x64] |= 0x20;
        if (get16(u + 0x28) && !get16(s + 0x6e) && !get16(s + 0x6a)) {
            put16(u + 0x28, get16(u + 0x28) - 1);
            if (!get16(u + 0x28)) {
                put16(u + 0x0e, get16(ut + 6));
                if (get16(ct + 6) < get16(ut + 6)) {
                    put16(s + 0x16, 13);
                    put16(s + 0x18, 50);
                }
            }
        }
    }
    if (get16(s + 0x6c))
        put16(s + 0x6c, get16(s + 0x6c) / 2);
    if (get16(s + 0x1c) <= get16(ut + 0x14) && !get16(u + 0x26) && !get16(s + 0x6a) &&
        !get16(s + 0x6e) && index == ufo_turn) {
        const int rate = get16(ut + 0x10) - gs_difficulty() * 2;
        put16(s + 0x6c, 16);
        put16(u + 0x26, rate + gs_rand((uint16_t)rate));
        ufo_fires(s);
    }
}

/* the ends: a UFO down (a crash site on land), the craft lost */
static void ends(void)
{
    for (int i = 0; i < SLOTS; ++i) {
        uint8_t *s = slot(i);
        if (get16(s))
            continue;
        if (get16(s + 0x6a)) {
            put16(s + 0x6a, get16(s + 0x6a) - 1);
            if (!get16(s + 0x6a)) {
                const int u_loc = get16(s + 0x0a);
                uint8_t *e = loc(u_loc), *u = craft(e[1]);
                end_slot(s);
                if (e[0] == LOC_UFO && e[1] < CRAFTS &&
                    get16(u + 0x0a) < get16(type_of(u[0]) + 0x0c)) {
                    if (!gs_globe_on_land(get16(e + 2), get16(e + 4))) { /* into the sea */
                        e[0] = 0;
                        u[0] = 0xff;
                        followers_home(u_loc);
                    } else {
                        e[0] = LOC_CRASH;
                        put16(e + 6, 24 + gs_rand(72));
                        e[0x10] &= (uint8_t)~2;
                        put16(u + 0x0c, 0);
                        put16(u + 0x0e, 0);
                    }
                }
                gs_mission_after_battle(u, s_craft(s));
            }
        }
        if (get16(s + 0x6e)) {
            put16(s + 0x6e, get16(s + 0x6e) - 1);
            if (!get16(s + 0x6e) && !get16(s + 0x6a))
                end_slot(s); /* the craft is gone */
        }
    }
}

/* ------------------------------------------------------------- drawing */

/* the radar's colours: a shape's value taken from the background, as the
 * original reckons it against the turning colour */
static uint8_t radar(uint8_t c, uint8_t v)
{
    if (c < RADAR || c >= 0x80)
        return c;
    const uint8_t cyc = (uint8_t)radar_cycle;
    uint8_t n = (uint8_t)(c - v);
    if (c < cyc) {
        if (n >= RADAR)
            return n;
        n = (uint8_t)(n + 0x10);
        if (n >= cyc)
            return n;
    } else if (n >= cyc) {
        return n;
    }
    const uint8_t m = (uint8_t)(RADAR - (uint8_t)(cyc - n));
    return m >= 0x6b ? m : 0x6b;
}

static void put_px(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

static void radar_px(int x, int y, uint8_t v)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = radar(gs_fb[y * GS_W + x], v);
}

/* a PCK picture of INTICON, 32 wide */
static void icon(int n, int x, int y)
{
    if (n < 0 || n >= icon_count || icon_offsets[n] >= icons_size)
        return;
    const uint8_t *p = icons + icon_offsets[n], *end = icons + icons_size;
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

static void number(int v, int x, int y, uint8_t color)
{
    gs_ui_number(&gs_small, x, y, color, v); /* 0x38f90 */
}

static void copy_rows(const uint8_t *src, int x, int y, int rows)
{
    for (int r = 0; r < rows; ++r)
        for (int i = 0; i < WIN_W; ++i)
            put_px(x + i, y + r, src[r * WIN_W + i]);
}

/* the weapon's range on the scale, from (x, y): 3 across, up or down to
 * its range, dotted towards the middle */
static void range_mark(int x, int y, int dir, int range)
{
    for (int i = 0; i < 3; ++i)
        put_px(x + i * dir, y, 0x5c);
    x += 2 * dir;
    const int steps = range < 17 ? 17 - range : range - 17;
    const int dy = range < 17 ? 1 : -1;
    for (int i = 0; i < steps; ++i) {
        y += dy;
        put_px(x, y, 0x5c);
    }
    for (int i = 1; i <= 9; ++i)
        put_px(x + 2 * i * dir, y, 0x5c);
}

static void draw_window(uint8_t *s, int count, int visible)
{
    static const int16_t places[5][4][2] = {
        {{0, 0}}, {{52, 80}}, {{0, 80}, {104, 80}}, {{0, 80}, {104, 0}, {104, 160}},
        {{0, 0}, {0, 160}, {104, 0}, {104, 160}},
    };
    if (count > 4)
        count = 4;
    const int wy = places[count][visible & 3][0], wx = places[count][visible & 3][1];
    put16(s + 0x12, wy);
    put16(s + 0x14, wx);
    const uint8_t *p = s_craft(s);

    if (get16(s + 0x70)) { /* the UFO's picture */
        const int t = get16(s + 0x74) - 5;
        copy_rows(interwin + 0x3c00, wx, wy, 15);
        copy_rows(interwin + 0x5780 + (t < 0 ? 0 : t) * 52 * WIN_W, wx, wy + 15, 52);
        copy_rows(interwin + 0x4560, wx, wy + 67, 29);
    } else {
        copy_rows(interwin, wx, wy, WIN_H);
        /* the attack's button lit */
        static const uint8_t buttons[6][4] = {
            {4, 19, 83, 119}, {4, 19, 120, 156}, {20, 35, 83, 119}, {20, 35, 120, 156},
            {36, 51, 120, 156}, {52, 69, 120, 156},
        };
        const int m = get16(s + 0x1a);
        if (m >= 0 && m < 5)
            for (int y = buttons[m][0]; y < buttons[m][1]; ++y)
                for (int x = buttons[m][2]; x < buttons[m][3]; ++x)
                    gs_fb[(wy + y) * GS_W + wx + x] =
                        (uint8_t)(0xa8 - gs_fb[(wy + y) * GS_W + wx + x]);

        /* the UFO */
        const int down = get16(s + 0x6a), dist = get16(s + 0x1c);
        int shape = -1;
        if (down > 80)
            shape = (down - 80) / 2;
        else if (!down)
            shape = get16(s + 0x0c) + get16(s + 0x68);
        if (shape >= 0 && shape < SPRITES && dist < 648) {
            const int y0 = wy + 3 + (592 - dist) / 8 - 6, x0 = wx + 35;
            const uint8_t mult = get16(s + 0x68) ? 2 : 1;
            const uint8_t *sp = ufo_shapes + shape * SPRITE;
            for (int r = 0; r < 13; ++r)
                for (int c = 0; c < 13; ++c)
                    if (sp[r * 13 + c])
                        radar_px(x0 + c, y0 + r, (uint8_t)(sp[r * 13 + c] * mult));
        }
        number(dist, wx + 0x74, wy + 0x48, 0x5a);

        /* the weapons, their ammunition and ranges */
        for (int w = 0; w < 2; ++w) {
            const int t = get16(s + 0x60 + w * 2);
            if (t == -1)
                continue;
            const int x = wx + (w ? 0x40 : 4);
            icon(t + 5, x, wy + 0x34);
            number(get16(p + (w ? 6 : 2)), x, wy + 0x34 + 18, 0x5a);
            range_mark(w ? wx + 63 : wx + 19, wy + 60, w ? -1 : 1, get16(weapon(t) + 2));
        }

        /* the shots in flight */
        for (int w = 0; w < 2; ++w) {
            const int t = get16(s + 0x60 + w * 2);
            for (int i = 0; i < 15; ++i) {
                const int v = get16(s + 0x24 + (w * 15 + i) * 2);
                if (!v)
                    continue;
                const int x = wx + 0x28 + w * 2;
                if (t > 3) {
                    for (int k = 0; k < dist / 8; ++k)
                        radar_px(x, wy + 0x4c - k, (uint8_t)v);
                } else if (t >= 0) {
                    const int y = wy + 0x4a - v / 8;
                    const uint8_t *sh = shot_shapes + t * 18;
                    for (int r = 0; r < 6; ++r)
                        for (int c = 0; c < 3; ++c)
                            radar_px(x - 1 + c, y - 1 + r, sh[r * 3 + c]);
                }
            }
        }
        if (get16(s + 0x6c)) /* the UFO's shot */
            for (int k = 0; k < dist / 8; ++k)
                radar_px(wx + 0x29, wy + 0x4c - k, (uint8_t)get16(s + 0x6c));

        /* the craft, its damage */
        icon(11 + get16(s + 0x72), wx + 0x5d, wy + 0x28);
        const int hp = get16(type_of(p[0]) + 0x0c);
        const int rows = p[0] != 0xff && hp ? get16(p + 0x0a) * 25 / hp : 0;
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < 27; ++c) {
                uint8_t *q = &gs_fb[(wy + 0x28 + r) * GS_W + wx + 0x58 + c];
                if (*q != 0x5f)
                    *q = (uint8_t)(0x0d + blink);
            }
    }
    /* the message */
    const int msg = get16(s + 0x16);
    if (msg > 0 && msg < 14) {
        gs_draw_text(&gs_small, wx + 4, wy + 0x55, 0x5a, gs_str(&gs_text, messages[msg] - 1));
        put16(s + 0x18, get16(s + 0x18) - 1);
        if (!get16(s + 0x18))
            put16(s + 0x16, 0);
    }
}

/* the minimised interceptions: their crafts' icons on the left */
void gs_dogfight_icons(void)
{
    if (!gs_dogfight_count() || !load_pictures())
        return;
    for (int i = 0; i < SLOTS; ++i) {
        const uint8_t *s = slot(i);
        if (get16(s) || get16(s + 0x0e))
            continue;
        icon(get16(s + 2), 4, 4 + 24 * i);
        number(get16(s + 4), 4 + 17, 4 + 24 * i + 6, 0x52);
    }
}

/* the radar's colours turn: 0x71.. down to 0x70, the first last */
static void turn_radar(void)
{
    uint8_t first[3];
    memcpy(first, gs_palette + RADAR * 3, 3);
    memmove(gs_palette + RADAR * 3, gs_palette + (RADAR + 1) * 3, 15 * 3);
    memcpy(gs_palette + (RADAR + 15) * 3, first, 3);
    plat_set_palette(gs_palette + RADAR * 3, RADAR, 16);
    if (--radar_cycle < RADAR)
        radar_cycle = 0x7f;
}

/* ---------------------------------------------------------------- input */

static bool click(int x, int y)
{
    static const uint8_t buttons[7][4] = {
        {0, 12, 0, 12}, {4, 19, 83, 119}, {4, 19, 120, 156}, {20, 35, 83, 119},
        {20, 35, 120, 156}, {36, 51, 120, 156}, {52, 69, 120, 156},
    };
    for (int i = 0; i < SLOTS; ++i) {
        uint8_t *s = slot(i);
        if (get16(s))
            continue;
        if (!get16(s + 0x0e)) { /* its icon */
            if (y >= 24 * i + 4 && y < 24 * i + 24 && x >= 4 && x < 36) {
                put16(s + 0x0e, 1);
                return true;
            }
            continue;
        }
        if (get16(s + 0x6e))
            continue;
        const int wy = get16(s + 0x12), wx = get16(s + 0x14);
        if (y < wy || y >= wy + WIN_H || x < wx || x >= wx + WIN_W)
            continue;
        if (get16(s + 0x70)) {
            put16(s + 0x70, 0);
            continue;
        }
        int b = 0;
        while (b < 7 && !(y >= wy + buttons[b][0] && y < wy + buttons[b][1] &&
                          x >= wx + buttons[b][2] && x < wx + buttons[b][3]))
            ++b;
        if (b == 0) {
            if (!get16(s + 0x6a) && !get16(s + 0x6e)) {
                if (get16(s + 0x1c) >= 560) {
                    put16(s + 0x0e, 0);
                } else {
                    put16(s + 0x16, 9);
                    put16(s + 0x18, 50);
                }
            }
        } else if (b <= 5) {
            put16(s + 0x1a, b - 1);
            put16(s + 0x18, 50);
            put16(s + 0x16, b);
        } else if (b == 6) {
            put16(s + 0x70, 1);
        }
    }
    return false;
}

bool gs_dogfight_click(int x, int y)
{
    return gs_dogfight_count() && click(x, y);
}

bool gs_dogfight_open(void)
{
    return gs_dogfight_count() && open_count();
}

/* while an interception's window is open: the original's loop, the
 * geoscape standing; false when none is left */
bool gs_dogfight_run(gs_input *in, const uint8_t *backdrop, int this_month)
{
    month = this_month;
    if (!gs_dogfight_count())
        return false;
    if (!load_pictures())
        return true;
    unsigned prev = in->buttons;
    uint32_t start = plat_ms(), frames = 0, next = start;
    int turn = 0;
    while (open_count() && plat_running()) {
        plat_poll(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        if (clicked & GS_MOUSE_LEFT)
            click(in->mouse_x, in->mouse_y);
        if ((int32_t)(plat_ms() - next) < 0) { /* not yet: the screen as it is */
            gs_ui_present(in);
            continue;
        }
        next = start + ++frames * 2000 / 70; /* 2 retraces at 70 Hz */
        if ((int32_t)(plat_ms() - next) > 500) {
            start = next = plat_ms();
            frames = 0;
        }

        const int count = gs_dogfight_count();
        if (++turn > 3)
            turn = 0;
        for (int i = 0; i < SLOTS; ++i)
            if (!get16(slot(i)) && get16(slot(i) + 0x0e) == 1)
                s_ufo(slot(i))[0x64] &= (uint8_t)~0x20;
        memcpy(gs_fb, backdrop, GS_W * GS_H);
        int visible = 0, index = 0;
        for (int i = 0; i < SLOTS; ++i) {
            uint8_t *s = slot(i);
            if (get16(s))
                continue;
            if (!get16(s + 0x0e))
                continue;
            draw_window(s, count, visible++);
            tick(s, index++, turn);
        }
        ends();
        gs_dogfight_icons();
        if (++frame_count % 6 == 0)
            blink = !blink;
        turn_radar();
        gs_ui_present(in);
    }
    return gs_dogfight_count() > 0;
}
