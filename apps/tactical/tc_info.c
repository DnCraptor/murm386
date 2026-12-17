/*
 * Native TACTICAL: a unit's figures, as the original's 0x1f500 (the
 * panel's button 15 for the chosen unit, state 9; the mind probe's for an
 * alien, 0x38170).
 *
 * UFOGRAPH/UNIBORD.PCK; the name centred at the top (a soldier's with its
 * rank, ENGLISH2's 177 on), then a row of 10 pixels from 31 down for each
 * figure: its name at 8 (the small font, 0x30), its value at 150, a bar
 * from 170 a pixel a point (150 at most): its most outlined (0x1f480) and
 * its value filled in each figure's colours: time units, energy, health
 * (the stun over it), fatal wounds, bravery (110 less 10 its UNIREF 0x3b),
 * morale, reactions, firing and throwing accuracy (by health), strength,
 * the psionic strength and skill (only when it has the skill), the five
 * armours.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *bord;
static size_t bord_size;

static void put(int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_W && (unsigned)y < GS_H)
        gs_fb[y * GS_W + x] = c;
}

/* 0x1f480: the most's outline, rows y + 1 and y + 5, its end */
static void outline(int x, int y, int len, uint8_t c)
{
    if (len > 150)
        len = 150;
    for (int i = 0; i < len; ++i) {
        put(x + i, y + 1, c);
        put(x + i, y + 5, c);
    }
    if (len < 150)
        for (int j = 1; j <= 5; ++j)
            put(x + len, y + j, c);
}

/* the value filled, rows y + 2 ... y + 4 */
static void fill(int x, int y, int len, uint8_t c)
{
    if (len > 150)
        len = 150;
    for (int i = 0; i < len; ++i)
        for (int j = 2; j <= 4; ++j)
            put(x + i, y + j, c);
}

static void row(int y, int label, int value, int most, uint8_t edge, uint8_t bar)
{
    char s[8];
    tc_text(8, y, 0x30, tc_str(label), false);
    snprintf(s, sizeof(s), "%d", value);
    tc_text(150, y, 0x90, s, false);
    outline(170, y, most, edge);
    fill(170, y, value, bar);
}

void tc_unit_info(int u)
{
    if (!bord)
        bord = tc_load("ufograph/unibord.pck", &bord_size);
    const uint8_t *p = tc_unipos[u], *ref = tc_uniref[tc_unit_ref[u]];
    memset(gs_fb, 0, GS_W * GS_H); /* 0x120e9 */
    if (bord)
        tc_spk(bord, bord_size);
    char name[64], nm[26];
    memcpy(nm, ref + 0x56, 25);
    nm[25] = 0;
    if (p[9] == 0 && !(p[0xa] & 0x40) && !(p[0xa] & 4) && !tc_mission[0xa8])
        snprintf(name, sizeof(name), "%s %s", tc_str(177 + (ref[0x2a] < 6 ? ref[0x2a] : 0)), nm);
    else
        snprintf(name, sizeof(name), "%s", nm);
    tc_text_center(0xa0, 4, 0x40, name, true);
    int wounds = 0;
    for (int k = 0; k < 6; ++k)
        wounds += ref[0x3f + k];
    const int hpmax = ref[0x1a] ? ref[0x1a] : 1;
    int y = 31;
    row(y, 1, ref[0xc], ref[0x19], 0x44, 0x40);
    y += 10;
    row(y, 2, ref[0xf], ref[0x1b], 0x94, 0x90);
    y += 10;
    row(y, 3, ref[0xd], ref[0x1a], 0x24, 0x20);
    fill(170, y, ref[0xe], 4); /* the stun */
    y += 10;
    row(y, 111, wounds, wounds, 0x24, 0x20);
    y += 10;
    const int brave = (11 - ref[0x3b]) * 10;
    row(y, 112, brave, brave, 0xc4, 0xc0);
    y += 10;
    row(y, 7, ref[0x3a], 100, 0xc5, 0xc1);
    y += 10;
    row(y, 4, ref[0x10], ref[0x1c], 0x14, 0x10);
    y += 10;
    row(y, 5, ref[0x17] * ref[0xd] / hpmax, ref[0x17], 0x84, 0x80);
    y += 10;
    const int thr = (p[0xa] & 4) ? 0 : ref[0x18];
    row(y, 6, thr * ref[0xd] / hpmax, thr, 0x64, 0x60);
    y += 10;
    row(y, 113, ref[0x11], ref[0x11], 0x34, 0x30);
    y += 10;
    if (ref[0x25]) {
        row(y, 114, ref[0x39], ref[0x39], 0xc4, 0xc0);
        row(y + 10, 115, ref[0x25], ref[0x25], 0xc4, 0xc0);
    }
    y += 20;
    for (int k = 0; k < 4; ++k, y += 10)
        row(y, 9 + k, ref[0x12 + k], ref[0x1d + k], 0x54, 0x50);
    row(y, 116, ref[0x16], ref[0x21], 0x54, 0x50);
    /* shown until a click or a key */
    gs_input in = {0};
    unsigned held = ~0u;
    while (plat_running()) {
        plat_poll(&in);
        gs_ui_present(&in);
        if ((in.buttons & ~held) || in.pressed_count)
            break;
        held = in.buttons;
    }
}

