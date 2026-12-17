/*
 * Native TACTICAL: the motion scanner, the medikit and the unconscious
 * waking, as the original.
 *
 * The motion scanner (state 10, 0x1ff70; a quarter of the time units to
 * open): UFOGRAPH/DETBORD2.PCK, the units within 9 tiles each way as
 * DETBLOB.DAT's 16 x 16 blobs by how much they moved this turn (UNIREF
 * 0x3e, a fifth, 5 at most) blinking, 8 pixels a tile round the user's
 * arrow (7 + its facing), DETBORD.PCK over it; the right button ends.
 *
 * The medikit (state 11, 0x20120): for the unit on the tile ahead
 * (0x34e70), else an unconscious body under the user (message 9 when
 * none): MEDIBORD.PCK, the six body parts (MEDIBITS.DAT, 52 x 58 at 95,
 * 59) their wounded ones blinking red, the part chosen with its wounds;
 * the kit's three (OBPOSREF 8, 9, 10 left): the painkiller (the morale up
 * by the health lost not yet eased, 0x48), the stimulant (energy 10 up,
 * stun 4 down), healing (a wound of the part off, 3 health); 10 time
 * units each (message 1); the right button ends, waking a body whose stun
 * fell below its health (0x29a40).
 *
 * Waking (0x29880, each side's turn): its bodies' stun down 1; awake
 * when under the health less the fatal wounds, put back on the body's
 * tile (or the next free one, 0x28230 / 0x3bea0); dead when the wounds
 * pass the health, else the wounds off its health.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TICK_MS 55

static inline uint8_t *ref_of(int u) { return tc_uniref[tc_unit_ref[u]]; }

static void tick_wait(int ticks, gs_input *in, unsigned *held, unsigned *clicked)
{
    const uint32_t t0 = plat_ms();
    *clicked = 0;
    do {
        plat_poll(in);
        gs_ui_present(in);
        *clicked |= in->buttons & ~*held;
        *held = in->buttons;
        if (in->pressed_count)
            *clicked |= GS_MOUSE_RIGHT;
    } while (plat_running() && (uint32_t)(plat_ms() - t0) < (uint32_t)ticks * TICK_MS);
}

/* ---- 0x29a40: an unconscious unit awake ---- */

bool tc_wake(int item)
{
    uint8_t *o = tc_obpos[item];
    const int u = o[8] < TC_UNITS ? o[8] : 0;
    uint8_t *p = tc_unipos[u], *ref = ref_of(u);
    if (p[0xa] & 4)
        return false;
    int x, y, z;
    const int carrier = (int8_t)o[4];
    if (carrier >= 0 && carrier < TC_UNITS)
        x = (int8_t)tc_unipos[carrier][0], y = (int8_t)tc_unipos[carrier][1],
        z = (int8_t)tc_unipos[carrier][2];
    else
        x = (int8_t)o[1], y = (int8_t)o[2], z = (int8_t)o[3];
    for (int k = 0; k < TC_UNITS; ++k) {
        const uint8_t *q = tc_unipos[k];
        if ((q[0xa] & 2) && (int8_t)q[0] == x && (int8_t)q[1] == y && (int8_t)q[2] == z) {
            int nx, ny;
            if (!tc_free_near(u, x, y, z, &nx, &ny)) {
                ref[0xe]++;
                return false;
            }
            x = nx, y = ny;
            break;
        }
    }
    p[0] = (uint8_t)x, p[1] = (uint8_t)y, p[2] = (uint8_t)z;
    p[0xa] |= 2;
    ref[0x78] &= (uint8_t)~1;
    if (carrier >= 0 && carrier < TC_UNITS) {
        uint8_t *cr = ref_of(carrier);
        const int sec = tc_inv_section(carrier, o[5]);
        if (sec == 3)
            cr[0x35] = 0xff;
        if (sec == 2)
            cr[0x36] = 0xff;
    }
    o[0] = 0xff;
    tc_light_units();
    return true;
}

/* 0x29880 */
/* 0x2996a: "... died of a fatal wound", OK */
static void died_box(const uint8_t *ref, bool *waited)
{
    char name[26];
    memcpy(name, ref + 0x56, 25);
    name[25] = 0;
    tc_box(0x30, 0x1e, 0x58, 0x104, 1);
    tc_text_center(0xa0, 0x40, 0x10, name, true);
    tc_text_center(0xa0, 0x50, 0x10, tc_str(109), true);
    tc_button(0x70, 0x64, 0x12, 0x78, 0x10, tc_str(77));
    gs_input in = {0};
    unsigned held = ~0u;
    while (!*waited && plat_running()) { /* 0x36a50 */
        plat_poll(&in);
        gs_ui_present(&in);
        const unsigned clicked = in.buttons & ~held;
        held = in.buttons;
        if ((clicked & GS_MOUSE_LEFT) && in.mouse_x >= 0x64 && in.mouse_x < 0xdc &&
            in.mouse_y >= 0x70 && in.mouse_y < 0x82)
            *waited = true;
    }
    if (*waited)
        gs_ui_present(&in);
}

