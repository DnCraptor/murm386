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
