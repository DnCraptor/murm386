/*
 * Native TACTICAL: shooting, as the original.
 *
 * A hand's button (0x33d20): an artifact not researched only names itself
 * (message 10); else its actions (0x34260) in a menu (state 4, 0x33de0):
 * without a hand's item or a kind's own weapon a throw (the throwing
 * accuracy, a quarter of the time units); a grenade's priming, a blaster
 * launcher's, the medikit's, the motion scanner's, the psi-amp's two, the
 * mind probe's; a firearm's auto, snap and aimed shots (OBDATA 0x23..0x25
 * percents of the time units, 0x20..0x22 of the unit's accuracy: 0x34c90,
 * the firing accuracy, 115% kneeling, 80% a two-handed one with both hands
 * full, by the health (25 health / its most + 75) less 10 a fatal wound of
 * the head and the arm (both for a two-handed), 10 at least); the stun
 * rod's hit; a kind's own weapon (0x73e6e: 20 bytes, its damage type and
 * power, then snap, auto and aimed, accuracy and time) its shots. The
 * boxes (0x34d70) 40 rows apart up from the bottom, 8 rings (0x73470), the
 * one under the mouse filled 0Bh, else 0Eh; their names (0x73488), the
 * accuracy and the time units in the big letters.
 *
 * Aiming (state 3, the snap and aimed shots; 5 the auto, three in turn at
 * the one place): turned to the place (its time units), the shot's start
 * 4 voxels below the top of the unit by its facing (0x231a0); the place
 * aimed at (0x44a10): a unit's middle, its height's 5 points then the 4
 * round it by its LOFT's radius, the first a line (0x26fc0 tried) hits it;
 * else an object's, a wall's or the floor's voxels (0x451e0, 0x44f40,
 * 0x45090, 0x44ed0) the line hits; none: message 7. Missed by the
 * accuracy (0x23650): the longer way's spread by a random 0..100 against
 * the accuracy, about the place aimed at.
 *
 * The line (0x26fc0): voxels 16 a tile across, 24 a level down from the
 * top (0x2dd00 across, 0x49b90 down); in each tile after the first its
 * unit (in the battle, a level up or down by its height on the tile) hit
 * where its LOFT (GEODATA/LOFTEMPS.DAT, 0x30 of the unit) holds the voxel
 * between its bottom and its top (the head, the body, the legs by the
 * tenths of its height); a part of the tile (MCD 0x08: 12 LOFTs from the
 * bottom) hit then instead. The shot flies on to a hit or off the map:
 * drawn (0x27ac0) as its trail of 3 x 3 dots (0x749b2 by the weapon's
 * 0x73ade, the dots 0x74865) and their shadows on the floor, each 4 steps
 * (0x73e60) a picture, the view following; then SMOKE.PCK's hit (10
 * pictures from 16 + 10 by the weapon).
 *
 * A unit hit (0x23ba0): from its side by its facing (0x233c0), its armour
 * there; the damage 0..2 x the power (high explosive 1/2..3/2 x) by its
 * type against the unit's kind (0x74740), above the armour: the armour
 * worn down by a tenth and 1; stun added, or the health less, a quarter
 * at random as stun, the morale less (0x3b of it, by X-COM's best rank,
 * 0x38100), X-COM's a fatal wound at random where hit; dead (0x24110: its
 * items to the floor, its corpse, the morale of its side less and of the
 * others more, 0x378e0) or unconscious (0x245e0). A part of a tile hit
 * (0x23980): the damage 1/2..3/2 x the power above twice its armour (MCD
 * 0x2a) destroys it, its ruin (0x2c) in its place, on down.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MENU_MAX 8
#define TRAIL_MAX 35
#define STEP_MAX 4000
#define HIT_FRAMES 10

typedef struct { int kind, acc, tu, power, dtype; } act_t; /* 0x8c288: 5 words */

static act_t menu[MENU_MAX];
static int shot_steps(void) { return tc_opt[TC_OPT_FIRE] < 1 ? 2 : tc_opt[TC_OPT_FIRE] * 2; } /* 0x73e60 */
static int menu_n;         /* 0x8e590 */
static int hover = -1;     /* 0x72428: under the mouse, then the one chosen */
static int menu_mx, menu_my;
static int weapon = -1, clip = -1; /* 0x72420, 0x72424: OBPOSREF entries */
static int own = -1;       /* the unit's kind's own weapon (0x75) */
static int hand_type;      /* the hand's item */

static uint8_t rings[8];          /* 0x73470 */
static int16_t names[14];         /* 0x73488 */
static uint8_t kinds[8 * 20];     /* 0x73e6e */
static int16_t fall_at[18], fall_wait[3]; /* 0x71fd0, 0x71ff4 */
static uint8_t fx[80 * 8];        /* 0x73ade: the trail, sounds, the hit's pictures */
static uint8_t trails[11 * 36];   /* 0x749b2 */
static uint8_t dots[37 * 9];      /* 0x74865 */
static int16_t mods[8][14];       /* 0x74740 */
static int16_t off_x[8], off_y[8], big_x[8], big_y[8]; /* 0x71f28/48, 0x71f68/88 */
static int16_t floor_dy[9], floor_dx[9], loft_order[12]; /* 0x74bd6, 0x74be8, 0x74bfa */
static uint8_t *loft;             /* GEODATA/LOFTEMPS.DAT: 0x8dd24 */
static size_t loft_size;

static inline uint8_t *tile(int z, int x, int y) { return tc_map + ((z * tc_w + x) * tc_l + y) * 4; }
static inline uint8_t *ref_of(int u) { return tc_uniref[tc_unit_ref[u]]; }

static int8_t ahead_dx[8], ahead_dy[8]; /* 0x73478, 0x73480 */

static int16_t cover_off[2][8][2]; /* 0x409d8, a big unit's 0x409f8: x, y */

bool tc_fire_load(void)
{
    uint8_t b[64];
    loft = tc_load("geodata/loftemps.dat", &loft_size);
    if (!loft || !tc_org_read(0x73470L, rings, 8) || !tc_org_read(0x73488L, b, 28) ||
        !tc_org_read(0x73e6eL, kinds, sizeof(kinds)) || !tc_org_read(0x73adeL, fx, sizeof(fx)) ||
        !tc_org_read(0x749b2L, trails, sizeof(trails)) ||
        !tc_org_read(0x74865L, dots, sizeof(dots)) || !tc_org_read(0x73478L, ahead_dx, 8) ||
        !tc_org_read(0x73480L, ahead_dy, 8))
        return false;
    for (int i = 0; i < 14; ++i)
        names[i] = (int16_t)tc_le16(b + i * 2);
    for (int t = 0; t < 8; ++t) {
        if (!tc_org_read(0x74740L + t * 28, b, 28))
            return false;
        for (int i = 0; i < 14; ++i)
            mods[t][i] = (int16_t)tc_le16(b + i * 2);
    }
    static const long at[4] = {0x71f28L, 0x71f48L, 0x71f68L, 0x71f88L};
    int16_t *dst[4] = {off_x, off_y, big_x, big_y};
    for (int k = 0; k < 4; ++k) {
        if (!tc_org_read(at[k], b, 16))
            return false;
        for (int i = 0; i < 8; ++i)
            dst[k][i] = (int16_t)tc_le16(b + i * 2);
    }
    if (!tc_org_read(0x409d8L + 0x1b000L, b, 64))
        return false;
    for (int i = 0; i < 32; ++i)
        cover_off[i / 16][i / 2 & 7][i & 1] = (int16_t)tc_le16(b + i * 2);
    if (!tc_org_read(0x71fd0L, b, 36 + 6))
        return false;
    for (int i = 0; i < 18; ++i)
        fall_at[i] = (int16_t)tc_le16(b + i * 2);
    for (int i = 0; i < 3; ++i)
        fall_wait[i] = (int16_t)tc_le16(b + 36 + i * 2);
    if (!tc_org_read(0x74bd6L, b, 18 + 18 + 24))
        return false;
    for (int i = 0; i < 9; ++i) {
        floor_dy[i] = (int16_t)tc_le16(b + i * 2);
        floor_dx[i] = (int16_t)tc_le16(b + 18 + i * 2);
    }
    for (int i = 0; i < 12; ++i)
        loft_order[i] = (int16_t)tc_le16(b + 36 + i * 2);
    return true;
}

static bool loft_has(int l, int x, int y)
{
    if ((size_t)l * 32 + 32 > loft_size)
        return false;
    return (tc_le16u(loft + l * 32 + (x & 15) * 2) & (0x8000u >> (y & 15))) != 0;
}

int tc_damage_mod(int dtype, int kind)
{
    return mods[dtype & 7][kind < 14 ? kind : 0];
}

/* ---- the menu ---- */

/* 0x34c90: the unit's firing accuracy with the item in its hand */
static int unit_accuracy(const uint8_t *ref, const uint8_t *o, int hand)
{
    int a = ref[0x17];
    if (ref[0x78] & 0x40)
        a = a * 115 / 100;
    if (o[0x32] && ref[0x36] != 0xff && ref[0x35] != 0xff)
        a = a * 80 / 100;
    int h = ref[0x1a] ? ref[0xd] * 25 / ref[0x1a] + 75 : 75;
    const int w = o[0x32] ? ref[0x41] + ref[0x42] : ref[0x3f + 3 - hand];
    h -= (w + ref[0x3f]) * 10;
    if (h < 10)
        h = 10;
    return a * h / 100;
}

static void add(int kind, int acc, int tu, int power, int dtype)
{
    if (menu_n < MENU_MAX)
        menu[menu_n++] = (act_t){kind, acc, tu, power, dtype};
}

/* 0x34260 */
static void build(int hand)
{
    uint8_t *ref = ref_of(tc_selected);
    menu_n = 0;
    weapon = clip = -1;
    ref[0x78] = (uint8_t)((ref[0x78] & ~0x20) | (hand & 1) << 5);
    hand_type = hand ? ref[0x36] : ref[0x35];
    own = ref[0x75] != 0xff ? ref[0x75] : -1;
    if (hand_type == 0xff && own < 0)
        return;
    const int tumax = ref[0x19];
    const uint8_t *o = NULL;
    if (own < 0) {
        weapon = tc_inv_hand(tc_selected, hand);
        if (weapon >= 0)
            clip = tc_inv_clip(weapon);
        o = tc_obdata(hand_type);
        if (!o)
            return;
        if (!ref[0x71])
            add(0, ref[0x18], tumax / 4, 0, 0);
    }
    if (own >= 0) { /* 0x34436 */
        const uint8_t *k = kinds + (own < 8 ? own : 0) * 20;
        int acc = ref[0x1a] ? ref[0xd] * 25 / ref[0x1a] + 75 : 75;
        acc = acc * ref[0x17] / 100;
        const int dtype = tc_le16(k), power = tc_le16(k + 4);
        if (tc_le16(k + 0x12)) {
            add(10, -1, tumax * 2 / 3, power, dtype);
            return;
        }
        if (tc_le16(k + 6))
            add(2, tc_le16(k + 6) * acc / 100, tumax * tc_le16(k + 8) / 100, power, dtype);
        if (tc_le16(k + 10))
            add(1, tc_le16(k + 10) * acc / 100, tumax * tc_le16(k + 12) / 100, power, dtype);
        if (tc_le16(k + 14))
            add(3, tc_le16(k + 14) * acc / 100, tumax * tc_le16(k + 16) / 100, power, dtype);
        return;
    }
    const uint8_t *c = clip >= 0 ? tc_obpos[clip] : NULL;
    if (o[0x2c] && weapon >= 0 && !tc_obpos[weapon][8])
        add(7, -1, tumax / 2, 0, 0);
    if (o[0x33] && c && c[8]) {
        const uint8_t *co = tc_obdata(c[0]);
        add(10, -1, tumax * 2 / 3, co ? co[0x16] : 0, co ? (int8_t)co[0x1f] : 0);
    }
    if (hand_type == 0x17)
        add(8, -1, tumax / 4, 0, 0);
    if (hand_type == 0x18)
        add(9, -1, 10, 0, 0);
    if (hand_type == 0x19 && ref[0x25]) {
        add(11, -1, 25, 0, 0);
        add(12, -1, 25, 0, 0);
    }
    if (hand_type == 0x2e)
        add(13, -1, tumax / 2, 0, 0);
    if (o[0x2e] && !o[0x33]) {
        const int acc = unit_accuracy(ref, o, hand);
        int power = 0, dtype = 0;
        if ((int8_t)o[0x1f] == -1) {
            const uint8_t *co = c ? tc_obdata(c[0]) : NULL;
            if (co)
                power = co[0x16], dtype = (int8_t)co[0x1f];
        } else {
            power = o[0x16], dtype = (int8_t)o[0x1f];
        }
        for (int s = 0; s < 3; ++s)
            if (o[0x23 + s])
                add(1 + s, acc * o[0x20 + s] / 100, tumax * o[0x23 + s] / 100, power, dtype);
    }
    if (hand_type == 0x1a)
        add(6, 100, o[0x29] * tumax / 100, o[0x26], o[0x27]);
}

