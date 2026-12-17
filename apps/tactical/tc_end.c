/*
 * Native TACTICAL: the battle's end and its results for GEOSCAPE, as the
 * original's 0x2ac10 and 0x2b4d0.
 *
 * The scores through the battle (0x244e4, a unit dead): an alien's (its
 * count, its UNIREF 0x27 value, a kill for the X-COM unit acting), a
 * soldier's or a tank's (their values lost), a civilian's by X-COM's or by
 * the aliens' side.
 *
 * The end (0x2ac10, at each side's turn, 0x294c2, and the abort): when no
 * X-COM unit or no alien is left (a unit under the other side's control
 * counted with it) or the mission aborted. MISSION.DAT's results then: the
 * kills and their scores, an alien base's control destroyed (no tile of
 * its kind 3 left: 500), aborted the units and items outside the craft's
 * tiles (MCD 0x3b 1; Cydonia's exit 0xd) lost, everything lost when X-COM
 * is gone (or its base's defence aborted), the civilians, X-COM's units
 * stunned up again, those under the aliens' control lost (missing), the
 * corpses, the live aliens and their artifacts not yet researched with
 * their values (OBDATA 0x35), the outcome (3 all dead, 2 lost, 1 won, 0
 * aborted), a base's facilities' damage by its 6 by 6 blocks, the UFO's
 * parts left (tiles of the kinds 2 ... 11), the alloys halved.
 *
 * Written (0x2b4d0): MISSDAT/UNITPOS.DAT, UNIREF2.DAT, MISSION2.DAT,
 * OBPOS2.DAT, CODE.DAT 1 and OPTION.DAT (as read at the start); the
 * program then ends for GO.COM to run GEOSCAPE "1".
 *
 * The abort (the panel's button 17, 0x2d9c0): the units in and outside the
 * exit's tiles counted over the map, "Прервать миссию ?" with OK and
 * cancel (0x36810's buttons, 0x36a50).
 */
#include "tc.h"

#include <stdio.h>
#include <string.h>

bool tc_battle_over;  /* 0x73ac2 */
bool tc_control_gone; /* 0x73f0e: the alien base's control destroyed */
int tc_acting = -1;   /* the aliens' unit acting (0x8c2cc on their turn) */

/* 0x73ac8 ...: aliens killed, soldiers killed, tanks killed, the aliens'
 * score, the soldiers' and the tanks' (lost), the civilians killed by the
 * aliens and by X-COM */
static int s_aliens, s_soldiers, s_tanks, v_aliens, v_soldiers, v_tanks, c_by_aliens, c_by_xcom;

enum { M_TYPE = 0x14, M_OUTCOME = 0x4e };

static inline uint8_t *ref_of(int u) { return tc_uniref[tc_unit_ref[u]]; }
static int mission_type(void) { return tc_le16(tc_mission + M_TYPE); }
static void put16(int at, int v)
{
    tc_mission[at] = (uint8_t)v;
    tc_mission[at + 1] = (uint8_t)(v >> 8);
}

bool tc_end_load(void)
{
    return true;
}

void tc_end_scores(int16_t v[7], bool set)
{
    int *const s[7] = {&s_aliens, &s_soldiers, &s_tanks, &v_aliens, &v_soldiers, &c_by_aliens, &c_by_xcom};
    for (int i = 0; i < 7; ++i)
        if (set)
            *s[i] = v[i];
        else
            v[i] = (int16_t)*s[i];
}

/* 0x244e4: a unit dead */
void tc_score_death(int u)
{
    const uint8_t *p = tc_unipos[u], *ref = ref_of(u);
    const int actor = tc_side == 0 ? tc_selected : tc_acting;
    const int side = actor >= 0 ? tc_unipos[actor][9] : tc_side;
    if (p[9] == 1) {
        s_aliens++;
        v_aliens += ref[0x27];
        if (actor >= 0 && side == 0) {
            uint8_t *k = ref_of(actor);
            if (k[0x4e] < 0xff)
                k[0x4e]++;
        }
    } else if (p[9] == 0) {
        if (p[0xa] & 4) {
            s_tanks++;
            v_tanks -= ref[0x27];
        } else {
            s_soldiers++;
            v_soldiers -= ref[0x27];
        }
    } else if (side == 0) {
        c_by_xcom++;
    } else {
        c_by_aliens++;
    }
}

