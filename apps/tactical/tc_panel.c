/*
 * Native TACTICAL: the battlescape's controls, as the original's.
 *
 * The map's cursor (0x3ee40): the mouse over the map (16..303, 8..143)
 * gives the tile from the camera's, (320 - x + 2 (y + 12)) / 32 across
 * (0x723ee) and (x + 2 (y + 12) - 288, or - 320) / 32 down (0x723f0), on
 * the level viewed. CURSOR.PCK drawn in the tile (0x3f590) before its
 * object, its front after its unit: frames 0 / 3 (1 / 4 blinking over a
 * unit), 2 / 5 on the levels below the one viewed.
 *
 * The panel (ICONS.PCK): its buttons (the table 0x72da0, 21 boxes, the
 * actions 0x28b60): 2 the levels shown (one or all, 0x723fc, its number
 * by the button), 4 the view on the unit, 6 kneel (0x28fe0), 7 the next
 * unit (0x29130), 8 the unit done and the next, 9 / 10 the level viewed
 * up / down (round), 18..21 the time units kept (0x73e66, its button
 * shown reversed, 0x28430). The unit's figures (0x1f100): its name
 * (0x56, the small font at 134, 176), its rank (SMOKE.PCK 20 + rank for
 * X-COM's), its time units, energy, health (stun over it) and morale as
 * numbers (the font 0x71c9c) and bars from 170, 185.
 *
 * The map's clicks with a unit chosen (0x38530): the left on another of
 * X-COM's units chooses it (0x386d0, 0x38780), the right turns the unit
 * to the cursor (0x39c80), a time unit each eighth (0x39d50, 0x280a0).
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tc_state;           /* 0x72404: 0 nothing chosen, 1 a unit */
int tc_view_mode = 1;   /* 0x723fc: 1 the levels up to the one viewed, 2 all */
int tc_reserve;         /* 0x73e66 */
int tc_cursor_on;       /* 0x723f2 */
int tc_cursor_x, tc_cursor_y; /* 0x723ee, 0x723f0: from the camera's */
int tc_cursor_mode;     /* 0x723f4 */
int tc_blink, tc_anim4; /* 0x72d94, 0x72d96 */

static int reserve_tu[4]; /* 0, 0x73e68, 0x73e6a, 0x73e6c */
static uint8_t *cursor_pck, *cursor_tab, *smoke_pck, *smoke_tab;
static size_t cursor_pck_size, cursor_tab_size, smoke_pck_size, smoke_tab_size;
static uint8_t digits[10 * 15];      /* 0x71c9c: 3 x 5 */
static uint8_t boxes[21 * 8];        /* 0x72da0 */
static uint8_t alien_boxes[10 * 8];  /* 0x72e48 */
static int pulse, pulse_step;        /* 0x73980, 0x73982 */

static const uint8_t *frame_of(const uint8_t *pck, size_t pck_size, const uint8_t *tab,
                               size_t tab_size, int f)
{
    if (!pck || f < 0 || (size_t)f * 2 + 2 > tab_size)
        return NULL;
    const unsigned at = tc_le16u(tab + f * 2);
    return at < pck_size ? pck + at : NULL;
}

static bool pulse_load(void)
{
    uint8_t b[4];
    if (!tc_org_read(0x73980L, b, 4))
        return false;
    pulse = tc_le16(b);
    pulse_step = tc_le16(b + 2);
    return true;
}

bool tc_panel_load(void)
{
    cursor_pck = tc_load("ufograph/cursor.pck", &cursor_pck_size);
    cursor_tab = tc_load("ufograph/cursor.tab", &cursor_tab_size);
    smoke_pck = tc_load("ufograph/smoke.pck", &smoke_pck_size);
    smoke_tab = tc_load("ufograph/smoke.tab", &smoke_tab_size);
    return cursor_pck && cursor_tab && smoke_pck && smoke_tab && tc_text_load() &&
           tc_org_read(0x71c9cL, digits, sizeof(digits)) &&
           tc_org_read(0x72da0L, boxes, sizeof(boxes)) &&
           tc_org_read(0x72e48L, alien_boxes, sizeof(alien_boxes)) && pulse_load();
}