/* 0x33d20 */
void tc_fire_menu(int hand)
{
    if (tc_selected < 0)
        return;
    const uint8_t *ref = ref_of(tc_selected);
    const int type = hand ? ref[0x36] : ref[0x35];
    if (type >= 0x22 && type <= 0x31 && !tc_mission[0x76 + type] &&
        !(tc_unipos[tc_selected][0xa] & 0x40) && tc_side == 0) {
        tc_message(10);
        return;
    }
    if (type == 0xff && ref[0x75] == 0xff)
        return;
    build(hand);
    tc_state = 4;
}

void tc_fire_mouse(int mx, int my)
{
    menu_mx = mx;
    menu_my = my;
}

static int menu_at(int mx, int my)
{
    if (mx <= 0x17 || mx >= 0x128)
        return -1;
    const int i = (200 - my) / 40;
    return i < menu_n ? i : -1;
}

/* 0x34d70: entry i's box */
static void box(int i, uint8_t fill)
{
    const int x0 = 24, y0 = 160 - 40 * i;
    for (int k = 0; k < 8; ++k) {
        const int x1 = x0 + 271 - k, y1 = y0 + 39 - k;
        const uint8_t c = rings[k];
        for (int x = x0 + k; x <= x1; ++x) {
            gs_fb[(y0 + k) * GS_W + x] = c;
            gs_fb[y1 * GS_W + x] = c;
        }
        for (int y = y0 + k; y <= y1; ++y) {
            gs_fb[y * GS_W + x0 + k] = c;
            gs_fb[y * GS_W + x1] = c;
        }
    }
    for (int y = y0 + 8; y < y0 + 32; ++y)
        memset(gs_fb + y * GS_W + x0 + 8, fill, 256);
}

/* 0x33de0's picture */
void tc_fire_menu_draw(void)
{
    hover = menu_at(menu_mx, menu_my);
    char s[48];
    for (int i = 0; i < menu_n; ++i) {
        const int y = 0xad - 40 * i;
        const bool on = hover == i;
        const uint8_t color = on ? 0 : 1;
        box(i, on ? 0x0b : 0x0e);
        const int k = menu[i].kind;
        tc_text(0x20, y, color, tc_str(k >= 0 && k < 14 ? names[k] : 0), true);
        if (menu[i].acc != -1) {
            snprintf(s, sizeof(s), "%s%d%%", tc_str(39), menu[i].acc);
            tc_text(0xab, y, color, s, true);
        }
        snprintf(s, sizeof(s), "%s%d", tc_str(40), menu[i].tu);
        tc_text(0xf1, y, color, s, true);
    }
}

static void prime(void);

/* ---- the blaster launcher (0x40270): its flight below ---- */

static act_t blaster_act;
static int way_n;              /* 0x74864: the waypoints set */
static int way_v[11][3];       /* 0x935b0: y, x, z voxels, the first the eye's */
static void blaster_click(unsigned clicked, int mx, int my);
static void blaster_begin(void);

/* ---- the stun rod's blow, psionics, the mind probe ---- */


/* 0x386d0: the unit (its first part) on the tile, -1 */
static int any_unit_at(int x, int y, int z)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if ((p[0xa] & 2) && (int8_t)p[0] == x && (int8_t)p[1] == y && (int8_t)p[2] == z)
            return (p[0xa] & 4) ? u - ((p[0xa] >> 3) & 3) : u;
    }
    return -1;
}

/* the side of the target a blow comes from, by their facings (0x3510f) */
static int blow_side(int target, int actor)
{
    static const int8_t sides[4] = {3, 2, 0, 1};
    const int rel = (((ref_of(target)[0xa] & 7) - (ref_of(actor)[0xa] & 7)) & 7) / 2;
    return sides[rel];
}

/* 0x34f00: the blow at the other side's unit on the tile ahead (0x34e70) */
static void blow(const act_t *a)
{
    const int u = tc_selected;
    uint8_t *ref = ref_of(u);
    const uint8_t *p = tc_unipos[u];
    const int dir = ref[0xa] & 7;
    const int x = (int8_t)p[0] + ahead_dx[dir], y = (int8_t)p[1] + ahead_dy[dir];
    tc_state = 1;
    if (ref[0xc] < a->tu) {
        tc_message(1);
        return;
    }
    const int t = any_unit_at(x, y, (int8_t)p[2]);
    if (t < 0 || tc_unipos[t][9] == tc_side || !tc_sees(u, t))
        return;
    tc_sound(0x1a); /* 0x34fd7 */
    ref[0xc] = (uint8_t)(ref[0xc] - a->tu);
    if (gs_rand(100) <= a->acc)
        tc_hurt(t, blow_side(t, u), 1, a->power, a->dtype, u);
    tc_sight(u);
}

/* the target clicked for the psi-amp or the probe: the other side's, not
 * under control; -1 */
static int psi_target(void)
{
    const int x = tc_cam_x + tc_cursor_x, y = tc_cam_y + tc_cursor_y;
    const int t = any_unit_at(x, y, tc_cam_z);
    if (t < 0 || tc_unipos[t][9] == tc_side || (tc_unipos[t][0xa] & 0x40))
        return -1;
    return t;
}

/* the view on the target a while (0x372c7) */
static void psi_show(int t)
{
    const uint8_t *p = tc_unipos[t];
    const int cx = tc_cam_x, cy = tc_cam_y, cz = tc_cam_z;
    tc_view_on((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
    for (int k = 0; k < 5 && plat_running(); ++k) {
        tc_draw_screen();
        gs_input in = {0};
        const uint32_t t0 = plat_ms();
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 55);
    }
    tc_cam_x = cx, tc_cam_y = cy, tc_cam_z = cz;
}

/* 0x371f0 / 0x37540: the psi-amp's attack, its strength (UNIREF 0x39 by
 * the skill 0x25 / 50, a random 55, less half the distance) against the
 * target's psionic strength (and a fifth of its skill from 5): 30 more
 * for mind control, 10 for panic */
static void psi_click(bool control)
{
    const int u = tc_selected, t = psi_target();
    if (t < 0)
        return;
    uint8_t *ref = ref_of(u), *r = ref_of(t);
    if (ref[0xc] < 25) {
        tc_message(1);
        return;
    }
    tc_sound(0x1b); /* 0x37283 */
    psi_show(t);
    ref[0xc] = (uint8_t)(ref[0xc] - 25);
    const uint8_t *p = tc_unipos[u], *q = tc_unipos[t];
    const int a = ref[0x39] * ref[0x25] / 50 + gs_rand(55) -
                  tc_distance((int8_t)p[0], (int8_t)p[1], (int8_t)q[0], (int8_t)q[1]) / 2;
    int d = r[0x39] + (control ? 30 : 10);
    if (r[0x25] >= 5)
        d += r[0x25] / 5;
    ref[0x54]++;
    tc_state = 1;
    tc_cursor_mode = 0;
    if (a <= d)
        return;
    ref[0x54] = (uint8_t)(ref[0x54] + 2);
    if (!control) { /* morale down 10 a bravery, its panic's chance (0x377c0) */
        r[0x3a] = (uint8_t)(r[0x3b] * 10 > r[0x3a] ? 0 : r[0x3a] - r[0x3b] * 10);
        if (!r[0x3c] && r[0x3a] < 50) {
            if (gs_rand(50) > r[0x3a])
                r[0x3c] = (uint8_t)(gs_rand(2) + 1);
            else if (tc_unipos[t][9] == 0)
                r[0x55]++;
        }
        return;
    }
    uint8_t *w = tc_unipos[t];
    w[9] = (uint8_t)tc_side;
    w[0xa] |= 0x40;
    r[0xc] = r[0x19];
    r[0xf] = (uint8_t)(r[0xf] + r[0x23] > r[0x1b] ? r[0x1b] : r[0xf] + r[0x23]);
    tc_draw_screen();
    tc_box(12, 30, 120, 260, 0);
    tc_text_center(0xa0, 0x46, 1, tc_str(62), true);
    gs_input in = {0};
    unsigned held = ~0u;
    const uint32_t t0 = plat_ms();
    while (plat_running() && (uint32_t)(plat_ms() - t0) < 150 * 1000 / 18) {
        plat_poll(&in);
        gs_ui_present(&in);
        if ((in.buttons & ~held) || in.pressed_count)
            break;
        held = in.buttons;
    }
}

/* 0x38170: the mind probe: half the time units, the target's figures */
static void probe_click(void)
{
    const int t = psi_target();
    if (t < 0)
        return;
    uint8_t *ref = ref_of(tc_selected);
    tc_state = 1;
    tc_cursor_mode = 0;
    if (ref[0xc] < ref[0x19] / 2) {
        tc_message(1);
        return;
    }
    tc_sound(0x1c); /* 0x3820f */
    ref[0xc] = (uint8_t)(ref[0xc] - ref[0x19] / 2);
    tc_unit_info(t);
}

/* the clicks of states 14, 15 and 18 */
void tc_psi_click(int mx, int my, unsigned clicked)
{
    if (tc_state == 12) {
        blaster_click(clicked, mx, my);
        return;
    }
    if (clicked & GS_MOUSE_RIGHT) {
        tc_state = 1;
        tc_cursor_mode = 0;
        return;
    }
    if (!(clicked & GS_MOUSE_LEFT) || !tc_cursor_on || tc_selected < 0)
        return;
    if (tc_state == 18)
        probe_click();
    else
        psi_click(tc_state == 14);
}

/* 0x33de0's clicks */
void tc_fire_menu_click(int mx, int my, unsigned clicked)
{
    if (clicked & GS_MOUSE_RIGHT) {
        tc_state = 1;
        return;
    }
    if (!(clicked & GS_MOUSE_LEFT))
        return;
    hover = menu_at(mx, my);
    tc_state = 1;
    if (hover < 0)
        return;
    switch (menu[hover].kind) {
    case 1:
        tc_state = 5;
        tc_cursor_mode = 4;
        break;
    case 2:
    case 3:
        tc_state = 3;
        tc_cursor_mode = 4;
        break;
    case 0: /* the throw (state 7, 0x25060) */
        tc_state = 7;
        tc_cursor_mode = 3;
        break;
    case 7: /* 0x351c0 */
        prime();
        break;
    case 8: { /* 0x34115: the motion scanner (state 10) */
        uint8_t *ref = ref_of(tc_selected);
        if (ref[0xc] < menu[hover].tu) {
            tc_message(1);
            break;
        }
        ref[0xc] = (uint8_t)(ref[0xc] - menu[hover].tu);
        tc_scanner();
        break;
    }
    case 9: /* the medikit (state 11) */
        tc_medikit(weapon);
        break;
    case 4: case 5: case 6: /* 0x34f00: the blow ahead */
        blow(&menu[hover]);
        break;
    case 11: /* the psi-amp's mind control (state 14, 0x371f0) */
        tc_state = 14;
        tc_cursor_mode = 1;
        break;
    case 12: /* its panic (state 15, 0x37540) */
        tc_state = 15;
        tc_cursor_mode = 1;
        break;
    case 13: /* the mind probe (state 18, 0x38170) */
        tc_state = 18;
        tc_cursor_mode = 1;
        break;
    case 10: /* the blaster launcher's waypoints (state 12, 0x40270) */
        tc_state = 12;
        tc_cursor_mode = 2;
        blaster_act = menu[hover];
        blaster_begin();
        break;
    default:
        break;
    }
}

/* ---- the line (0x26fc0) ---- */

typedef struct {
    int y, x, z;          /* 0x73a72, 0x73a74, 0x73a76: y the map's second axis */
    int y0, x0;           /* where it started (0x73a72, 0x73a74 as set) */
    int ty, tx, tz;       /* 0x73a7a, 0x73a7c, 0x73a7e */
    int lng, sh2, lng2, err, s[2], d[2]; /* 0x2dd00 */
    int ze, ze1, ze2, zinc, zdir; bool hmajor, zmoved; /* 0x49b90 */
    int cx, cy, cl;       /* the tile: 0x5c, 0x60, the level */
    int unit;             /* the tile's unit, -1 (0x73a66) */
    bool first;           /* still in the first tile (0x24) */
    bool real;            /* 0x40: drawn, past the place */
    int hit;              /* 0 none, 1 a part of a tile, 2 a unit (0x9359a, 0x9359c) */
    int part, body;       /* 0x93598, 0x9357c */
    bool done, reached;
    int steps;
    bool thrown;          /* 0x73abc: its height by the arc (0x255a0) */
    bool sight;           /* 0x74bd4: thinned by smoke */
    int smoke, thinned;   /* 0x3c of the tile, 0x8e390 */
    int A, B, C, D, cnt;  /* 0x73aa8, 0x73aac, 0x73ab0, 0x73ab4, 0x73aa4 */
} line_t;

static line_t arc;               /* the throw's arc as set (0x45ed0) */
static int weight, strength;     /* 0x73ab8, 0x73aba */
static int arc_h, arc_v, arc_dir; /* 0x9456e, 0x94570, 0x94572 */

static void line_init(line_t *l, bool real)
{
    l->y0 = l->y, l->x0 = l->x;
    l->first = true;
    l->real = real;
    l->unit = -1;
    l->hit = 0;
    l->done = l->reached = false;
    l->steps = 0;
    l->cx = l->x >> 4;
    l->cy = l->y >> 4;
    l->cl = l->z / 24;
    /* 0x2dd00 on (y, x) */
    int a = 0, b = 0, sa = 0, sb = 0;
    if (l->y < l->ty) a = l->ty - l->y, sa = 1;
    if (l->y > l->ty) a = l->y - l->ty, sa = -1;
    if (l->tx > l->x) b = l->tx - l->x, sb = 1;
    if (l->x > l->tx) b = l->x - l->tx, sb = -1;
    l->s[0] = l->s[1] = 0;
    l->d[0] = sa;
    l->d[1] = sb;
    int lo;
    if (a >= b) {
        l->lng = a, lo = b, l->s[0] = sa;
    } else {
        l->lng = b, lo = a, l->s[1] = sb;
    }
    l->err = l->lng;
    l->sh2 = lo * 2;
    l->lng2 = l->lng * 2;
    if (l->thrown) { /* 0x45760 set it */
        l->ze = arc.ze, l->ze1 = arc.ze1, l->ze2 = arc.ze2;
        l->zinc = arc.zinc, l->zdir = arc.zdir, l->hmajor = arc.hmajor;
        l->A = arc.A, l->B = arc.B, l->C = arc.C, l->D = arc.D, l->cnt = 0;
        return;
    }
    /* 0x49b90 */
    const int h = a > b ? a : b;
    int dz = 0;
    l->zdir = 0;
    if (l->z < l->tz) dz = l->tz - l->z, l->zdir = 1;
    if (l->z > l->tz) dz = l->z - l->tz, l->zdir = -1;
    l->zinc = 0;
    l->hmajor = false;
    if (h > dz) {
        l->ze2 = h, l->ze1 = dz, l->hmajor = true;
    } else {
        l->ze1 = h, l->ze2 = dz, l->zinc = l->zdir;
    }
    l->ze = l->ze2;
    l->ze2 *= 2;
    l->ze1 *= 2;
}

/* 0x40780: the place of an explosion that hit a wall (or a big wall
 * object) on the near side of it: a tile back along the line's way */
static void before_wall(line_t *l)
{
    if (l->hit != 1)
        return;
    const int sx = l->x0 / 16, sy = l->y0 / 16, tx = l->tx / 16, ty = l->ty / 16;
    if (l->part == 1 && ty > sy && l->cy > 0)
        l->cy--;
    if (l->part == 2 && sx < tx && l->cx > 0)
        l->cx--;
    if (l->part == 3) {
        const int m = tc_map[(((l->cl * tc_w + l->cx) * tc_l + l->cy) * 4) + 3];
        if (m && m < tc_mcd_count && tc_mcds[m].rec[0x21]) {
            const int dy = abs(ty - sy), dx = abs(tx - sx);
            if (dy >= dx && ty > sy && l->cy > 0)
                l->cy--;
            if (dx >= dy && sx < tx && l->cx > 0)
                l->cx--;
        }
    }
}

static void unit_in_tile(line_t *l)
{
    l->unit = -1;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || (int8_t)p[1] != l->cy || (int8_t)p[0] != l->cx)
            continue;
        const int z = (int8_t)p[2], tl = (int8_t)ref_of(u)[0x2f];
        if (z == l->cl || (z - 1 == l->cl && tl < 0) || (z + 1 == l->cl && tl > 0))
            l->unit = u;
    }
}