/* the floor's kind (MCD 0x3b) under (x, y, z) */
static int kind_at(int x, int y, int z)
{
    if (x < 0 || y < 0 || z < 0 || x >= tc_w || y >= tc_l || z >= tc_h)
        return 0;
    return tc_mcds[tc_map[((z * tc_w + x) * tc_l + y) * 4]].rec[0x3b];
}

/* in the exit: the craft's tiles, Cydonia's own exit */
static bool in_exit(int kind)
{
    return mission_type() == 4 ? kind == 0xd : kind == 1;
}

static bool first_alive(int u)
{
    const uint8_t *p = tc_unipos[u];
    return (p[0xa] & 2) && !((p[0xa] & 4) && (p[0xa] & 0x18));
}

static bool write_file(const char *path, const void *d, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    const bool ok = fwrite(d, 1, n, f) == n;
    fclose(f);
    return ok;
}

/* 0x2b4d0 */
static void write_results(void)
{
    static const uint8_t code[2] = {1, 0};
    bool ok = write_file("missdat/unitpos.dat", tc_unipos, sizeof(tc_unipos)) &&
              write_file("missdat/uniref2.dat", tc_uniref, sizeof(tc_uniref)) &&
              write_file("missdat/mission2.dat", tc_mission, 0xaa) &&
              write_file("missdat/obpos2.dat", tc_obpos, sizeof(tc_obpos)) &&
              write_file("missdat/code.dat", code, sizeof(code));
    uint8_t options[12]; /* MISSDAT/OPTION.DAT (0x8e560) */
    tc_options_bytes(options);
    if (ok)
        ok = write_file("missdat/option.dat", options, sizeof(options));
    if (!ok)
        puts("TACTICAL: cannot write the battle's results.");
}