/* ---- the cursor in a tile (0x3f590) ---- */

static bool cursor_here(int x, int y, int z)
{
    if (!tc_cursor_on || z < tc_cam_z)
        return false;
    const int dx = x - tc_cam_x, dy = y - tc_cam_y;
    if (tc_state == 1 && tc_selected >= 0 && (tc_unipos[tc_selected][0xa] & 4))
        return (dx == tc_cursor_x || dx == tc_cursor_x + 1) &&
               (dy == tc_cursor_y || dy == tc_cursor_y + 1);
    return dx == tc_cursor_x && dy == tc_cursor_y;
}

static int cursor_back_frame; /* 0x10(%esp) of the tile */

void tc_cursor_back(int sy, int sx, int x, int y, int z)
{
    cursor_back_frame = -1;
    if (!cursor_here(x, y, z))
        return;
    int f;
    if (z > tc_cam_z) {
        f = 2;
    } else {
        if (tc_cursor_mode == 4)
            return;
        f = tc_window_unit(x, y, z) ? tc_blink : 0;
    }
    cursor_back_frame = f;
    tc_sprite(frame_of(cursor_pck, cursor_pck_size, cursor_tab, cursor_tab_size, f), sx, sy, 32);
}

void tc_cursor_front(int sy, int sx, int x, int y, int z)
{
    if (!cursor_here(x, y, z))
        return;
    int f;
    if (z > tc_cam_z) {
        f = 5;
    } else if (tc_cursor_mode != 4) {
        f = (cursor_back_frame < 0 ? 0 : cursor_back_frame) + 3;
    } else {
        f = tc_window_unit(x, y, z) ? 7 + tc_anim4 : 6;
    }
    tc_sprite(frame_of(cursor_pck, cursor_pck_size, cursor_tab, cursor_tab_size, f), sx, sy, 32);
    if (z == tc_cam_z && tc_cursor_mode > 0 && tc_cursor_mode < 4)
        tc_sprite(frame_of(cursor_pck, cursor_pck_size, cursor_tab, cursor_tab_size,
                           9 + tc_cursor_mode * 2 + tc_blink),
                  sx, sy, 32);
}

const uint8_t *tc_cursor_frame(int f)
{
    return frame_of(cursor_pck, cursor_pck_size, cursor_tab, cursor_tab_size, f);
}

const uint8_t *tc_smoke(int f)
{
    return frame_of(smoke_pck, smoke_pck_size, smoke_tab, smoke_tab_size, f);
}

/* 0x3ee40 */
void tc_cursor_from_mouse(int mx, int my)
{
    tc_cursor_on = 0;
    if (mx < 16 || mx >= 0x130 || my < 8 || my >= 0x90)
        return;
    const int c = (my + 12) * 2;
    tc_cursor_x = (320 - (mx - c)) / 32;
    int d = mx + c;
    d -= d > 0x120 ? 0x120 : 0x140;
    tc_cursor_y = d / 32;
    tc_cursor_on = 1;
}

/* ---- the panel ---- */