/* 0x255a0: a step of a throw's height, its angle (A) bent each 8 by the
 * weight against the strength */
static void arc_step(line_t *l, int *z)
{
    int a = l->A, c = l->C;
    l->ze -= l->ze1;
    if (l->ze > 0) {
        l->zmoved = true;
    } else {
        l->ze += l->ze2;
        l->zmoved = false;
    }
    l->D -= c;
    if (l->D > 0) {
        *z += l->zinc;
    } else {
        l->D += l->B;
        *z += l->zdir;
    }
    if (++l->cnt == 8) {
        l->cnt = 0;
        const int g = strength ? weight * 50 / strength : 0;
        if (l->zinc == -1) {
            a += g;
            if (a >= 100) {
                a = 200 - a;
                if (a < 0)
                    a = 0;
                l->zinc = 0;
            }
        } else if (l->zinc == 0 && l->zdir == -1) {
            a -= g;
            if (a <= 0) {
                a = -a;
                if (a > 100)
                    a = 100;
                l->zdir = 1;
            }
        } else if (l->zinc == 0 && l->zdir == 1) {
            a += g;
            if (a >= 100) {
                a = 200 - a;
                if (a < 0)
                    a = 0;
                l->zinc = 1;
            }
        } else {
            a -= g;
            if (a <= 0) {
                a = 0;
                l->ze1 = 0;
                l->hmajor = false;
            }
        }
        const int m = l->B * a;
        c = m / 100;
        if (m % 100 > 50)
            ++c;
    }
    l->C = c;
    l->A = a;
}

/* 0x45ed0: the arc of v up for h across (its direction set) */
static void arc_set(int v, int h)
{
    int big, small;
    arc.zinc = 0;
    arc.hmajor = false;
    if (v >= h) {
        big = v, small = h, arc.zinc = arc.zdir;
    } else {
        big = h, small = v, arc.hmajor = true;
    }
    if (!big)
        big = 1;
    arc.ze = big;
    arc.B = 2 * big;
    arc.C = 2 * small;
    arc.D = big;
    arc.A = arc.C * 100 / arc.B;
    arc.ze1 = 2 * small;
    arc.ze2 = 2 * big;
    arc.cnt = 0;
}

/* 0x45da0: how far across a throw at 45 degrees reaches dz down */
static int arc_range(int dz)
{
    line_t t = {.zdir = -1, .zinc = -1, .ze2 = 100, .ze1 = 100, .A = 100, .B = 100, .C = 100,
                .ze = 50, .D = 50};
    int z = 0, n = 0;
    bool rising = true, reached = false;
    for (int k = 0; k < STEP_MAX; ++k) {
        if (!rising && dz < z)
            break;
        const int old = z;
        arc_step(&t, &z);
        if (old < z)
            rising = false;
        if (!t.zmoved || t.hmajor)
            ++n;
        if (dz >= z)
            reached = true;
    }
    return reached ? n : 0;
}

/* 0x45e70: the height after h across on the arc */
static int arc_height(int h)
{
    int z = 0;
    arc.cnt = 0;
    for (int k = 0; h && k < STEP_MAX; ++k) {
        if (arc.zinc == 1 && arc.ze1 == 0)
            return 0x7d00;
        arc_step(&arc, &z);
        if (!arc.zmoved || arc.hmajor)
            --h;
    }
    return z;
}

/* a step on; true while it goes on */
static bool line_step(line_t *l)
{
    if (l->done)
        return false;
    if (++l->steps > STEP_MAX) {
        l->done = true;
        return false;
    }
    if (l->thrown) {
        arc_step(l, &l->z);
    } else {
        l->ze -= l->ze1;
        if (l->ze > 0) {
            l->z += l->zinc;
            l->zmoved = true;
        } else {
            l->ze += l->ze2;
            l->z += l->zdir;
            l->zmoved = false;
        }
    }
    if (!l->zmoved || l->hmajor) {
        int e = l->err - l->sh2;
        if (e > 0) {
            l->y += l->s[0];
            l->x += l->s[1];
        } else {
            e += l->lng2;
            l->y += l->d[0];
            l->x += l->d[1];
        }
        l->err = e;
    }
    const int cx = l->x / 16, cy = l->y / 16, cl = l->z / 24;
    bool moved = false;
    if (cx != l->cx || cy != l->cy || cl != l->cl) {
        moved = true;
        l->first = false;
        if (l->sight) /* 0x27313 */
            l->smoke = tc_smoke_on(cx, cy, cl) / 3 * 2;
    }
    if (l->sight) {
        l->thinned += l->smoke;
        if (l->thinned > 0x280) {
            l->done = true;
            return false;
        }
    }
    l->cx = cx, l->cy = cy, l->cl = cl;
    if (cl >= tc_h || l->x < 0 || cx >= tc_w || l->y < 0 || cy >= tc_l || l->z < 0) {
        if (l->cl >= tc_h)
            l->cl = tc_h - 1;
        if (l->thrown) { /* 0x27931 */
            l->cx = cx < 0 ? 0 : cx >= tc_w ? tc_w - 1 : cx;
            l->cy = cy < 0 ? 0 : cy >= tc_l ? tc_l - 1 : cy;
            l->cl = cl < 0 ? 0 : cl >= tc_h ? tc_h - 1 : cl;
        }
        l->done = true;
        return false;
    }
    const int zin = l->z % 24;
    if (!l->first) {
        if (moved)
            unit_in_tile(l);
        if (l->unit >= 0) {
            const uint8_t *p = tc_unipos[l->unit];
            const uint8_t *ref = ref_of(l->unit);
            const int bottom = 23 - ref[0x33] + (int8_t)ref[0x2f] + (int8_t)p[2] * 24;
            const int top = bottom - ((ref[0x78] & 0x40) ? ref[0x32] : ref[0x31]);
            if (bottom >= l->z && l->z >= top && bottom > top && loft_has(ref[0x30], l->x, l->y)) {
                l->hit = 2;
                const int t = (l->z - top) * 10 / (bottom - top);
                l->body = t >= 6 ? 3 : t >= 2 ? 2 : 1;
            }
        }
    }
    const uint8_t *t = tile(cl, cx, cy);
    for (int k = 0; k < 4; ++k) {
        const int m = t[k];
        if (!m || m >= tc_mcd_count)
            continue;
        const int lv = (23 - zin) / 2;
        const int lf = tc_mcds[m].rec[MCD_LOFT + lv];
        if (lf && loft_has(lf, l->x, l->y)) {
            l->hit = 1;
            l->part = k;
            break;
        }
    }
    if (!l->real && l->y == l->ty && l->x == l->tx && l->z == l->tz) {
        l->reached = true;
        l->done = true;
        return false;
    }
    if (l->hit) {
        l->done = true;
        return false;
    }
    return true;
}

static void line_run(line_t *l)
{
    while (line_step(l))
        ;
}

/* ---- aiming ---- */

static int sx0, sy0, sz0; /* the start (0x231a0) */
static int ax, ay, az;    /* the place aimed at */

/* 0x231a0 */
static void start_of(int u)
{
    const uint8_t *p = tc_unipos[u];
    const uint8_t *ref = ref_of(u);
    int y = (int8_t)p[1] * 16, x = (int8_t)p[0] * 16;
    int z = (int8_t)p[2] * 24 + (int8_t)ref[0x2f];
    z -= (ref[0x78] & 0x40) ? ref[0x32] : ref[0x31];
    z += 0x1b - ref[0x33];
    if (ref[0x71]) {
        int d = (ref[0xa] & 7) + ref[0x18];
        if (d > 7)
            d -= 8;
        x += big_x[d & 7];
        y += big_y[d & 7];
    } else if (p[0xa] & 4) {
        x += big_x[ref[0xa] & 7];
        y += big_y[ref[0xa] & 7];
    } else {
        y += off_y[ref[0xa] & 7];
        x += off_x[ref[0xa] & 7];
    }
    sx0 = x, sy0 = y, sz0 = z;
}

/* 0x44cf0: a line tried to the place aimed at, mode 5 a unit, else that
 * part of the tile hit */
static bool sight_line; /* 0x74bd4 */

static bool try_line(int mode)
{
    line_t l = {.y = sy0, .x = sx0, .z = sz0, .ty = ay, .tx = ax, .tz = az, .sight = sight_line};
    line_init(&l, false);
    line_run(&l);
    const int tx = ax >> 4, ty = ay >> 4, tz = az / 24;
    if (mode == 5) {
        if (l.hit != 2)
            return false;
        if (l.cy == ty && l.cx == tx && l.cl == tz)
            return true;
        /* a big unit's other parts */
        const uint8_t *p = tc_unipos[l.unit];
        if (!(p[0xa] & 4))
            return false;
        const int base = l.unit - ((p[0xa] >> 3) & 3);
        for (int k = 0; k < 4; ++k) {
            const uint8_t *q = tc_unipos[base + k];
            if ((int8_t)q[1] == ty && (int8_t)q[0] == tx && (int8_t)q[2] == tz)
                return true;
        }
        return false;
    }
    return l.hit == 1 && l.cy == ty && l.cx == tx && l.cl == tz && l.part == mode;
}

/* 0x41770: an ambush's cover in the line from (x0, y0) to (x1, y1): the
 * original puts the line's ends by the screen's projection (0x23280: y
 * (y - x + the map's width) 16, x (y + x) 8 + 7), their height the level
 * itself, the start moved by the facing (0x409d8, a big unit's 0x409f8);
 * true when the line reaches its end */
bool tc_cover_line(int u, int x0, int y0, int x1, int y1, int z)
{
    const int16_t *o = cover_off[(tc_unipos[u][0xa] & 4) ? 1 : 0][tc_facing(x0, y0, x1, y1)];
    line_t l = {.y = (y0 - x0 + tc_w) * 16 + o[1], .x = (y0 + x0) * 8 + 7 + o[0], .z = z,
                .ty = (y1 - x1 + tc_w) * 16, .tx = (y1 + x1) * 8 + 7, .tz = z};
    line_init(&l, false);
    line_run(&l);
    return l.reached;
}