/* 0x2ac10: the battle's end, true when it ended (the results written) */
bool tc_battle_end(bool abort)
{
    const int type = mission_type();
    int xcom = 0, civ = 0, mia = 0;
    bool aliens = false;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!first_alive(u))
            continue;
        if (p[9] == 1) {
            if (!(p[0xa] & 0x40))
                aliens = true;
        } else if (p[9] == 0) {
            if (p[0xa] & 0x40)
                aliens = true;
            else
                xcom++;
        } else if (p[9] == 2) {
            civ++;
        }
    }
    if (type == 5 && !tc_control_gone)
        aliens = true;
    if (xcom && aliens && !abort && !tc_control_gone)
        return false;
    put16(0x16, s_aliens);
    put16(0x18, v_aliens);
    put16(0x36, s_soldiers);
    put16(0x38, v_soldiers);
    put16(0x42, s_tanks);
    put16(0x44, v_tanks);
    if (type == 3) { /* the base's control (its tiles of kind 3) gone */
        bool gone = true;
        if (!(xcom && !aliens))
            for (int i = 0; i < tc_wl * tc_h * 4 && gone; ++i)
                if (tc_map[i] && tc_mcds[tc_map[i]].rec[0x3b] == 3)
                    gone = false;
        put16(0x26, gone);
        if (gone)
            put16(0x28, 500);
    }
    if (!xcom || (abort && type == 2)) {
        for (int i = 0; i < TC_ITEMS; ++i)
            tc_obpos[i][0] = 0xff;
    } else if (abort) {
        for (int i = 0; i < TC_ITEMS; ++i) {
            uint8_t *o = tc_obpos[i];
            if (o[0] == 0xff)
                continue;
            bool keep;
            if (o[4] != 0xff) {
                const uint8_t *c = tc_unipos[o[4] < TC_UNITS ? o[4] : 0];
                keep = in_exit(kind_at((int8_t)c[0], (int8_t)c[1], (int8_t)c[2]));
            } else {
                keep = kind_at((int8_t)o[1], (int8_t)o[2], (int8_t)o[3]) == 1;
            }
            if (!keep)
                o[0] = 0xff;
        }
        for (int u = 0; u < TC_UNITS; ++u) {
            uint8_t *p = tc_unipos[u];
            if (!first_alive(u) || p[9] != 0)
                continue;
            if (!in_exit(kind_at((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]))) {
                p[0xa] &= (uint8_t)~2;
                mia++;
                xcom--;
            }
        }
    }
    if ((!xcom || abort) && aliens) {
        c_by_aliens += civ;
        civ = 0;
    }
    put16(0x2a, c_by_aliens);
    put16(0x2c, -30 * c_by_aliens);
    put16(0x2e, c_by_xcom);
    put16(0x30, -50 * c_by_xcom);
    put16(0x32, civ);
    put16(0x34, 30 * civ);
    for (int i = 0; i < TC_ITEMS; ++i) { /* X-COM's stunned up again */
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || !(o[0xc] & 8) || o[8] >= TC_UNITS)
            continue;
        uint8_t *p = tc_unipos[o[8]];
        if (p[9] == 0) {
            p[0xa] |= 2;
            o[0] = 0xff;
        }
    }
    put16(0x3a, 0);
    put16(0x3c, 0);
    for (int u = 0; u < TC_UNITS; ++u) { /* under the aliens' control: missing */
        uint8_t *p = tc_unipos[u];
        if (first_alive(u) && p[9] == 1 && (p[0xa] & 0x40)) {
            p[9] = 0;
            p[0xa] &= (uint8_t)~2;
            mia++;
        }
    }
    put16(0x3e, mia);
    put16(0x40, -20 * mia);
    int n_dead = 0, v_dead = 0, n_live = 0, v_live = 0, n_art = 0, v_art = 0;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        int t = o[0];
        if (t == 0xff || t == 0x3b || t == 0x3c)
            continue;
        const uint8_t *d = tc_obdata(t);
        const int value = d ? d[0x35] : 0;
        if (t == 0x42)
            t = 0x3b;
        if (t == 0x3e)
            t = 0x3c;
        if (t >= 0x32 && t <= 0x3c) {
            if ((o[0xc] & 8) && t <= 0x3a) {
                const uint8_t *e = tc_obdata(t);
                n_live++;
                v_live += 2 * (e ? e[0x35] : 0);
            } else {
                n_dead++;
                v_dead += value;
            }
        } else if (t >= 0x22 && t <= 0x31 && !tc_mission[0x76 + t]) {
            n_art++;
            v_art += value;
        }
    }
    put16(0x1a, n_dead);
    put16(0x1c, v_dead);
    put16(0x1e, n_live);
    put16(0x20, v_live);
    put16(0x22, n_art);
    put16(0x24, v_art);
    memset(tc_mission, 0, 0x14);
    int outcome;
    if (!xcom && !aliens)
        outcome = 3;
    else if (!xcom || (abort && type == 2))
        outcome = 2;
    else if (!aliens)
        outcome = 1;
    else
        outcome = 0;
    tc_mission[M_OUTCOME] = (uint8_t)outcome;
    if (outcome >= 2)
        put16(0x46, 1);
    if (type == 5 && tc_control_gone)
        tc_mission[M_OUTCOME] = 1;
    if (outcome < 2 && type == 2) { /* the base's blocks' damage */
        memset(tc_mission + 0x50, 0, 6 * 12);
        for (int z = 0; z < tc_h; ++z)
            for (int x = 0; x < tc_w; ++x)
                for (int y = 0; y < tc_l; ++y) {
                    const int m = tc_map[((z * tc_w + x) * tc_l + y) * 4 + 3];
                    const int v = m ? tc_mcds[m].rec[0x3c] : 0;
                    if (v && x / 10 < 6 && y / 10 < 6) {
                        const int at = 0x50 + (x / 10) * 12 + (y / 10) * 2;
                        put16(at, tc_le16(tc_mission + at) + v);
                    }
                }
    }
    if (xcom && !abort && type != 2) /* the UFO's parts left */
        for (int i = 0; i < tc_wl * tc_h * 4; ++i) {
            const int k = tc_map[i] ? tc_mcds[tc_map[i]].rec[0x3b] : 0;
            if (k >= 2 && k <= 11)
                put16((k - 2) * 2, tc_le16(tc_mission + (k - 2) * 2) + 1);
        }
    if (type == 3) {
        put16(0x10, (int)(tc_le16u(tc_mission + 0x10) / 30));
        put16(0x02, 0);
    } else {
        put16(0x10, (int)(tc_le16u(tc_mission + 0x10) / 2));
    }
    write_results();
    tc_battle_over = true;
    return true;
}