void tc_bodies_turn(int side)
{
    bool waited = false;
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || !(o[0xc] & 8))
            continue;
        const int u = o[8] < TC_UNITS ? o[8] : 0;
        if (tc_unipos[u][9] != side)
            continue;
        uint8_t *ref = ref_of(u);
        if (ref[0xe])
            ref[0xe]--;
        int wounds = 0;
        for (int k = 0; k < 6; ++k)
            wounds += ref[0x3f + k];
        if (ref[0xe] < ref[0xd] - wounds) {
            tc_wake(i);
        } else if (wounds >= ref[0xd]) { /* died of its wounds */
            o[0] = 0xff;
            ref[0xd] = 0;
            tc_unit_down(u, true);
            if (tc_unipos[u][9] == 0) /* 0x29960: X-COM's, the box (waited for once) */
                died_box(ref, &waited);
        } else {
            ref[0xd] = (uint8_t)(ref[0xd] - wounds);
        }
    }
}

/* ---- the motion scanner (0x1ff70) ---- */

void tc_scanner(void)
{
    size_t n2 = 0, n1 = 0, nb = 0;
    uint8_t *bord2 = tc_load("ufograph/detbord2.pck", &n2);
    uint8_t *bord = tc_load("ufograph/detbord.pck", &n1);
    uint8_t *blob = tc_load("ufograph/detblob.dat", &nb);
    const int me = tc_selected;
    int blink = 0;
    gs_input in = {0};
    unsigned held = ~0u, clicked = 0;
    while (me >= 0 && bord2 && bord && blob && plat_running()) {
        memset(gs_fb, 0, GS_W * GS_H);
        tc_spk(bord2, n2);
        tc_text(0xdf, 0x55, 0x11, tc_str(14), false);
        const uint8_t *mp = tc_unipos[me];
        for (int u = 0; u < TC_UNITS; ++u) {
            const uint8_t *p = tc_unipos[u];
            const int dx = (int8_t)p[0] - (int8_t)mp[0], dy = (int8_t)p[1] - (int8_t)mp[1];
            if (dx <= -10 || dx >= 10 || dy <= -10 || dy >= 10 || !(p[0xa] & 2))
                continue;
            int m = ref_of(u)[0x3e] / 5;
            if (!m)
                continue;
            if (m > 5)
                m = 5;
            const int b = blink + m;
            const int sx = 0x7c + dy * 8, sy = 0x5c + dx * 8;
            for (int r = 0; r < 16; ++r)
                for (int c = 0; c < 16; ++c) {
                    const size_t at = (size_t)b * 256 + r * 16 + c;
                    if (at < nb && blob[at] && (unsigned)(sx + c) < GS_W && (unsigned)(sy + r) < GS_H)
                        gs_fb[(sy + r) * GS_W + sx + c] = blob[at];
                }
        }
        const int b = 7 + (ref_of(me)[0xa] & 7);
        for (int r = 0; r < 16; ++r)
            for (int c = 0; c < 16; ++c) {
                const size_t at = (size_t)b * 256 + r * 16 + c;
                if (at < nb && blob[at])
                    gs_fb[(0x5c + r) * GS_W + 0x7c + c] = blob[at];
            }
        tc_spk(bord, n1);
        tick_wait(5, &in, &held, &clicked);
        blink = 1 - blink;
        if (clicked & GS_MOUSE_RIGHT)
            break;
    }
    free(bord2);
    free(bord);
    free(blob);
    tc_state = 1;
}

/* ---- the medikit (0x20120) ---- */

static uint8_t medi_rects[9][4]; /* 0x71d3e: y0, x0, y1, x1 */
static int16_t part_names[6];    /* 0x71d32 */

bool tc_kit_load(void)
{
    uint8_t b[12];
    if (!tc_org_read(0x71d3eL, medi_rects, sizeof(medi_rects)) || !tc_org_read(0x71d32L, b, 12))
        return false;
    for (int i = 0; i < 6; ++i)
        part_names[i] = (int16_t)tc_le16(b + i * 2);
    return true;
}