/* 0x455f0: the viewer's line to the unit's head, smoke thinning it */
bool tc_sees(int viewer, int u)
{
    const uint8_t *v = tc_unipos[viewer], *p = tc_unipos[u];
    if (v[0xa] & 4) {
        start_of(viewer);
    } else {
        const uint8_t *r = ref_of(viewer);
        sy0 = (int8_t)v[1] * 16 + 8, sx0 = (int8_t)v[0] * 16 + 8;
        sz0 = (int8_t)v[2] * 24 + (int8_t)r[0x2f] - ((r[0x78] & 0x40) ? r[0x32] : r[0x31]) + 0x19 -
              r[0x33];
    }
    sight_line = true;
    const uint8_t *r = ref_of(u);
    ay = (int8_t)p[1] * 16 + 8, ax = (int8_t)p[0] * 16 + 8;
    az = (int8_t)p[2] * 24 + (int8_t)r[0x2f] - ((r[0x78] & 0x40) ? r[0x32] : r[0x31]) + 0x19 - r[0x33];
    const bool seen = try_line(5);
    sight_line = false;
    return seen;
}

/* 0x386d0: a unit at the tile, seen or our own */
static int unit_at(int x, int y, int z)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || (int8_t)p[0] != x || (int8_t)p[1] != y || (int8_t)p[2] != z)
            continue;
        if (p[9] == tc_side || (p[0xa] & 1))
            return u;
        return -1;
    }
    return -1;
}

static bool aim_wall(int x, int y, int z, int part)
{
    const uint8_t *m = tc_mcds[tile(z, x, y)[part]].rec;
    if (part == 1) {
        ax = x * 16 + 8, ay = y * 16;
    } else {
        ax = x * 16, ay = y * 16 + 8;
    }
    az = z * 24 + 11;
    if (try_line(part))
        return true;
    static const int along[3] = {8, 1, 14};
    for (int k = 0; k < 12; ++k) {
        const int lv = loft_order[k];
        if (lv < 0 || lv > 11 || !m[MCD_LOFT + lv])
            continue;
        az = z * 24 + 23 - lv * 2;
        for (int r = 0; r < 3; ++r) {
            if (part == 1)
                ax = x * 16 + along[r];
            else
                ay = y * 16 + along[r];
            if (try_line(part))
                return true;
        }
    }
    return false;
}

static bool aim_object(int x, int y, int z)
{
    const uint8_t *m = tc_mcds[tile(z, x, y)[3]].rec;
    ax = x * 16 + 8, ay = y * 16 + 8, az = z * 24 + 12;
    if (try_line(3))
        return true;
    static const int8_t pts[9][2] = {{8, 8}, {3, 3}, {13, 13}, {3, 13}, {13, 3},
                                     {8, 3}, {8, 13}, {3, 8},  {13, 8}};
    for (int k = 0; k < 12; ++k) {
        const int lv = loft_order[k];
        if (lv < 0 || lv > 11 || !m[MCD_LOFT + lv])
            continue;
        az = z * 24 + 23 - lv * 2;
        for (int i = 0; i < 9; ++i) {
            ax = x * 16 + pts[i][0];
            ay = y * 16 + pts[i][1];
            if (try_line(3))
                return true;
        }
    }
    return false;
}

/* 0x44a10's (and 0x45440's): a unit's middle, its height's 5 points, then
 * the 4 round it */
static bool aim_unit(int u)
{
    {
        const uint8_t *p = tc_unipos[u];
        const uint8_t *ref = ref_of(u);
        const int cy = (int8_t)p[1] * 16 + 8, cx = (int8_t)p[0] * 16 + 8, r = ref[0x34];
        const int py[5] = {cy, cy + r, cy - r, cy, cy};
        const int px[5] = {cx, cx, cx, cx + r, cx - r};
        const int tl = (int8_t)ref[0x2f], lz = (int8_t)p[2] * 24;
        const int bottom = 23 - ref[0x33] + tl + lz;
        const int top = 23 - ((ref[0x78] & 0x40) ? ref[0x32] : ref[0x31]) + tl + lz;
        const int mid = (top + bottom) / 2;
        const int hz[5] = {mid, mid + (top - mid) / 2, mid - (mid - bottom) / 2, top, bottom};
        ay = py[0], ax = px[0];
        for (int k = 0; k < 5; ++k) {
            az = hz[k];
            if (try_line(5))
                return true;
        }
        for (int k = 0; k < 5; ++k)
            for (int i = 1; i < 5; ++i) {
                az = hz[k];
                ay = py[i], ax = px[i];
                if (try_line(5))
                    return true;
            }
        return false;
    }
}

/* 0x44a10: the place aimed at in the tile; false: no line to it */
static bool aim_at(int x, int y, int z, bool self_ok)
{
    int u = unit_at(x, y, z);
    if (!self_ok && u == tc_selected)
        u = -1;
    if (u >= 0)
        return aim_unit(u);
    const uint8_t *t = tile(z, x, y);
    if (t[3])
        return aim_object(x, y, z);
    if (t[1])
        return aim_wall(x, y, z, 1);
    if (t[2])
        return aim_wall(x, y, z, 2);
    if (x + 1 < tc_w && tile(z, x + 1, y)[2])
        return aim_wall(x + 1, y, z, 2);
    if (y + 1 < tc_l && tile(z, x, y + 1)[1])
        return aim_wall(x, y + 1, z, 1);
    /* 0x44ed0: the floor */
    az = z * 24 + 23;
    for (int i = 0; i < 9; ++i) {
        ay = y * 16 + 8 + floor_dy[i];
        ax = x * 16 + 8 + floor_dx[i];
        if (try_line(0))
            return true;
    }
    return false;
}

/* 0x23650: missed by the accuracy */
static void spread(int acc)
{
    const int a = ay > sy0 ? ay - sy0 : sy0 - ay;
    const int b = ax > sx0 ? ax - sx0 : sx0 - ax;
    int h = a / 2 > b ? (a + b) / 2 : (a / 2 + 2 * b) / 2;
    const int c = az > sz0 ? az - sz0 : sz0 - az;
    const int d = h > c ? (2 * h + c) / 2 : (h + 2 * c) / 2;
    const int r = gs_rand(100);
    int v = r < acc ? r + 10 - acc : r + 50 - acc;
    if (v < 0)
        v = 0;
    if (!v)
        v = 1;
    int dev = d * v / 200;
    if (!dev)
        dev = 1;
    int sy = dev, sx = dev;
    if (a > b) {
        if (dev / 2 >= a)
            sy = 2 * a - 1;
    } else if (dev / 2 >= b) {
        sx = 2 * b - 1;
    }
    ay += gs_rand(sy) - sy / 2;
    ax += gs_rand(sx) - sx / 2;
    int dz = dev / 2;
    if (!dz)
        dz = 1;
    az += gs_rand(dz / 2) - dz / 4;
}

/* ---- damage ---- */

/* 0x38100: X-COM's best rank's leadership */
static int leadership(void)
{
    int best = 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if ((p[0xa] & 2) && p[9] == 0 && ref_of(u)[0x2a] > best)
            best = ref_of(u)[0x2a];
    }
    return best == 5 ? 150 : best == 4 ? 125 : best == 3 ? 115 : best == 2 ? 110 : 100;
}

/* 0x378e0: a side's morale after one of its own lost */
static void morale_loss(int side, int shock)
{
    int own_f = 100, other_f = 100;
    if (side == 1)
        other_f = leadership();
    else
        own_f = leadership();
    if (side == 2)
        return;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || ((p[0xa] & 4) && (p[0xa] & 0x18)) || p[9] == 2)
            continue;
        uint8_t *ref = ref_of(u);
        if (p[9] == side) {
            const int loss = ref[0x3b] * 200 / own_f * shock / 100;
            ref[0x3a] = (uint8_t)(ref[0x3a] < loss ? 0 : ref[0x3a] - loss);
        } else {
            const int m = ref[0x3a] + other_f * 10 / 100;
            ref[0x3a] = (uint8_t)(m > 100 ? 100 : m);
        }
    }
}

static int free_item(void) /* 0x24990 */
{
    for (int i = 0; i < TC_ITEMS; ++i)
        if (tc_obpos[i][0] == 0xff)
            return i;
    return -1;
}

/* 0x24110 (dead) and 0x245e0 (unconscious) */
void tc_unit_down(int u, bool dead)
{
    uint8_t *p = tc_unipos[u];
    uint8_t *ref = ref_of(u);
    const bool seen = p[0xa] & 1;
    int shock = 100;
    if (p[9] == 0) {
        const int r = ref[0x2a];
        shock = r == 5 ? 175 : r == 4 ? 150 : r == 3 ? 130 : r == 2 ? 120 : 100;
    }
    int parts = 1;
    if (p[0xa] & 4) {
        parts = 4;
        u -= (p[0xa] >> 3) & 3;
        p = tc_unipos[u];
    }
    for (int k = 0; k < parts; ++k) {
        uint8_t *q = tc_unipos[u + k];
        q[0xa] &= (uint8_t)~2;
        if (q[0xa] & 0x40)
            q[9] = q[9] ? 0 : 1;
    }
    if (dead && !tc_blast_start) { /* 0x24148, 0x2408f, 0x244ec */
        tc_sound(tc_death_sound(u)); /* 0x2417f */
        morale_loss(p[9], shock);
        tc_score_death(u); /* 0x244e4 */
    }
    else
        ref[0xc] = 0;
    const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[4] != u)
            continue;
        o[4] = 0xff;
        o[1] = (uint8_t)x, o[2] = (uint8_t)y, o[3] = (uint8_t)z;
        o[0xb] = (uint8_t)tc_floor_height(x, y, z);
    }
    const int actor = tc_acting >= 0 ? tc_acting : tc_selected; /* 0x8c2c8 */
    if (actor >= 0 && (p[9] == 0 || p[9] == 2) && ref_of(actor)[0] == 0xb)
        return; /* a chryssalid's victim: no corpse, its zombie made (0x1b4cf) */
    int bx = x, by = y;
    for (int k = 0; k < parts; ++k) {
        const int i = free_item();
        if (i >= 0) {
            uint8_t *o = tc_obpos[i];
            o[0] = (uint8_t)(ref[0x26] + k);
            o[1] = (uint8_t)bx, o[2] = (uint8_t)by, o[3] = (uint8_t)z;
            o[0xc] = (uint8_t)((o[0xc] & ~3) | (seen ? 3 : 0));
            if (!tc_blast_start) /* 0x247aa */
                o[0xc] |= tc_side == 0 ? 1 : 2;
            o[4] = 0xff;
            o[6] = o[7] = 0xff;
            o[8] = (uint8_t)u;
            o[9] = ref[0];
            o[0xa] = ref[0x2a];
            o[0xc] &= (uint8_t)~4;
            if (dead)
                o[0xc] &= (uint8_t)~8;
            else
                o[0xc] |= 8;
            o[0xb] = (uint8_t)tc_floor_height(bx, by, z);
        }
        if (k == 1)
            --by, ++bx;
        else
            ++by;
    }
}

/* 0x233c0: the side of the unit hit, by where in its tile */
static int side_hit(int a, int b, int dir)
{
    int s;
    if (a > 8) {
        if (b > 8)
            s = b > a ? 4 : 3;
        else
            s = a + b - 8 < 8 ? 1 : 2;
    } else if (b > 8) {
        s = b - 8 + a < 8 ? 6 : 5;
    } else {
        s = b > a ? 7 : 0;
    }
    s -= dir;
    if (s < 0)
        s += 8;
    static const int8_t side[4] = {0, 2, 3, 1};
    return side[(s / 2) & 3];
}

static int shot_power, shot_dtype; /* 0x73a62, 0x73a64 */
static uint8_t no_one[TC_UNIREF_SIZE];

/* 0x23ba0: the unit hit from its side (4 below) by power of a damage type,
 * by the actor (0x8c2c8's), -1 none */
bool tc_hurt_quiet, tc_zombie_blow;

/* retraces of 70 Hz shown */
static void wait_retraces(int n)
{
    gs_input in = {0};
    const uint32_t t0 = plat_ms();
    do {
        plat_poll(&in);
        gs_ui_present(&in);
    } while (plat_running() && (uint32_t)(plat_ms() - t0) < (uint32_t)n * 1000u / 70u);
}

/* 0x269e0: a unit seen (or its side's) going down on the screen: turned to
 * face 3 an eighth at a time, then its fall's pictures (0x71fd0 by its
 * kind: 3, waiting 0x71ff4's retraces, a zombie's 18 of 8: the chryssalid
 * out of it); none for a chryssalid's victim */