/* ---- the map (the panel's button 3, state 8, 0x41a70) ---- */

static const uint8_t *scang;
static size_t scang_n;

/* 0x42150: SCANG's 4 x 4 picture shaded (16 unseen: colour 15 where it
 * passes the colour's 16), 0 a black square */
static void scan_shaded(int x, int y, int icon, int shade)
{
    if (shade < 0)
        shade = 0;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            if (!icon) {
                put(x + c, y + r, 15);
                continue;
            }
            if ((size_t)icon >= scang_n)
                return;
            const uint8_t b = scang[icon * 16 + r * 4 + c];
            if (!b)
                continue;
            const int lo = (b & 0xf) + shade;
            put(x + c, y + r, (uint8_t)(lo & 0xf0 ? 15 : (b & 0xf0) + lo));
        }
}

/* 0x42110: one as it is */
static void scan_icon(int x, int y, int icon)
{
    if ((size_t)icon >= scang_n)
        return;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            if (scang[icon * 16 + r * 4 + c])
                put(x + c, y + r, scang[icon * 16 + r * 4 + c]);
}

/* 0x41c10 and 0x41e70: a level's tiles (each part's MCD 0x14 picture + 35,
 * by its light when seen) and the units and items seen on it; 37 rows of
 * the map's x from the view's x less 8, 55 columns of its y from its y
 * less 26, 4 pixels each from (48, 16) */
static void scan_level(int z, int anim)
{
    for (int x = tc_cam_x - 8; x < tc_cam_x + 29; ++x) {
        if (x < 0 || x >= tc_w)
            continue;
        for (int y = tc_cam_y - 26; y < tc_cam_y + 29; ++y) {
            if (y < 0 || y >= tc_l)
                continue;
            const int i = (z * tc_w + x) * tc_l + y;
            const int sx = 48 + (y - tc_cam_y + 26) * 4, sy = 16 + (x - tc_cam_x + 8) * 4;
            for (int k = 0; k < 4; ++k) {
                const int m = tc_map[i * 4 + k];
                if (!m || m >= tc_mcd_count)
                    continue;
                const int v = tc_le16(tc_mcds[m].rec + 0x14);
                if (!v)
                    continue;
                int shade = 16;
                if (tc_seen[i] > 3) {
                    shade = tc_light[i] < tc_light2[i] ? tc_light[i] : tc_light2[i];
                    if (shade > 7)
                        shade = 7;
                }
                scan_shaded(sx, sy, v + 0x23, shade);
            }
        }
    }
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || (int8_t)p[2] != z || !(p[0xa] & 1))
            continue;
        int icon;
        if (p[0xa] & 4)
            icon = ((p[0xa] >> 3) & 3) + (p[9] == 0 ? 12 : 24) + anim * 4;
        else
            icon = p[9] * 3 + anim;
        const int r = (int8_t)p[0] - tc_cam_x + 8, c = (int8_t)p[1] - tc_cam_y + 26;
        if (r >= 0 && r < 37 && c >= 0 && c < 55)
            scan_icon(48 + c * 4, 16 + r * 4, icon);
    }
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[3] != z || o[4] != 0xff || (int16_t)tc_le16(o + 6) != -1)
            continue;
        if (!((o[0xc] & 1) && tc_side == 0) && !((o[0xc] & 2) && tc_side == 1))
            continue;
        const int r = (int8_t)o[1] - tc_cam_x + 8, c = (int8_t)o[2] - tc_cam_y + 26;
        if (r >= 0 && r < 37 && c >= 0 && c < 55)
            scan_icon(48 + c * 4, 16 + r * 4, 9 + anim);
    }
}