static void put(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

/* 0x1f3b0: up to three digits, 4 pixels apart from x on, the leading 0s
 * left out */
void tc_number(int x, int y, int v, uint8_t color)
{
    int d[3] = {0, 0, 0};
    while (v >= 100)
        d[0]++, v -= 100;
    while (v >= 10)
        d[1]++, v -= 10;
    d[2] = v;
    bool on = false;
    for (int i = 0; i < 3; ++i) {
        if (i == 2)
            on = true;
        if (!d[i] && !on)
            continue;
        on = true;
        const uint8_t *g = digits + d[i] * 15;
        for (int r = 0; r < 5; ++r)
            for (int c = 0; c < 3; ++c)
                if (g[r * 3 + c])
                    put(x + c, y + r, color);
        x += 4;
    }
}

/* 0x1f350 and the value's row: a bar's frame (max) and its value */
static void bar(int x, int y, int max, int v, uint8_t frame, uint8_t fill)
{
    const int n = max > 0x65 ? 0x65 : max;
    for (int i = 0; i < n; ++i) {
        put(x + i, y, frame);
        put(x + i, y + 2, frame);
    }
    if (n < 0x65)
        for (int r = 0; r < 3; ++r)
            put(x + n, y + r, frame);
    const int m = v > 0x65 ? 0x65 : v;
    for (int i = 0; i < m; ++i)
        put(x + i, y + 1, fill);
}

/* 0x284c0: the time units kept for the item in hand's shots; for a kind's
 * own weapon (UNIREF 0x75) its own percentages where it has the shot
 * (0x73e6e: 6 / 8 aimed, 10 / 12 snap, 14 / 16 auto) */
static void reserves(void)
{
    reserve_tu[1] = reserve_tu[2] = reserve_tu[3] = 0;
    if (tc_selected < 0)
        return;
    const uint8_t *ref = tc_uniref[tc_unit_ref[tc_selected]];
    const int tu = ref[0x19];
    int aimed = 0, snap = 0, autos = 0;
    int b = ref[0x36], d = ref[0x35];
    if (b != 0xff || d != 0xff) {
        if (b != 0xff) {
            if (d == 0xff) {
                d = b;
            } else {
                const uint8_t *ob = tc_obdata(b), *od = tc_obdata(d);
                if (ob && ob[0x30] && (!od || !od[0x30] || (ref[0x78] & 0x20)))
                    d = b;
            }
        }
        const uint8_t *o = tc_obdata(d);
        if (o && o[0x30]) {
            snap = o[0x23] ? o[0x23] * tu / 100 : 0;
            aimed = o[0x24] ? o[0x24] * tu / 100 : 0;
            if (!snap)
                snap = aimed;
            if (o[0x25])
                autos = o[0x25] * tu / 100;
        }
    }
    if (ref[0x75] != 0xff) {
        const int k = ref[0x75];
        if (tc_kind_field(k, 10))
            snap = tc_kind_field(k, 12) * tu / 100;
        if (tc_kind_field(k, 6))
            aimed = tc_kind_field(k, 8) * tu / 100;
        if (tc_kind_field(k, 14))
            autos = tc_kind_field(k, 16) * tu / 100;
    }
    reserve_tu[1] = aimed;
    reserve_tu[2] = snap;
    reserve_tu[3] = autos;
}

void tc_panel_draw(void)
{
    /* 0x28430: the time units kept's button reversed */
    static const int16_t at[4][2] = {{49, 177}, {78, 177}, {78, 189}, {49, 189}};
    const int k = (tc_reserve == 0 ? 0x43 : 0x22) * 2 + 6;
    for (int r = 0; r < 11; ++r)
        for (int c = 0; c < 28; ++c) {
            uint8_t *p = &gs_fb[(at[tc_reserve][1] + r) * GS_W + at[tc_reserve][0] + c];
            *p = (uint8_t)(k - *p);
        }
    tc_number(232, 150, tc_view_mode, 0x0f);
    if (tc_selected < 0 || !tc_state)
        return;
    tc_inv_hands();
    /* 0x35ff0: the aliens the unit sees, a red button each (its colour
     * pulsing), numbered, upwards from 300, 128 */
    pulse += pulse_step;
    if (pulse == 0x2c)
        pulse_step = -2;
    if (pulse == 0x20)
        pulse_step = 1;
    const int n = tc_spotted_count > 10 ? 10 : tc_spotted_count;
    for (int i = 0; i < n; ++i) {
        const int y0 = 128 - i * 12;
        for (int r = 0; r < 11; ++r)
            for (int c = 0; c < 15; ++c)
                put(300 + c, y0 + r,
                    (r == 0 || r == 10 || c == 0 || c == 14) ? 0x0f : (uint8_t)pulse);
        tc_number(i == 9 ? 304 : 306, 131 - i * 12, i + 1, 0x10);
    }
    const uint8_t *ref = tc_uniref[tc_unit_ref[tc_selected]];
    bar(170, 185, ref[0x19], ref[0xc], 0x47, 0x40);
    tc_number(136, 186, ref[0xc], 0x40);
    bar(170, 189, ref[0x1b], ref[0xf], 0x15, 0x10);
    tc_number(154, 186, ref[0xf], 0x10);
    bar(170, 193, ref[0x1a], ref[0xd], 0x25, 0x20);
    tc_number(136, 194, ref[0xd], 0x20);
    {
        const int s = ref[0xe] > ref[0xd] ? ref[0xd] : ref[0xe];
        for (int i = 0; i < (s > 0x65 ? 0x65 : s); ++i)
            put(170 + i, 194, 4);
    }
    bar(170, 197, 100, ref[0x3a], 0xc5, 0xc0);
    tc_number(154, 194, ref[0x3a], 0xc0);
    uint8_t name[26];
    memcpy(name, ref + 0x56, 25);
    name[25] = 0;
    tc_text(134, 176, 0x80, (const char *)name, false);
    if (ref[0] < 3)
        tc_sprite(frame_of(smoke_pck, smoke_pck_size, smoke_tab, smoke_tab_size, 20 + ref[0x2a]),
                  107, 177, 32);
}

/* ---- choosing and moving the view ---- */

/* 0x28180 */
void tc_view_on(int x, int y, int z)
{
    tc_cam_x = x - 10;
    tc_cam_y = y - 1;
    tc_cam_z = z;
}

/* 0x38780: the place of a unit's first tile chosen */
void tc_select(int u)
{
    if (tc_unipos[u][0xa] & 4)
        u -= (tc_unipos[u][0xa] >> 3) & 3;
    tc_selected = u;
    reserves();
    tc_sight(u);
}


/* 0x29130: the next of X-COM's units not done, the nearest */
void tc_next_unit(void)
{
    if (tc_state > 1)
        return;
    int x0, y0, z0;
    if (tc_state && tc_selected >= 0) {
        x0 = (int8_t)tc_unipos[tc_selected][0];
        y0 = (int8_t)tc_unipos[tc_selected][1];
        z0 = (int8_t)tc_unipos[tc_selected][2];
    } else {
        x0 = tc_cam_x - 13;
        y0 = tc_cam_y - 13;
        z0 = tc_cam_z;
    }
    int best = -1;
    for (int pass = 0; pass < 2 && best < 0; ++pass) {
        bool any_left = false; /* not done, only seen already */
        int bd = 0, bz = 0;
        for (int u = 0; u < TC_UNITS; ++u) {
            const uint8_t *p = tc_unipos[u];
            if ((p[0xa] & 4) && (p[0xa] & 0x18))
                continue;
            if (!(p[0xa] & 2) || p[9] != 0 || u == tc_selected)
                continue;
            const uint8_t *ref = tc_uniref[tc_unit_ref[u]];
            if (ref[0x78] & 0x10)
                continue;
            any_left = true;
            if (ref[0x78] & 8)
                continue;
            int dz = (int8_t)p[2] - z0;
            if (dz < 0)
                dz = -dz;
            const int d = tc_distance(x0, y0, (int8_t)p[0], (int8_t)p[1]);
            if (best >= 0 && dz > bz)
                continue;
            if (best < 0 || d < bd || dz < bz)
                best = u, bd = d, bz = dz;
        }
        if (best < 0 && any_left)
            for (int u = 0; u < TC_UNITS; ++u)
                if ((tc_unipos[u][0xa] & 2) && tc_unipos[u][9] == 0 && u != tc_selected)
                    tc_uniref[tc_unit_ref[u]][0x78] &= ~8;
        if (!any_left)
            break;
    }
    if (best < 0)
        return;
    tc_select(best);
    tc_uniref[tc_unit_ref[tc_selected]][0x78] |= 8;
    tc_state = 1;
    tc_view_on((int8_t)tc_unipos[tc_selected][0], (int8_t)tc_unipos[tc_selected][1],
               (int8_t)tc_unipos[tc_selected][2]);
}

/* 0x280a0: the time units (and energy) spent, false (a message) when not */
bool tc_spend(uint8_t *ref, int cost)
{
    if (cost > ref[0xc]) {
        tc_message(1);
        return false;
    }
    const int e = cost >> (ref[0x2d] & 7);
    if (ref[0xf] < e) {
        tc_message(2);
        return false;
    }
    const int keep = reserve_tu[tc_reserve];
    if (cost + keep > ref[0xc] && ref[0xc] >= keep) {
        tc_message(12 + tc_reserve);
        return false;
    }
    ref[0xc] = (uint8_t)(ref[0xc] - cost);
    ref[0xf] = (uint8_t)(ref[0xf] - e);
    return true;
}

/* 0x28fe0 */
static void kneel(void)
{
    uint8_t *ref = tc_uniref[tc_unit_ref[tc_selected]];
    const int keep = reserve_tu[tc_reserve], tu = ref[0xc];
    const int cost = (ref[0x78] & 0x40) ? 8 : 4;
    if (tu < cost) /* (the original says nothing then) */
        return;
    if (keep + cost > tu && tu >= keep) {
        tc_message(12 + tc_reserve);
        return;
    }
    ref[0x78] ^= 0x40;
    ref[0xc] = (uint8_t)(tu - cost);
}

/* 0x39c80: the facing from (x0, y0) to (x1, y1) */
int tc_facing(int x0, int y0, int x1, int y1)
{
    const int a = x1 - x0, d = y1 - y0;
    if (a - 2 * d < 0 && 2 * d + a <= 0)
        return 0;
    if (2 * d + a > 0 && 2 * a + d <= 0)
        return 1;
    if (2 * a + d > 0 && 2 * a - d <= 0)
        return 2;
    if (2 * a - d > 0 && a - 2 * d <= 0)
        return 3;
    if (a - 2 * d > 0 && a + 2 * d >= 0)
        return 4;
    if (2 * d + a < 0 && 2 * a + d >= 0)
        return 5;
    if (2 * a + d < 0 && 2 * a - d >= 0)
        return 6;
    return 7;
}

/* 0x39e61: the map drawn again after each eighth turned */
static void turned_shown(int u)
{
    const uint8_t *p = tc_unipos[u];
    if (p[9] != 0 && !(p[0xa] & 1))
        return;
    tc_draw_screen();
    gs_input in = {0};
    plat_poll(&in);
    gs_ui_present(&in);
}

/* 0x39d50: turned an eighth at a time, a time unit each, its sight after
 * each and the map drawn again; stopped by an alien newly seen */
void tc_turn_to(int dir)
{
    uint8_t *ref = tc_uniref[tc_unit_ref[tc_selected]];
    const int cur = ref[0xa] & 7;
    int step;
    if (dir >= cur)
        step = dir - 4 > cur ? -1 : 1;
    else
        step = cur - 4 > dir ? 1 : -1;
    const int before = tc_spotted_new;
    while ((ref[0xa] & 7) != dir && tc_spotted_new == before) {
        if (!tc_spend(ref, 1))
            break;
        ref[0xa] = (uint8_t)((ref[0xa] + step) & 7);
        tc_sight(tc_selected);
        turned_shown(tc_selected);
    }
}

/* 0x39d50 with 0x7242a 1: turned free (the walk's first step), only the
 * units seen after each eighth (0x49300) on X-COM's turn, stopping at an
 * alien newly seen */
void tc_turn_free(int u, int dir)
{
    uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    const int cur = ref[0xa] & 7;
    int step;
    if (dir >= cur)
        step = dir - 4 > cur ? -1 : 1;
    else
        step = cur - 4 > dir ? 1 : -1;
    const int before = tc_spotted_new;
    while ((ref[0xa] & 7) != dir) {
        ref[0xa] = (uint8_t)((ref[0xa] + step) & 7);
        if (tc_side == 0 && tc_unipos[u][9] == 0)
            tc_sight_units(u);
        else
            tc_sight(u);
        turned_shown(u);
        if (tc_spotted_new != before)
            break;
    }
}

/* 0x386d0: X-COM's unit at (x, y, z), -1 */
static int own_unit_at(int x, int y, int z)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if ((p[0xa] & 2) && (int8_t)p[0] == x && (int8_t)p[1] == y && (int8_t)p[2] == z)
            return p[9] == 0 ? u : -1;
    }
    return -1;
}