static void fall(int u)
{
    uint8_t *p = tc_unipos[u], *ref = ref_of(u);
    if (!(p[0xa] & 1) && p[9] != tc_side)
        return;
    const int dx = (int8_t)p[0] - tc_cam_x, dy = (int8_t)p[1] - tc_cam_y;
    const int sx = 0x120 - 16 * dx + 16 * dy, sy = -32 + 8 * (dx + dy) + (int8_t)ref[0x2f];
    if (sy + 40 < 0 || sy >= 0xa0 || sx + 32 < 0 || sx >= 0x140)
        return;
    const int hp = ref[0xd], st = ref[0xe];
    ref[0xd] = 1, ref[0xe] = 0;
    ref[0x78] &= (uint8_t)~1;
    tc_cam_z = (int8_t)p[2];
    tc_draw_screen();
    wait_retraces(1);
    int turns = 3 - (ref[0xa] & 7);
    if (turns < 0)
        turns += 8;
    for (int k = 0; k < turns && plat_running(); ++k) {
        ref[0xa] = (uint8_t)((ref[0xa] + 1) & 7);
        tc_draw_screen();
        wait_retraces(2);
    }
    const int type = (int8_t)ref[0];
    const int at = type >= 0 && type < 18 ? fall_at[type] : 0;
    if (at && !tc_zombie_blow) {
        const int n = type == 0x11 ? 18 : 3;
        for (int k = 0; k < n && plat_running(); ++k) {
            tc_unit_fall_frame(ref, at + k);
            tc_draw_screen();
            wait_retraces(type == 0x11 ? 8 : fall_wait[k]);
        }
        tc_unit_fall_frame(NULL, -1);
    }
    ref[0xd] = (uint8_t)hp, ref[0xe] = (uint8_t)st;
}

void tc_hurt(int u, int side, int body, int power, int dtype, int actor)
{
    shot_power = power;
    shot_dtype = dtype;
    uint8_t *p = tc_unipos[u];
    uint8_t *ref = ref_of(u);
    uint8_t *shooter = actor >= 0 ? ref_of(actor) : no_one;
    p[0xa] |= 0x80;
    int armor = side >= 0 && side <= 4 ? ref[0x12 + side] : 0;
    const int t = shot_dtype >= 0 && shot_dtype < 8 ? shot_dtype : 0;
    const int mod = mods[t][ref[0x37] < 14 ? ref[0x37] : 0];
    if (mod == 0xff)
        return;
    int dmg = shot_dtype == 2 ? gs_rand(shot_power) + shot_power / 2 : gs_rand(shot_power * 2);
    dmg = dmg * mod / 100;
    if (dmg <= armor)
        return;
    dmg -= armor;
    if (shot_dtype == 5) {
        if (!ref[0x71])
            ref[0xe] = (uint8_t)(ref[0xe] + dmg);
    } else {
        armor -= dmg / 10 + 1;
        if (armor < 0)
            armor = 0;
        if (ref[0xd] <= dmg && tc_blast_start) { /* 0x23cf2 */
            ref[0xd] = 0;
        } else if (ref[0xd] <= dmg) {
            ref[0xd] = 0;
            const int sside = actor >= 0 ? tc_unipos[actor][9] : 1;
            if (p[9] == 2) {
                if (sside == 0) {
                    const int l = 1000 / leadership();
                    shooter[0x3a] = (uint8_t)(shooter[0x3a] < l ? 0 : shooter[0x3a] - l);
                } else {
                    shooter[0x3a] = (uint8_t)(shooter[0x3a] + 10 > 100 ? 100 : shooter[0x3a] + 10);
                }
            } else {
                const int f = sside == 0 ? leadership() : 100;
                if (p[9] != sside) {
                    const int m = shooter[0x3a] + f * 20 / 100;
                    shooter[0x3a] = (uint8_t)(m > 100 ? 100 : m);
                } else {
                    const int l = 2000 / f;
                    shooter[0x3a] = (uint8_t)(shooter[0x3a] < l ? 0 : shooter[0x3a] - l);
                }
            }
        } else {
            ref[0xd] = (uint8_t)(ref[0xd] - dmg);
            if (!ref[0x71])
                ref[0xe] = (uint8_t)(ref[0xe] + gs_rand(dmg / 4));
            const int f = p[9] == 0 ? leadership() : 100;
            const int l = dmg * ref[0x3b] / 10 * 100 / f;
            ref[0x3a] = (uint8_t)(ref[0x3a] < l ? 0 : ref[0x3a] - l);
            if (p[9] == 0 && gs_rand(10) < dmg && !ref[0x71]) {
                const int n = gs_rand(2) + 1;
                if (body == 1)
                    ref[0x3f] = (uint8_t)(ref[0x3f] + n);
                else if (body == 2)
                    ref[side == 2 ? 0x41 : side == 1 ? 0x42 : 0x40] += (uint8_t)n;
                else if (body == 3)
                    ref[side == 2 ? 0x43 : side == 1 ? 0x44 : 0x43 + gs_rand(1)] += (uint8_t)n;
            }
        }
    }
    /* 0x23fb1: dead or knocked out; a zombie's chryssalid out of it (0x1e3c0) */
    if (ref[0xd] == 0 || ref[0xd] <= ref[0xe]) {
        if (!tc_hurt_quiet)
            fall(u);
        if (ref[0] == 0x11)
            tc_chryssalid(u, false);
        else
            tc_unit_down(u, ref[0xd] == 0);
    }
    if (side >= 0 && side <= 4 && shot_dtype != 5)
        ref[0x12 + side] = (uint8_t)armor;
}

static bool lights_ambient, lights_units; /* 0x93590, 0x9358e */

/* 0x23980 */
static void wreck(int x, int y, int z, int part)
{
    uint8_t *t = tile(z, x, y);
    const int m = t[part];
    if (!m || m >= tc_mcd_count)
        return;
    const int t0 = shot_dtype >= 0 && shot_dtype < 8 ? shot_dtype : 0;
    const uint8_t *r = tc_mcds[m].rec;
    const int mod = mods[t0][r[0x32] < 14 ? r[0x32] : 0];
    if (mod == 0xff)
        return;
    int dmg = (gs_rand(shot_power) + shot_power / 2) * mod / 100;
    int armor = r[0x2a] * 2;
    while (dmg >= armor) {
        if (r[MCD_LIGHT])
            lights_ambient = true;
        t[part] = 0;
        if (r[0x3b] == 0xe) /* 0x23a74: the alien base's control */
            tc_control_gone = true;
        if (r[0x37]) { /* it explodes (0x20a10) */
            tc_items_fall(x, y, z);
            tc_explode(x, y, z, r[0x37], r[0x37] / 10, r[0x36]);
            return;
        }
        const int die = r[MCD_DIE];
        if (die && die < tc_mcd_count) {
            const uint8_t *dr = tc_mcds[die].rec;
            t[dr[0x35] & 3] = (uint8_t)die;
        }
        if (part == 0 && z == tc_h - 1 && !t[0]) {
            t[0] = 1;
            break;
        }
        if (!die || die >= tc_mcd_count)
            break;
        const uint8_t *dr = tc_mcds[die].rec;
        dmg -= armor;
        if (dr[0x2a] == 0xff)
            break;
        armor = dr[0x2a] * 2;
        dmg = dmg * mod / 100;
        part = dr[0x35] & 3;
        r = dr;
    }
    tc_items_fall(x, y, z); /* 0x26da0 */
}

/* ---- the shot in flight ---- */

typedef struct { int sx_off, y_off, shadow_off, x, y, z; } dot_t;
static dot_t trail[TRAIL_MAX];
static int trail_n, trail_at, trail_row; /* 0x93588, 0x9357e, 0x73adc */
static line_t shot;
static int shots_left, hit_frame = -1, hit_sx, hit_sy;
static int fx_of; /* the weapon's entry of 0x73ade */
static int cam_x0, cam_y0, cam_z0;
static int fire_x, fire_y, fire_z;
static int shooter = -1; /* 0x8c2cc's unit firing */
static int shot_acc;     /* 0x73a9e */
static bool reacting;   /* 0x73a5e: a reaction shot */
static bool follow_on = true; /* 0x73aa2 */
static int fire_power, fire_dtype; /* the shot's: 0x73a62, 0x73a64 */
static bool throwing;  /* the flight a throw (0x73abc) */
static int keep_ax, keep_ay, keep_az; /* 0x80cd4: the auto's place */
static bool firing;

bool tc_firing(void) { return firing; }

static void trail_push(const line_t *l)
{
    if (trail_n <= 0)
        return;
    if (++trail_at >= trail_n)
        trail_at = 0;
    const int a = l->y & 15, b = l->x & 15; /* 0x54, 0x58 */
    dot_t *d = &trail[trail_at];
    d->sx_off = 16 + a - b;
    d->y_off = l->z % 24 + (a + b) / 2;
    d->shadow_off = 23 + (a + b) / 2;
    d->x = l->cx, d->y = l->cy, d->z = l->cl;
}

/* the screen's place of the line's voxel (0x27470), false off the map's view */
static bool on_screen(const line_t *l, int *sx, int *sy)
{
    const int dx = l->cx - tc_cam_x, dy = l->cy - tc_cam_y;
    const int a = l->y & 15, b = l->x & 15;
    *sy = -32 + (dx + dy) * 8 + l->z % 24 + (a + b) / 2 + (l->cl - tc_cam_z) * 24;
    *sx = 0x120 - dx * 16 + dy * 16 + 16 + a - b;
    return *sy >= 0 && *sy < 0x90 && *sx >= 0 && *sx < GS_W;
}

/* the view following the shot (0x274ed) */
static void follow(const line_t *l)
{
    int sx, sy;
    if (!follow_on)
        return;
    tc_cam_z = l->cl;
    on_screen(l, &sx, &sy);
    if (sx < 0)
        tc_cam_x += 10, tc_cam_y -= 10;
    if (sx >= GS_W)
        tc_cam_x -= 10, tc_cam_y += 10;
    if (sy < 0)
        tc_cam_x -= 9, tc_cam_y -= 9;
    if (sy >= 0x90)
        tc_cam_x += 9, tc_cam_y += 9;
}

static bool has_ammo(void)
{
    const uint8_t *ref = ref_of(shooter);
    if (own >= 0)
        return ref[0x76] != 0;
    const uint8_t *o = tc_obdata(hand_type);
    if (o && (int8_t)o[0x1f] != -1)
        return true;
    return clip >= 0 && tc_obpos[clip][0] != 0xff && tc_obpos[clip][8];
}

static void use_round(void)
{
    uint8_t *ref = ref_of(shooter);
    if (own >= 0) {
        if (ref[0x76])
            ref[0x76]--;
        return;
    }
    const uint8_t *o = tc_obdata(hand_type);
    if (o && (int8_t)o[0x1f] == -1 && clip >= 0) {
        uint8_t *c = tc_obpos[clip];
        if (c[8] && !--c[8])
            c[0] = 0xff;
    }
}

static void shot_begin(void)
{
    tc_sound(fx[fx_of * 8 + 2]); /* 0x270ce: the weapon's own (0x9358c) */
    start_of(shooter);
    ax = keep_ax, ay = keep_ay, az = keep_az;
    spread(shot_acc);
    shot = (line_t){.y = sy0, .x = sx0, .z = sz0, .ty = ay, .tx = ax, .tz = az};
    line_init(&shot, true);
    trail_n = trails[trail_row * 36];
    if (trail_n > TRAIL_MAX)
        trail_n = TRAIL_MAX;
    trail_at = 0;
    for (int i = 0; i < TRAIL_MAX; ++i)
        trail[i].z = -1;
    hit_frame = -1;
}

static void shots_end(void)
{
    uint8_t *ref = ref_of(shooter);
    ref[0x6f] = 0;
    firing = false;
    tc_cam_x = cam_x0, tc_cam_y = cam_y0, tc_cam_z = cam_z0;
    tc_sight(shooter);
    if (reacting)
        return;
    if (!ref[0xd] || !(tc_unipos[shooter][0xa] & 2)) {
        tc_state = 0;
        tc_cursor_mode = 0;
        return;
    }
    if (tc_react(shooter)) { /* 0x22ea0 */
        tc_sight(shooter);
        if (!ref[0xd] || !(tc_unipos[shooter][0xa] & 2)) {
            tc_state = 0;
            tc_cursor_mode = 0;
        }
    }
}

/* the shot's end: what it hit (0x22c92) */
static void shot_land(void)
{
    if ((fire_dtype == 1 || fire_dtype == 2 || fire_dtype == 5) && (shot.part == 1 || shot.part == 2))
        before_wall(&shot); /* 0x22cda */
    const line_t *l = &shot;
    use_round();
    lights_ambient = lights_units = false;
    if (fire_dtype == 1 || fire_dtype == 2 || fire_dtype == 5) {
        if (l->hit) { /* 0x20a10 */
            if (fire_dtype == 2)
                tc_explode(l->cx, l->cy, l->cl, fire_power, fire_power / 20, 0);
            else if (fire_dtype == 5)
                tc_explode(l->cx, l->cy, l->cl, fire_power, fire_power / 20, 6);
            else { /* 0x43b70, 0x437f0 */
                if (l->hit == 2)
                    tc_burn(l->unit);
                tc_explode(l->cx, l->cy, l->cl, fire_power, fire_power / (reacting ? 40 : 30), 5);
                tc_fire_effects();
            }
        }
    } else {
        shot_power = fire_power;
        shot_dtype = fire_dtype;
        if (l->hit == 1)
            wreck(l->cx, l->cy, l->cl, l->part);
        if (l->hit == 2) {
            const uint8_t *ref = ref_of(l->unit);
            tc_hurt(l->unit, side_hit(l->x & 15, l->y & 15, ref[0xa] & 7), l->body, fire_power,
                    fire_dtype, shooter);
            lights_units = true;
        }
    }
    /* 0x22e4f: a cyberdisc shot down blows up where it was hit (120, reach 6) */
    if (l->hit == 2 && l->unit >= 0 && !(tc_unipos[l->unit][0xa] & 2) && ref_of(l->unit)[0] == 0xe) {
        tc_explode(l->cx, l->cy, l->cl, 120, 6, 0);
        lights_ambient = lights_units = true;
    }
    if (lights_ambient)
        tc_light_ambient();
    if (lights_units || lights_ambient)
        tc_light_units();
}