/* 0x34e70 and the search: the unit treated, its body's item or -1 */
static int patient(int *body)
{
    *body = -1;
    static const int8_t fx[8] = {-1, -1, 0, 1, 1, 1, 0, -1}, fy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    const uint8_t *mp = tc_unipos[tc_selected];
    const int d = ref_of(tc_selected)[0xa] & 7;
    const int x = (int8_t)mp[0] + fx[d], y = (int8_t)mp[1] + fy[d], z = (int8_t)mp[2];
    if (x >= 0 && y >= 0 && x < tc_w && y < tc_l)
        for (int u = 0; u < TC_UNITS; ++u) {
            const uint8_t *p = tc_unipos[u];
            if ((p[0xa] & 2) && !(p[0xa] & 4) && (int8_t)p[0] == x && (int8_t)p[1] == y &&
                (int8_t)p[2] == z)
                return u;
        }
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] != 0xff && (o[0xc] & 8) && o[1] == mp[0] && o[2] == mp[1] && o[3] == mp[2]) {
            *body = i;
            return o[8] < TC_UNITS ? o[8] : 0;
        }
    }
    return -1;
}

void tc_medikit(int kit)
{
    int body;
    const int u = patient(&body);
    if (u < 0 || kit < 0) {
        tc_message(9);
        tc_state = 1;
        return;
    }
    size_t nb = 0, nm = 0;
    uint8_t *bord = tc_load("ufograph/medibord.pck", &nb);
    uint8_t *bits = tc_load("ufograph/medibits.dat", &nm);
    uint8_t *ref = ref_of(u), *me = ref_of(tc_selected), *o = tc_obpos[kit];
    int part = 0, blink = 0;
    gs_input in = {0};
    unsigned held = ~0u, clicked = 0;
    while (bord && bits && plat_running()) {
        memset(gs_fb, 0, GS_W * GS_H);
        tc_spk(bord, nb);
        for (int k = 0; k < 6; ++k) { /* 0x20610 */
            const uint8_t *s = bits + (size_t)k * 0xbc8;
            if ((size_t)(k + 1) * 0xbc8 > nm)
                break;
            for (int r = 0; r < 58; ++r)
                for (int c = 0; c < 52; ++c) {
                    uint8_t v = s[r * 52 + c];
                    if (!v)
                        continue;
                    if (ref[0x3f + k])
                        v = (uint8_t)((v & 0xf) + 0x20 + blink);
                    gs_fb[(59 + r) * GS_W + 95 + c] = v;
                }
        }
        char s[8];
        tc_text(0x51, 0x78, 0x20, tc_str(part_names[part]), false);
        snprintf(s, sizeof(s), "%d", ref[0x3f + part]);
        tc_text(0x91, 0x78, 0x20, s, false);
        tc_text_center(0xde, 0x25, 1, tc_str(21), false);
        tc_text_center(0xde, 0x49, 1, tc_str(22), false);
        tc_text_center(0xde, 0x6d, 1, tc_str(23), false);
        static const int16_t cy[3] = {0x34, 0x58, 0x7c};
        for (int k = 0; k < 3; ++k) {
            snprintf(s, sizeof(s), "%d", (int8_t)o[8 + k]);
            tc_text(0xe0, cy[k], 0x10, s, true);
        }
        tick_wait(1, &in, &held, &clicked);
        blink = 2 - blink;
        if (clicked & GS_MOUSE_RIGHT)
            break;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        int hit = 0;
        for (; hit < 9; ++hit) {
            const uint8_t *r = medi_rects[hit];
            if (in.mouse_y >= r[0] && in.mouse_y <= r[2] && in.mouse_x >= r[1] && in.mouse_x <= r[3])
                break;
        }
        if (hit < 6)
            part = hit;
        if (hit < 6 || hit > 8)
            continue;
        if (me[0xc] < 10) {
            tc_message(1);
            break;
        }
        if (hit == 6 && o[8]) { /* the painkiller */
            const int lost = ref[0x1a] - ref[0xd];
            if (lost > ref[0x48]) {
                const int m = ref[0x3a] + lost - ref[0x48];
                ref[0x3a] = (uint8_t)(m > 100 ? 100 : m);
                ref[0x48] = (uint8_t)lost;
            }
            o[8]--;
            me[0xc] -= 10;
        }
        if (hit == 7 && o[9]) { /* the stimulant */
            const int e = ref[0xf] + 10;
            ref[0xf] = (uint8_t)(e > ref[0x1b] ? ref[0x1b] : e);
            ref[0xe] = (uint8_t)(ref[0xe] < 4 ? 0 : ref[0xe] - 4);
            o[9]--;
            me[0xc] -= 10;
        }
        if (hit == 8 && o[10]) { /* healing */
            if (ref[0x3f + part]) {
                ref[0x3f + part]--;
                const int h = ref[0xd] + 3;
                ref[0xd] = (uint8_t)(h > ref[0x1a] ? ref[0x1a] : h);
            }
            o[10]--;
            me[0xc] -= 10;
        }
    }
    free(bord);
    free(bits);
    if (body >= 0 && ref[0xe] < ref[0xd])
        tc_wake(body);
    tc_state = 1;
}