static void action(int n) /* 0x28b60 */
{
    switch (n) {
    case 2:
        if (++tc_view_mode == 3)
            tc_view_mode = 1;
        break;
    case 3: /* 0x28bda: state 8 */
        tc_minimap();
        break;
    case 4:
        if (tc_state && tc_selected >= 0)
            tc_view_on((int8_t)tc_unipos[tc_selected][0], (int8_t)tc_unipos[tc_selected][1],
                       (int8_t)tc_unipos[tc_selected][2]);
        break;
    case 5:
        if (tc_state == 1 && tc_selected >= 0)
            tc_inv_open();
        break;
    case 6:
        if (tc_state == 1 && tc_selected >= 0) {
            kneel();
            tc_sight(tc_selected);
        }
        break;
    case 8:
        if (tc_state == 1 && tc_selected >= 0)
            tc_uniref[tc_unit_ref[tc_selected]][0x78] |= 0x10;
        /* fall through */
    case 7:
        tc_cursor_mode = 0;
        tc_next_unit();
        break;
    case 11: /* 0x2a230 */
    case 12: /* 0x29c90 */
        tc_unit_level(n == 12);
        break;
    case 9:
        if (--tc_cam_z < 0)
            tc_cam_z = tc_h - 1;
        break;
    case 10:
        if (++tc_cam_z == tc_h)
            tc_cam_z = 0;
        break;
    case 13: /* 0x33d20: the hands' items */
    case 14:
        if (tc_state == 1)
            tc_fire_menu(n - 13);
        break;
    case 18: case 19: case 20: case 21:
        if (tc_state)
            tc_reserve = n - 18;
        break;
    case 15: /* 0x28ecd: the chosen unit's figures (state 9, 0x1f500) */
        if ((tc_state == 1 || tc_state == 3 || tc_state == 5 || tc_state == 7 || tc_state == 12) &&
            tc_selected >= 0)
            tc_unit_info(tc_selected);
        break;
    case 16: /* 0x2b840 */
        tc_options();
        break;
    case 17: /* 0x2d9c0 */
        tc_abort();
        break;
    case 1: /* 0x29490 */
        if (tc_state <= 1)
            tc_end_turn();
        break;
    default: /* the rest: later */
        break;
    }
}