static void throw_land(void);

static void next_or_end(void)
{
    if (--shots_left > 0 && has_ammo() && (tc_unipos[shooter][0xa] & 2)) {
        shot_begin();
        return;
    }
    if (shots_left > 0 && !has_ammo())
        tc_message(4);
    shots_end();
}

/* a frame of the flight: twice the original's steps a picture */
void tc_fire_frame(void)
{
    if (!firing)
        return;
    if (hit_frame >= 0) {
        if (++hit_frame < HIT_FRAMES)
            return;
        hit_frame = -1;
        shot_land();
        next_or_end();
        return;
    }
    for (int k = 0; k < shot_steps(); ++k) {
        const bool more = line_step(&shot);
        if (throwing) {
            follow(&shot);
            trail_push(&shot);
            if (!more)
                throw_land();
            if (!more)
                return;
            continue;
        }
        if (!more && !shot.hit) { /* off the map */
            shot_land();
            next_or_end();
            return;
        }
        follow(&shot);
        trail_push(&shot);
        if (!more && fx[fx_of * 8 + 4]) /* 0x27a13: the hit's (0x9358a) */
            tc_sound(fx[fx_of * 8 + 4]);
        if (!more) {
            if (fx[fx_of * 8 + 6] && fire_dtype != 1 && fire_dtype != 2) {
                on_screen(&shot, &hit_sx, &hit_sy);
                hit_frame = 0;
                return;
            }
            shot_land();
            next_or_end();
            return;
        }
    }
}

/* the trail's dots in a tile (0x3ffd0) */
void tc_fire_tile(int sy, int sx, int x, int y, int z)
{
    if (!firing || hit_frame >= 0 || trail_n <= 0)
        return;
    if (throwing) { /* 0x3ffd0: the item and its shadow */
        const dot_t *d = &trail[trail_at];
        if (d->z == z && d->x == x && d->y == y) {
            const uint8_t *o = tc_obdata(tc_obpos[weapon][0]);
            if (o) {
                tc_floorob(o[0x15], sy + d->shadow_off - 32, sx + d->sx_off - 16, 16);
                tc_floorob(o[0x15], sy + d->y_off - 32, sx + d->sx_off - 16, 0);
            }
        }
        return;
    }
    const uint8_t *row = trails + trail_row * 36;
    int i = trail_at;
    for (int k = 0; k < trail_n; ++k) {
        const dot_t *d = &trail[i];
        const int pic = row[1 + k];
        if (d->z == z && d->x == x && d->y == y && pic != 0xff && pic < 37) {
            const uint8_t *dp = dots + pic * 9;
            for (int pass = 0; pass < 2; ++pass) {
                const int oy = sy + (pass ? d->y_off : d->shadow_off) - 1, ox = sx + d->sx_off - 1;
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c) {
                        const int px = ox + c, py = oy + r;
                        if (!dp[r * 3 + c] || px < 0 || px >= 0x13d || py < 0 || py >= 0x8d)
                            continue;
                        gs_fb[py * GS_W + px] = pass ? dp[r * 3 + c] : 0x0f;
                    }
            }
        }
        if (--i < 0)
            i = trail_n - 1;
    }
}

/* the hit's pictures over the map (0x20680) */
void tc_fire_draw(void)
{
    if (!firing || hit_frame < 0)
        return;
    const int f = fx[fx_of * 8 + 6] * 10 + 16 + hit_frame;
    tc_sprite(tc_smoke(f), hit_sx - 16, hit_sy - 16, 32);
}

/* ---- the throw ---- */

static int last_part = -1; /* 0x93598 of the last line tried */

/* 0x26fc0 tried for a throw to the tile */
static bool try_arc(int x, int y, int z)
{
    line_t l = {.y = sy0, .x = sx0, .z = sz0, .ty = ay, .tx = ax, .tz = az, .thrown = true};
    line_init(&l, false);
    line_run(&l);
    last_part = l.hit == 1 ? l.part : -1;
    return l.cx == x && l.cy == y && l.cl == z && l.hit;
}

/* 0x45ba0: the lowest arc, its height halved to the place's */
static bool arc_low(int x, int y, int z, int dz)
{
    const int h = arc_h;
    arc.zdir = -1;
    arc_set(0, h);
    int r = arc_height(h);
    arc_dir = r < dz ? 1 : -1;
    int lo = 0, hi = h, v = h / 2;
    for (int k = 0; k < 64; ++k) {
        arc_v = v;
        arc.zdir = arc_dir;
        arc_set(v, h);
        r = arc_height(h);
        if (v == lo || v == hi)
            break;
        int sum;
        if (r > dz) {
            if (arc_dir == -1)
                sum = v + hi, lo = v;
            else
                sum = lo + v, hi = v;
            v = sum / 2 + sum % 2;
        } else if (r < dz) {
            if (arc_dir == -1)
                sum = lo + v, hi = v;
            else
                sum = hi + v, lo = v;
            v = sum / 2 + sum % 2;
        }
        if (r == dz)
            break;
    }
    arc_v = v;
    arc.zdir = arc_dir;
    arc_set(v, h);
    return try_arc(x, y, z);
}

/* 0x458a0: steeper arcs, softer throws */
static bool arc_high(int x, int y, int z, int dz)
{
    const int h = arc_h;
    int best = -1, best_s = 0, mode = 0;
    bool ok = false;
    for (int attempt = 0;;) {
        int pct = 100;
        arc_dir = -1;
        arc_v = h;
        for (int k = 0; k < 256; ++k) {
            arc.zdir = arc_dir;
            arc_set(arc_v, h);
            const int r = arc_height(h);
            if (r == 0x7d00)
                break;
            if (r < dz) {
                if (mode == 0) {
                    pct -= 10;
                    if (pct <= 0)
                        break;
                    arc_v = h * 100 / pct;
                } else {
                    arc_v++;
                    mode = 2;
                }
            } else if (r > dz) {
                if (mode == 2 || pct >= 100)
                    break;
                ++pct;
                arc_v = h * 100 / pct;
                mode = 1;
            } else {
                break;
            }
        }
        arc.zdir = arc_dir;
        arc_set(arc_v, h);
        ok = try_arc(x, y, z);
        if (ok)
            best = arc_v, best_s = strength;
        if (!(attempt && ok)) {
            const int old = strength;
            strength = ok ? strength / 2 + strength % 2 : (strength / 4 ? strength / 4 : 1);
            for (int k = 0; k < 64 && arc_range(dz) < h; ++k) {
                const int sum = old + strength;
                strength = sum / 2 + sum % 2;
            }
            if (old == strength)
                break;
        }
        ++attempt;
        if (attempt < 2)
            continue;
        if (last_part == -1 && attempt < 5)
            continue;
        if (best == -1 && attempt < 5)
            continue;
        break;
    }
    if (best != -1 && !ok)
        arc_v = best, ok = true, strength = best_s;
    return ok;
}

/* 0x45720 / 0x45760: the arc to the tile's floor, false with the message */
static bool aim_throw(int x, int y, int z)
{
    az = z * 24 + 23, ay = y * 16 + 8, ax = x * 16 + 8;
    const int a = sy0 > ay ? sy0 - ay : ay - sy0, b = sx0 > ax ? sx0 - ax : ax - sx0;
    arc_h = a > b ? a : b;
    if (!arc_h) {
        tc_message(12);
        return false;
    }
    const int dz = az - sz0;
    if (arc_range(dz) < arc_h) {
        tc_message(11);
        return false;
    }
    if (!arc_low(x, y, z, dz) && !arc_high(x, y, z, dz)) {
        tc_message(12);
        return false;
    }
    arc.zdir = arc_dir;
    arc_set(arc_v, arc_h);
    return true;
}

/* 0x25060 */
static void throw_click(const act_t *a)
{
    uint8_t *ref = ref_of(tc_selected);
    if (weapon < 0)
        return;
    fire_x = tc_cam_x + tc_cursor_x;
    fire_y = tc_cam_y + tc_cursor_y;
    fire_z = tc_cam_z;
    if (fire_x < 0 || fire_y < 0 || fire_x >= tc_w || fire_y >= tc_l)
        return;
    const uint8_t *p = tc_unipos[tc_selected];
    tc_turn_to(tc_facing((int8_t)p[0], (int8_t)p[1], fire_x, fire_y));
    if (ref[0xc] < a->tu) {
        tc_message(1);
        return;
    }
    start_of(tc_selected);
    strength = ref[0x11];
    const uint8_t *o = tc_obdata(tc_obpos[weapon][0]);
    weight = o ? o[0x2b] : 0;
    if (!aim_throw(fire_x, fire_y, fire_z))
        return;
    ref[0xc] = (uint8_t)(ref[0xc] - a->tu);
    spread(a->acc);
    cam_x0 = tc_cam_x, cam_y0 = tc_cam_y, cam_z0 = tc_cam_z;
    shot = (line_t){.y = sy0, .x = sx0, .z = sz0, .ty = ay, .tx = ax, .tz = az, .thrown = true};
    line_init(&shot, true);
    tc_sound(0x31); /* 0x2530c: the throw */
    throwing = true;
    firing = true;
    shots_left = 1;
    trail_n = 1;
    trail_at = 0;
    trail[0].z = -1;
    hit_frame = -1;
}

/* 0x2532b: the item down where the throw ended */
static void throw_land(void)
{
    tc_sound(0x1e); /* 0x25326: the item down */
    if (shot.part == 1 || shot.part == 2)
        before_wall(&shot); /* 0x25365 */
    uint8_t *ref = ref_of(shooter);
    uint8_t *o = tc_obpos[weapon];
    const int slot = o[5];
    o[4] = 0xff;
    o[1] = (uint8_t)shot.cx, o[2] = (uint8_t)shot.cy, o[3] = (uint8_t)shot.cl;
    const uint8_t *d = tc_obdata(o[0]);
    if (d && d[0x2c])
        o[9] = (uint8_t)shooter;
    tc_items_fall(shot.cx, shot.cy, shot.cl);
    o[0xb] = (uint8_t)tc_floor_height((int8_t)o[1], (int8_t)o[2], (int8_t)o[3]);
    const int sec = tc_inv_section(shooter, slot);
    if (sec == 3)
        ref[0x35] = 0xff;
    if (sec == 2)
        ref[0x36] = 0xff;
    ref[0x53]++;
    if (o[0] == 0x1b) /* the electro-flare */
        tc_light_ambient();
    tc_light_units();
    throwing = false;
    weapon = -1;
    shots_end();
    if (tc_state)
        tc_state = 1;
    tc_cursor_mode = 0;
}

/* ---- priming (0x351c0) ---- */

/* 0x36270: the turns before it goes off, -1 none */
static int prime_dialog(void)
{
    tc_draw_screen();
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 8; ++c) {
            const int x = 0x40 + 24 * c, y = 0x40 + 24 * r;
            tc_box(y, x, 0x17, 0x17, 2);
            char s[4];
            snprintf(s, sizeof(s), "%d", r * 8 + c);
            tc_text(x + 2, y + 6, 0x10, s, true);
        }
    tc_box(0x28, 0x40, 0x17, 0xbf, 1);
    tc_text_center(0xa0, 0x2e, 0x10, tc_str(54), true);
    gs_input in = {0};
    unsigned held = ~0u;
    while (plat_running()) {
        plat_poll(&in);
        gs_ui_present(&in);
        const unsigned clicked = in.buttons & ~held;
        held = in.buttons;
        if (clicked & GS_MOUSE_LEFT) {
            const int mx = in.mouse_x, my = in.mouse_y;
            if (my > 0x3f && my < 0x88 && mx > 0x3f && mx < 0x100)
                return (my - 0x40) / 24 * 8 + (mx - 0x40) / 24;
            return -1;
        }
        if (clicked || in.pressed_count)
            return -1;
    }
    return -1;
}

static void prime(void)
{
    uint8_t *ref = ref_of(tc_selected);
    if (hover < 0 || weapon < 0)
        return;
    if (ref[0xc] < menu[hover].tu) {
        tc_message(1);
        return;
    }
    uint8_t *o = tc_obpos[weapon];
    const uint8_t *d = tc_obdata(o[0]);
    if (d && d[0x2c] == 2) { /* a proximity grenade */
        o[8] = 1;
        tc_message(8);
        tc_mine_set(weapon);
    } else {
        const int n = prime_dialog();
        if (n < 0)
            return;
        o[8] = (uint8_t)(tc_halfturn + n);
    }
    ref[0xc] = (uint8_t)(ref[0xc] - menu[hover].tu);
}