/* 0x41a70: the map: UFOGRAPH/SCANBORD.PCK, the level's number from the
 * ground (at 0x119, 0x4a), the levels from the lowest up to the view's,
 * the view's middle marked; a left click on the map puts the view's
 * middle there (0x421f0), on the arrows a level up or down, on the box at
 * the right's bottom (or a right click) back */
void tc_minimap(void)
{
    size_t bord2_size = 0;
    uint8_t *bord2 = tc_load("ufograph/scanbord.pck", &bord2_size);
    uint8_t *sg = tc_load("geodata/scang.dat", &scang_n);
    scang = sg;
    scang_n = sg ? scang_n / 16 : 0;
    gs_input in = {0};
    unsigned held = ~0u;
    int anim = 0;
    uint32_t anim_at = plat_ms();
    while (plat_running()) {
        memset(gs_fb, 0, GS_W * GS_H);
        if (bord2)
            tc_spk(bord2, bord2_size);
        char s[12];
        const int ground = tc_h - 1; /* 0x7272c */
        snprintf(s, sizeof(s), "%d", (ground >= tc_cam_z ? ground - tc_cam_z : tc_cam_z - ground) & 0xff);
        tc_text(0x119, 0x4a, 0x40, s, true);
        for (int z = tc_h - 1; z >= tc_cam_z; --z)
            scan_level(z, anim);
        static const int16_t mark[12][2] = {{86, 154}, {86, 161}, {87, 155}, {87, 160},
                                            {88, 156}, {88, 159}, {91, 156}, {91, 159},
                                            {92, 155}, {92, 160}, {93, 154}, {93, 161}};
        for (int k = 0; k < 12; ++k)
            put(mark[k][1], mark[k][0], (uint8_t)(anim * 2 + 1));
        plat_poll(&in);
        gs_ui_present(&in);
        const unsigned down = in.buttons & ~held;
        held = in.buttons;
        if ((int32_t)(plat_ms() - anim_at) >= 100) {
            anim_at = plat_ms();
            if (++anim == 3)
                anim = 0;
        }
        if (down & GS_MOUSE_RIGHT)
            break;
        if (!(down & GS_MOUSE_LEFT))
            continue;
        const int mx = in.mouse_x, my = in.mouse_y;
        if (my > 0xf && my < 0xb4 && mx > 0x2f && mx < 0x10c) {
            tc_cam_x -= 0x12 - (my - 0x10) / 4;
            tc_cam_y -= 0x1b - (mx - 0x30) / 4;
        }
        if (my > 0x3b && my < 0x6d && mx > 0x14 && mx < 0x2c) {
            if (my < 0x54) {
                if (--tc_cam_z < 0)
                    tc_cam_z = tc_h - 1;
            } else if (++tc_cam_z == tc_h) {
                tc_cam_z = 0;
            }
        }
        if (mx >= 0x113 && mx <= 0x132 && my >= 0x92 && my < 0xb0)
            break;
    }
    free(bord2);
    free(sg);
    scang = NULL;
    scang_n = 0;
}