/* the mouse's clicks (0x28960, 0x38310) */
void tc_panel_click(int mx, int my, unsigned clicked)
{
    /* 0x28a10: a red button, the view on that alien */
    if ((clicked & GS_MOUSE_LEFT) && tc_state && tc_spotted_count)
        for (int i = 0; i < 10; ++i) {
            const uint8_t *b = alien_boxes + i * 8;
            if (mx > tc_le16(b) && mx < tc_le16(b + 4) && my > tc_le16(b + 2) &&
                my < tc_le16(b + 6)) {
                if (i < tc_spotted_count && i < 10) {
                    const uint8_t *p = tc_unipos[tc_spotted[i]];
                    tc_view_on((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
                }
                return;
            }
        }
    if (clicked & GS_MOUSE_LEFT)
        for (int i = 0; i < 21; ++i) {
            const uint8_t *b = boxes + i * 8;
            if (mx > tc_le16(b) && mx < tc_le16(b + 4) && my > tc_le16(b + 2) &&
                my < tc_le16(b + 6)) {
                action(i + 1);
                return;
            }
        }
    if (!tc_cursor_on)
        return;
    const int x = tc_cam_x + tc_cursor_x, y = tc_cam_y + tc_cursor_y, z = tc_cam_z;
    if (tc_state == 0) {
        const int u = own_unit_at(x, y, z);
        if ((clicked & GS_MOUSE_LEFT) && u >= 0) {
            tc_select(u);
            tc_state = 1;
        }
        return;
    }
    if (tc_state != 1 || tc_selected < 0)
        return;
    if (clicked & GS_MOUSE_RIGHT)
        tc_turn_to(tc_facing((int8_t)tc_unipos[tc_selected][0], (int8_t)tc_unipos[tc_selected][1], x, y));
    if (clicked & GS_MOUSE_LEFT) {
        const int u = own_unit_at(x, y, z);
        if (u >= 0 && u != tc_selected)
            tc_select(u);
        else if (u < 0)
            tc_walk_to(tc_selected, x, y, z); /* 0x38820 */
    }
}