/* 0x22910 / 0x249c0: a click while aiming */
void tc_fire_click(unsigned clicked)
{
    if (clicked & GS_MOUSE_RIGHT) {
        tc_state = 1;
        tc_cursor_mode = 0;
        return;
    }
    if (!(clicked & GS_MOUSE_LEFT) || !tc_cursor_on || tc_selected < 0 || hover < 0 ||
        hover >= menu_n)
        return;
    uint8_t *ref = ref_of(tc_selected);
    const act_t *a = &menu[hover];
    if (ref[0xc] < a->tu) {
        tc_message(1);
        return;
    }
    shooter = tc_selected;
    if (tc_state == 7) {
        throw_click(a);
        return;
    }
    if (!has_ammo()) {
        tc_message(4);
        return;
    }
    fire_x = tc_cam_x + tc_cursor_x;
    fire_y = tc_cam_y + tc_cursor_y;
    fire_z = tc_cam_z;
    if (fire_x < 0 || fire_y < 0 || fire_x >= tc_w || fire_y >= tc_l)
        return;
    /* 0x22f90: turned to it */
    const uint8_t *p = tc_unipos[tc_selected];
    tc_turn_to(tc_facing((int8_t)p[0], (int8_t)p[1], fire_x, fire_y));
    if (ref[0xc] < a->tu) {
        tc_message(1);
        return;
    }
    start_of(tc_selected);
    if (!aim_at(fire_x, fire_y, fire_z, false)) {
        tc_message(7);
        return;
    }
    keep_ax = ax, keep_ay = ay, keep_az = az;
    ref[0xc] = (uint8_t)(ref[0xc] - a->tu);
    ref[0x6f] = 1;
    shot_acc = a->acc;
    follow_on = true;
    fire_power = a->power;
    fire_dtype = a->dtype;
    throwing = false;
    shots_left = tc_state == 5 ? 3 : 1;
    fx_of = own >= 0 ? kinds[(own < 8 ? own : 0) * 20 + 2] : hand_type;
    if (fx_of < 0 || fx_of >= 80)
        fx_of = 0;
    trail_row = fx[fx_of * 8];
    if (trail_row > 10)
        trail_row = 0;
    cam_x0 = tc_cam_x, cam_y0 = tc_cam_y, cam_z0 = tc_cam_z;
    firing = true;
    shot_begin();
}

/* ---- the blaster launcher's flight (0x40270) ---- */

/* the waypoints from the eye (0x402b2) */
static void blaster_begin(void)
{
    start_of(tc_selected);
    way_n = 0;
    way_v[0][0] = sy0, way_v[0][1] = sx0, way_v[0][2] = sz0;
}

static uint8_t *icons;         /* UFOGRAPH/SPICONS.DAT: 32 by 24 a picture */
static size_t icons_size;

/* the waypoints' marks in a tile (0x3fdca) and the launch's button (0x3e760) */
void tc_waypoints_tile(int sy, int sx, int x, int y, int z)
{
    if (tc_state != 12)
        return;
    for (int i = 1; i <= way_n; ++i)
        if (way_v[i][1] >> 4 == x && way_v[i][0] >> 4 == y && way_v[i][2] / 24 == z) {
            tc_sprite(tc_cursor_frame(7), sx, sy, 32);
            if (sy > 0 && sy < 0x88 && sx > 0 && sx < 0x131)
                tc_number(sx + 7, sy, i, 0x10);
        }
}

void tc_waypoints_draw(void)
{
    if (tc_state != 12 || !way_n)
        return;
    if (!icons)
        icons = tc_load("ufograph/spicons.dat", &icons_size);
    if (!icons || icons_size < 32 * 24)
        return;
    for (int j = 0; j < 24; ++j)
        for (int i = 0; i < 32; ++i)
            if (icons[j * 32 + i])
                gs_fb[(8 + j) * GS_W + 288 + i] = icons[j * 32 + i];
}

/* the flight along the waypoints, the last leg on to what it hits; its
 * blast (0x20a10, reach 10) there */
static void blaster_fly(int u, int type, int power, bool follow_it)
{
    uint8_t *ref = ref_of(u);
    shooter = u;
    fx_of = type;
    if (fx_of < 0 || fx_of >= 80)
        fx_of = 0;
    trail_row = fx[fx_of * 8];
    if (trail_row > 10)
        trail_row = 0;
    cam_x0 = tc_cam_x, cam_y0 = tc_cam_y, cam_z0 = tc_cam_z;
    follow_on = follow_it;
    firing = true;
    throwing = false;
    gs_input in = {0};
    const int legs = way_n;
    way_n = 0; /* 0x404ad: the marks and the button gone */
    for (int leg = 0; leg < legs && plat_running(); ++leg) {
        const bool last = leg == legs - 1;
        shot = (line_t){.y = way_v[leg][0], .x = way_v[leg][1], .z = way_v[leg][2],
                        .ty = way_v[leg + 1][0], .tx = way_v[leg + 1][1], .tz = way_v[leg + 1][2]};
        line_init(&shot, last);
        tc_sound(fx[fx_of * 8 + 2]); /* 0x26fc0's, each leg */
        if (leg)
            shot.first = false;
        trail_n = trails[trail_row * 36];
        if (trail_n > TRAIL_MAX)
            trail_n = TRAIL_MAX;
        trail_at = 0;
        for (int i = 0; i < TRAIL_MAX; ++i)
            trail[i].z = -1;
        hit_frame = -1;
        bool more = true;
        while (more && plat_running()) {
            const uint32_t t0 = plat_ms();
            for (int k = 0; k < shot_steps() && more; ++k) {
                more = line_step(&shot);
                follow(&shot);
                trail_push(&shot);
            }
            tc_draw_screen();
            do {
                plat_poll(&in);
                gs_ui_present(&in);
            } while (plat_running() && (uint32_t)(plat_ms() - t0) < 20);
        }
        if (shot.hit) {
            if (shot.part == 1 || shot.part == 2)
                before_wall(&shot); /* 0x405ad, 0x1a5db */
            tc_explode(shot.cx, shot.cy, shot.cl, power, 10, 0);
            break;
        }
        if (own < 0 && clip >= 0) /* 0x405f7 */
            tc_obpos[clip][0] = 0xff;
    }
    firing = false;
    tc_cam_x = cam_x0, tc_cam_y = cam_y0, tc_cam_z = cam_z0;
    ref[0x6f] = 0;
}

static void blaster_click(unsigned clicked, int mx, int my)
{
    uint8_t *ref = ref_of(tc_selected);
    if (clicked & GS_MOUSE_RIGHT) { /* the last waypoint off, else out */
        if (way_n)
            way_n--;
        else
            tc_state = 1, tc_cursor_mode = 0;
        return;
    }
    if (!(clicked & GS_MOUSE_LEFT))
        return;
    if (mx >= 0x120 && mx < 0x13b && my >= 8 && my <= 0x1f && way_n) { /* the launch */
        if (ref[0xc] < blaster_act.tu) {
            tc_message(1);
            return;
        }
        shooter = tc_selected;
        if (!has_ammo()) {
            tc_message(4);
        } else {
            ref[0xc] = (uint8_t)(ref[0xc] - blaster_act.tu);
            use_round();
            blaster_fly(tc_selected, own >= 0 ? kinds[(own < 8 ? own : 0) * 20 + 2] : hand_type,
                        blaster_act.power, true);
        }
        way_n = 0;
        tc_state = 1;
        tc_cursor_mode = 0;
        if (tc_unipos[tc_selected][0xa] & 2)
            tc_sight(tc_selected);
        return;
    }
    if (!tc_cursor_on || way_n >= 10)
        return;
    if (ref[0xc] < blaster_act.tu) {
        tc_message(1);
        return;
    }
    way_n++;
    way_v[way_n][0] = (tc_cam_y + tc_cursor_y) * 16 + 8;
    way_v[way_n][1] = (tc_cam_x + tc_cursor_x) * 16 + 8;
    way_v[way_n][2] = tc_cam_z * 24 + 8;
}

/* 0x1acb0: the missile's way through the waypoints (from the unit's eye)
 * ends at (x, y, z), its last leg reaching the place or hitting a unit
 * there; the legs before stopped by anything hit */
bool tc_ai_blaster_way(int u, const int (*pts)[3], int n, int x, int y, int z)
{
    start_of(u);
    int from[3] = {sy0, sx0, sz0};
    bool ok = false;
    for (int leg = 0; leg < n; ++leg) {
        line_t l = {.y = from[0], .x = from[1], .z = from[2],
                    .ty = pts[leg][0], .tx = pts[leg][1], .tz = pts[leg][2]};
        line_init(&l, false);
        line_run(&l);
        if (leg == n - 1 && (l.reached || (l.hit == 2 && l.cx == x && l.cy == y && l.cl == z)))
            ok = true;
        if (l.hit)
            break;
        from[0] = pts[leg][0], from[1] = pts[leg][1], from[2] = pts[leg][2];
    }
    return ok;
}

/* 0x1a4d0: the alien's missile along its waypoints (0x935b0 ...), the
 * camera on the alien when X-COM sees it, else on the target */
void tc_ai_blaster(int u, int type, int power, const int (*pts)[3], int n, bool seen)
{
    start_of(u);
    way_v[0][0] = sy0, way_v[0][1] = sx0, way_v[0][2] = sz0;
    if (n > 10)
        n = 10;
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < 3; ++k)
            way_v[i + 1][k] = pts[i][k];
    way_n = n;
    const int s_own = own, s_clip = clip;
    own = -1, clip = -1;
    blaster_fly(u, type, power, seen);
    own = s_own, clip = s_clip;
}

/* ---- reaction fire (0x257c0) ---- */

#define REACTORS 20
bool tc_react_seen; /* the actor seen by one of them (0x73aa0 cleared) */
static int reactors[REACTORS + 1]; /* 0x93288 */

/* 0x25b10: the unit could take a snap shot now */
static bool can_react(int u)
{
    const uint8_t *ref = ref_of(u);
    const int tumax = ref[0x19];
    if (ref[0x75] != 0xff) {
        if (!ref[0x76] || ref[0] == 9)
            return false;
        const int pct = tc_le16(kinds + (ref[0x75] < 8 ? ref[0x75] : 0) * 20 + 8);
        return pct && ref[0xc] >= pct * tumax / 100;
    }
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[4] != u || o[5] > 1)
            continue;
        if (tc_unipos[u][9] == 0 && o[0] >= 0x22 && o[0] <= 0x31 && !tc_mission[0x76 + o[0]])
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        if (!d || !d[0x2e])
            continue;
        bool ammo = (int8_t)d[0x1f] != -1;
        for (int k = 0; !ammo && k < TC_ITEMS; ++k)
            if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == i && tc_obpos[k][8])
                ammo = true;
        if (ammo && d[0x24] && ref[0xc] >= d[0x24] * tumax / 100)
            return true;
    }
    return false;
}

bool tc_can_react(int u) { return can_react(u); }

/* 0x25880: the other side's units that see the actor and could shoot */
static void reactors_find(int actor)
{
    int n = 0;
    const uint8_t *a = tc_unipos[actor];
    const int ax0 = (int8_t)a[0], ay0 = (int8_t)a[1], az0 = (int8_t)a[2];
    for (int u = 0; u < TC_UNITS && n < REACTORS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[9] == tc_side)
            continue;
        const int x = (int8_t)p[0], y = (int8_t)p[1];
        if (tc_distance(x, y, ax0, ay0) > 40)
            continue;
        if (!tc_ahead_of(x, y, ax0, ay0, ref_of(u)[0xa]) && !(p[0xa] & 0x80))
            continue;
        if (!tc_los(x, y, (int8_t)p[2], ax0, ay0, az0)) /* 0x49710 */
            continue;
        bool ok = tc_distance(x, y, ax0, ay0) < 19;
        if (!ok) {
            const int i = (az0 * tc_w + ax0) * tc_l + ay0;
            const int l = tc_light[i] < tc_light2[i] ? tc_light[i] : tc_light2[i];
            ok = l < 10;
        }
        if (!ok)
            continue;
        tc_unipos[actor][0xa] |= 1;
        tc_react_seen = true; /* 0x25a88 */
        if (!can_react(u) || tc_side == 2)
            continue;
        start_of(u);
        if (aim_unit(actor)) /* 0x45440 */
            reactors[n++] = u;
    }
    reactors[n] = -1;
}

/* 0x25ce0: the quickest of them, else the actor itself */
static int reactor_pick(int actor)
{
    int best = -1, score = -1;
    for (int i = 0; reactors[i] >= 0; ++i) {
        const int u = reactors[i];
        const uint8_t *ref = ref_of(u);
        if (!ref[0xd] || !(tc_unipos[u][0xa] & 2) || !can_react(u))
            continue;
        const int s = ref[0x19] ? ref[0xc] * ref[0x10] / ref[0x19] : 0;
        if (s > score)
            score = s, best = u;
    }
    const uint8_t *ref = ref_of(actor);
    const int mine = ref[0x19] ? ref[0xc] * ref[0x10] / ref[0x19] : 0;
    if (mine > score)
        return actor;
    if (best >= 0 && tc_unipos[best][9] == 0)
        ref_of(best)[0x50]++;
    return best;
}