/* 0x36810: a button, two bevels and its name */
void tc_button(int y, int x, int h, int w, int c, const char *s)
{
    int a = c, b = c + 8;
    for (int r = 0; r < 2; ++r) {
        const int x0 = x + r, y0 = y + r, x1 = x + w - 1 - r, y1 = y + h - 1 - r;
        for (int i = x0; i <= x1; ++i) {
            gs_fb[y0 * GS_W + i] = (uint8_t)a;
            gs_fb[y1 * GS_W + i] = (uint8_t)b;
        }
        for (int j = y0; j <= y1; ++j) {
            gs_fb[j * GS_W + x0] = (uint8_t)a;
            gs_fb[j * GS_W + x1] = (uint8_t)b;
        }
        a += 2, b -= 2;
    }
    for (int j = y + 2; j < y + h - 2; ++j)
        memset(gs_fb + j * GS_W + x + 2, a, (size_t)(w - 4));
    tc_text_center(x + w / 2, y + h / 2 - 4, (uint8_t)c, s, false);
}

/* 0x2d9c0: the abort's question */
void tc_abort(void)
{
    int in = 0, out = 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!first_alive(u) || p[9] != 0)
            continue;
        if (in_exit(kind_at((int8_t)p[0], (int8_t)p[1], (int8_t)p[2])))
            in++;
        else
            out++;
    }
    tc_draw_screen();
    tc_box_back(0, 0, 0x90, 0x140, 6);
    char line[96];
    /* 0x35520's flag: 0 the big font, 1 the small; the counts' 0x72d9c */
    const bool large = tc_mission[0xa8] == 0;
    if (mission_type() != 2) {
        snprintf(line, sizeof(line), "%d%s", in, tc_str(120));
        tc_text(0x3c, 0x19, 1, line, large);
        snprintf(line, sizeof(line), "%d%s", out, tc_str(121));
        tc_text(0x3c, 0x32, 1, line, large);
    }
    tc_text_center(0xa0, 0x4b, 1, tc_str(122), true);
    tc_button(0x6e, 0x10, 0x10, 0x78, 1, tc_str(77));
    tc_button(0x6e, 0xb8, 0x10, 0x78, 1, tc_str(88));
    gs_input inp = {0};
    unsigned held = ~0u;
    int choice = 0;
    while (plat_running() && !choice) { /* 0x36a50 */
        plat_poll(&inp);
        gs_ui_present(&inp);
        const unsigned clicked = inp.buttons & ~held;
        held = inp.buttons;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        const int mx = inp.mouse_x, my = inp.mouse_y;
        if (my >= 0x6e && my < 0x7e) {
            if (mx >= 0x10 && mx < 0x88)
                choice = 1;
            else if (mx >= 0xb8 && mx < 0x130)
                choice = 2;
        }
    }
    if (choice == 1)
        tc_battle_end(true);
}