/* the shot of mode (1 auto, 2 snap, 3 aimed) by r at the target, played out
 * here: its own weapon, else a firearm in a hand with ammunition and the
 * time units for it (the hand last used first), false with none or no line
 * to the target; the time units spent (0x25db0's snap shot, 0x175c0's) */
static int place_x, place_y, place_z; /* a place shot at (target -1) */
static bool berserk;                   /* 0x37bf0's shots */

static bool shoot(int r, int target, int mode)
{
    uint8_t *ref = ref_of(r);
    const uint8_t *p = tc_unipos[r];
    uint8_t place[3] = {(uint8_t)place_x, (uint8_t)place_y, (uint8_t)place_z};
    const uint8_t *a = target >= 0 ? tc_unipos[target] : place;
    const int s = mode - 1;
    if (reacting)
        ref[0xa] = (uint8_t)tc_facing((int8_t)p[0], (int8_t)p[1], (int8_t)a[0], (int8_t)a[1]);
    start_of(r);
    if (target >= 0) {
        if (!aim_unit(target))
            return false;
    } else if (tile(place_z, place_x, place_y)[3]) {
        if (!aim_object(place_x, place_y, place_z))
            return false;
    } else { /* a berserk unit's place: its middle */
        ax = place_x * 16 + 8, ay = place_y * 16 + 8, az = place_z * 24 + 12;
    }
    const int s_weapon = weapon, s_clip = clip, s_own = own, s_type = hand_type, s_fx = fx_of;
    const int tumax = ref[0x19];
    int acc;
    weapon = clip = -1;
    own = ref[0x75] != 0xff ? (ref[0x75] < 8 ? ref[0x75] : 0) : -1;
    if (own >= 0) {
        static const uint8_t at[3] = {10, 6, 14}; /* auto, snap, aimed */
        const uint8_t *k = kinds + own * 20;
        const int tu = tc_le16(k + at[s] + 2) * tumax / 100;
        if (!tc_le16(k + at[s]) || ref[0xc] < tu) {
            own = s_own;
            return false;
        }
        fx_of = k[2];
        fire_dtype = (int16_t)tc_le16(k);
        fire_power = tc_le16(k + 4);
        ref[0xc] = (uint8_t)(ref[0xc] - tu);
        acc = ref[0x1a] ? ref[0xd] * 25 / ref[0x1a] + 75 : 75;
        acc = ref[0x17] * acc / 100 * tc_le16(k + at[s]) / 100;
    } else {
        const int last = (ref[0x78] >> 5) & 1;
        int pick = -1, pick_clip = -1;
        for (int i = 0; i < TC_ITEMS; ++i) {
            const uint8_t *o = tc_obpos[i];
            if (o[0] == 0xff || (int8_t)o[4] != r || o[5] > 1 || tc_le16(o + 6) != -1)
                continue;
            const uint8_t *d = tc_obdata(o[0]);
            if (!d || !d[0x2e] || !d[0x23 + s] || d[0x23 + s] * tumax / 100 > ref[0xc])
                continue;
            int c = -1;
            if ((int8_t)d[0x1f] == -1) {
                for (int k = 0; k < TC_ITEMS && c < 0; ++k)
                    if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == i && tc_obpos[k][8])
                        c = k;
                if (c < 0)
                    continue;
            }
            if (pick < 0 || o[5] == last)
                pick = i, pick_clip = c;
            if (o[5] == last)
                break;
        }
        if (pick < 0) {
            weapon = s_weapon, clip = s_clip, own = s_own, hand_type = s_type, fx_of = s_fx;
            return false;
        }
        weapon = pick, clip = pick_clip, hand_type = tc_obpos[pick][0], fx_of = hand_type;
        const uint8_t *d = tc_obdata(hand_type);
        const uint8_t *cd = clip >= 0 ? tc_obdata(tc_obpos[clip][0]) : d;
        fire_power = cd ? cd[0x16] : 0;
        fire_dtype = cd ? (int8_t)cd[0x1f] : 0;
        const int slot = tc_obpos[pick][5];
        if (slot == 0)
            ref[0x78] |= 0x20;
        else
            ref[0x78] &= (uint8_t)~0x20;
        acc = unit_accuracy(ref, d, slot ? 0 : 1) * d[0x20 + s] / 100;
        ref[0xc] = (uint8_t)(ref[0xc] - d[0x23 + s] * tumax / 100);
    }
    if (fx_of < 0 || fx_of >= 80)
        fx_of = 0;
    trail_row = fx[fx_of * 8];
    if (trail_row > 10)
        trail_row = 0;
    cam_x0 = tc_cam_x, cam_y0 = tc_cam_y, cam_z0 = tc_cam_z;
    follow_on = (p[0xa] & 1) != 0;
    if (follow_on)
        tc_view_on((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
    else if (!reacting) /* 0x17721: the view on the target, not following */
        tc_view_on((int8_t)a[0], (int8_t)a[1], (int8_t)a[2]);
    ref[0x6f] = 1;
    keep_ax = ax, keep_ay = ay, keep_az = az;
    shot_acc = acc;
    shooter = r;
    shots_left = mode == 1 ? 3 : 1;
    if (berserk) { /* 0x37cce: half the accuracy, a snap shot's three rounds */
        shot_acc = acc / 2;
        shots_left = mode == 2 ? 3 : 1;
    }
    throwing = false;
    firing = true;
    shot_begin();
    gs_input in = {0};
    while (firing && plat_running()) { /* the shot played out here */
        const uint32_t t0 = plat_ms();
        tc_fire_frame();
        tc_draw_screen();
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 20);
    }
    follow_on = true;
    weapon = s_weapon, clip = s_clip, own = s_own, hand_type = s_type, fx_of = s_fx;
    return true;
}

/* ---- the aliens' shooting (tc_ai.c) ---- */

/* 0x17ba0 / 0x18ae0's: the unit's firearm, its own weapon else one with
 * ammunition in a hand; its auto, snap and aimed shots' time units' percents
 * (0 none) */
bool tc_ai_weapon(int u, int pct[3])
{
    const uint8_t *ref = ref_of(u);
    pct[0] = pct[1] = pct[2] = 0;
    if (ref[0x75] != 0xff) {
        if (!ref[0x76] || ref[0] == 9)
            return false;
        const uint8_t *k = kinds + (ref[0x75] < 8 ? ref[0x75] : 0) * 20;
        if (tc_le16(k + 0x12))
            return false;
        pct[0] = tc_le16(k + 10) ? tc_le16(k + 12) : 0;
        pct[1] = tc_le16(k + 6) ? tc_le16(k + 8) : 0;
        pct[2] = tc_le16(k + 14) ? tc_le16(k + 16) : 0;
        return pct[0] || pct[1] || pct[2];
    }
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[4] != u || o[5] > 1 || tc_le16(o + 6) != -1)
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        if (!d || !d[0x2e] || d[0x33])
            continue;
        bool ammo = (int8_t)d[0x1f] != -1;
        for (int k = 0; !ammo && k < TC_ITEMS; ++k)
            if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == i && tc_obpos[k][8])
                ammo = true;
        if (!ammo)
            continue;
        for (int s = 0; s < 3; ++s)
            if (d[0x23 + s] > pct[s])
                pct[s] = d[0x23 + s];
    }
    return pct[0] || pct[1] || pct[2];
}

/* a field of a kind's own weapon (0x73e6e, 20 bytes a kind) */
int tc_kind_field(int kind, int off)
{
    return tc_le16(kinds + (kind >= 0 && kind < 8 ? kind : 0) * 20 + off);
}

/* 0x17ba0's 0x73a62 for the unit's own weapon */
int tc_ai_own_power(int u)
{
    const uint8_t *ref = ref_of(u);
    return tc_le16(kinds + (ref[0x75] < 8 ? ref[0x75] : 0) * 20 + 4);
}

/* 0x44a10 / 0x184b0: a line of fire from the unit's place to the target */
bool tc_ai_line(int u, int target)
{
    start_of(u);
    return aim_unit(target);
}

/* 0x175c0's shot (mode 1 auto, 2 snap, 3 aimed), then the other side's
 * reaction to it; false with no weapon, time units or line */
bool tc_ai_fire(int u, int target, int mode)
{
    return shoot(u, target, mode);
}

/* 0x175c0 at a place: the object there (a base's defence: its facility) */
bool tc_ai_fire_at(int u, int x, int y, int z, int mode)
{
    if (x < 0 || y < 0 || z < 0 || x >= tc_w || y >= tc_l || z >= tc_h || !tile(z, x, y)[3])
        return false;
    place_x = x, place_y = y, place_z = z;
    return shoot(u, -1, mode);
}

/* 0x37bf0: a berserk unit's shots (with a snap shot's time units): up to
 * 10, at the nearest of the other side it sees, else at a place up to 13
 * on from it, turned to; snap shots (3 rounds) else aimed, half the
 * accuracy */
void tc_berserk(int u)
{
    if (!can_react(u))
        return;
    const uint8_t *p = tc_unipos[u];
    berserk = true;
    for (int k = 0; k < 10 && plat_running(); ++k) {
        const int x0 = (int8_t)p[0], y0 = (int8_t)p[1], z0 = (int8_t)p[2];
        int t = -1, best = 1000;
        for (int v = 0; v < TC_UNITS; ++v) {
            const uint8_t *q = tc_unipos[v];
            if (!(q[0xa] & 2) || q[9] == p[9] || ((q[0xa] & 4) && (q[0xa] & 0x18)) ||
                !tc_los(x0, y0, z0, (int8_t)q[0], (int8_t)q[1], (int8_t)q[2])) /* 0x18280: 0x49710 */
                continue;
            const int d = tc_distance(x0, y0, (int8_t)q[0], (int8_t)q[1]);
            if (d < best)
                best = d, t = v;
        }
        int x, y, z = z0;
        if (t >= 0) {
            x = (int8_t)tc_unipos[t][0], y = (int8_t)tc_unipos[t][1], z = (int8_t)tc_unipos[t][2];
        } else {
            x = x0 + gs_rand(13), y = y0 + gs_rand(13);
            if (x >= tc_w)
                x = tc_w - 1;
            if (y >= tc_l)
                y = tc_l - 1;
        }
        tc_turn_to(tc_facing(x0, y0, x, y));
        place_x = x, place_y = y, place_z = z;
        if (!shoot(u, t, 2) && !shoot(u, t, 3))
            break;
        if (!ref_of(u)[0xd] || !(p[0xa] & 2))
            break;
    }
    berserk = false;
}

/* 0x45720: an arc from the unit to the tile for the item's weight */
bool tc_ai_throw_aim(int u, int item, int x, int y, int z)
{
    const uint8_t *o = tc_obdata(tc_obpos[item][0]);
    start_of(u);
    strength = ref_of(u)[0x11];
    weight = o ? o[0x2b] : 0;
    return aim_throw(x, y, z);
}

/* 0x19e20: the alien's throw of the item to the tile, played out here */
void tc_ai_throw(int u, int item, int x, int y, int z)
{
    if (!tc_ai_throw_aim(u, item, x, y, z))
        return;
    const uint8_t *p = tc_unipos[u];
    const int s_weapon = weapon;
    weapon = item;
    shooter = u;
    spread(ref_of(u)[0x18]);
    cam_x0 = tc_cam_x, cam_y0 = tc_cam_y, cam_z0 = tc_cam_z;
    follow_on = (p[0xa] & 1) != 0;
    if (follow_on)
        tc_view_on((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
    else
        tc_view_on(x, y, z);
    shot = (line_t){.y = sy0, .x = sx0, .z = sz0, .ty = ay, .tx = ax, .tz = az, .thrown = true};
    line_init(&shot, true);
    tc_sound(0x31); /* 0x2530c: the throw */
    throwing = true;
    firing = true;
    shots_left = 1;
    trail_n = 1;
    trail_at = 0;
    trail[0].z = -1;
    hit_frame = -1;
    gs_input in = {0};
    while (firing && plat_running()) {
        const uint32_t t0 = plat_ms();
        tc_fire_frame();
        tc_draw_screen();
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 20);
    }
    follow_on = true;
    weapon = s_weapon;
}

/* 0x257c0: the other side reacting to the actor's doing; true when one did */
bool tc_react(int actor)
{
    if (reacting || actor < 0)
        return false;
    reacting = true;
    const int s_shooter = shooter;
    reactors_find(actor);
    bool reacted = false;
    int best = reactor_pick(actor);
    const uint8_t *ref = ref_of(actor);
    while (best >= 0 && best != actor && ref[0xd] && (tc_unipos[actor][0xa] & 2)) {
        ref_of(actor)[0x78] &= (uint8_t)~1;
        if (!shoot(best, actor, 2))
            break;
        reacted = true;
        best = reactor_pick(actor);
    }
    shooter = s_shooter;
    reacting = false;
    return reacted;
}
