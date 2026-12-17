/*
 * Native TACTICAL: the turns, as the original's 0x29490, and the
 * messages (0x72410).
 *
 * A side's turn (0x29490): the side changed (0x723ec); the items seen by
 * the new side and all units' seen marks cleared; for each unit (done and
 * passed marks cleared, 0x78 & E7h) of the new side, back from the other
 * side's control (UNIPOS 0x0a bit 40h); its fatal wounds (0x3f..0x44)
 * off its health (all of it: dead); stunned as much as its health:
 * unconscious; its stun down 1; its time units (TU most x (100 - 10 the
 * legs' wounds, 0x43 0x44) %, less as its items' weight (OBDATA 0x2b)
 * passes its strength (0x11)); its energy up by 0x23 x (100 - 10 the
 * body's wound, 0x42) %; its sight; X-COM's seen; the turns since seen
 * (UNIPOS 8) up. Then the light; X-COM's turn counted (0x7272e) and its
 * screen (0x36600: TAC00.SCR, "НЛО", the turn, whose, press a button);
 * then the panic (0x37810): a unit whose morale is under 50 panics when
 * a random 0..50 passes it (0x377c0), 1 frozen, 2 running (its hands'
 * items dropped, 0x38060, walking 15 at most each way at random), 3
 * berserk; a box tells (0x37f10); morale up 15.
 * The aliens' turn: "СКРЫТОЕ ПЕРЕМЕЩЕНИЕ" (0x36550) over the map while
 * they act unseen (0x156f0, tc_ai.c).
 *
 * A message (0x35f60): over the panel's bottom, its colour (0x73950)
 * brightening 24 passes, the string 0x73930[message] centred.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tc_side;                  /* 0x723ec */
int tc_turn;                  /* 0x7272e: X-COM's turns */
static int msg, msg_left, msg_k; /* 0x72410, 0x72706, 0x7473c */
static int16_t msg_str[20];   /* 0x73930 */
static uint8_t msg_col[12];   /* 0x73950: a byte of each */

bool tc_turn_load(void)
{
    uint8_t b[40];
    if (!tc_org_read(0x73930L, b, sizeof(b)))
        return false;
    for (int i = 0; i < 20; ++i)
        msg_str[i] = (int16_t)tc_le16(b + i * 2);
    uint8_t c[48];
    if (!tc_org_read(0x73950L, c, 48))
        return false;
    for (int i = 0; i < 12; ++i)
        msg_col[i] = c[i * 4];
    return true;
}

void tc_message(int m)
{
    if (m <= 0 || m >= 20 || tc_side)
        return;
    msg = m;
    msg_left = 0;
}

/* a pass of the main loop: true while a message shows */
bool tc_message_tick(void)
{
    if (!msg)
        return false;
    if (!msg_left) {
        msg_left = 24;
        msg_k = 0;
        return true;
    }
    if (--msg_left == 0) {
        msg = 0;
        return true;
    }
    if (msg_k < 11)
        msg_k++;
    return true;
}

void tc_message_draw(void)
{
    if (!msg)
        return;
    for (int r = 0; r < 24; ++r)
        memset(gs_fb + (176 + r) * GS_W + 48, msg_col[msg_k], 224);
    tc_text_center(160, 184, 0x10, tc_str(msg_str[msg]), false);
}

/* ---- waiting for the player ---- */

static void wait_click(uint32_t ms_most)
{
    gs_input in = {0};
    const uint32_t t0 = plat_ms();
    unsigned held = ~0u;
    while (plat_running()) {
        plat_poll(&in);
        gs_ui_present(&in);
        if ((in.buttons & ~held) || in.pressed_count)
            break;
        held = in.buttons;
        if (ms_most && (uint32_t)(plat_ms() - t0) >= ms_most)
            break;
    }
}

/* 0x36550 */
void tc_hidden_movement(void)
{
    tc_draw_screen();
    tc_box_back(0, 0, 144, GS_W, 6);
    tc_text_center(160, 0x48, 1, tc_str(55), true);
    gs_input in = {0};
    plat_poll(&in);
    gs_ui_present(&in);
}

/* 0x36600 */
static void turn_screen(void)
{
    memcpy(gs_fb, tc_tac00, GS_W * GS_H);
    tc_box_back(0, 0, GS_H, GS_W, 6);
    tc_text_center(160, 0x44, 1, tc_str(58), true);
    char line[96];
    snprintf(line, sizeof(line), "%s", tc_str(56));
    tc_text_center(160, 0x5c, 1, line, true);
    snprintf(line, sizeof(line), "%d", tc_turn);
    tc_text(188, 0x5c, 1, line, true);
    snprintf(line, sizeof(line), "%s%s", tc_str(57), tc_str(65 + (tc_side & 1)));
    tc_text_center(160, 0x6c, 1, line, true);
    tc_text_center(160, 0x84, 1, tc_str(59), true);
    wait_click(0);
}

/* ---- units ---- */

static void drop_hands(int u) /* 0x38060 */
{
    const uint8_t *p = tc_unipos[u];
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != (uint8_t)u || o[5] > 1)
            continue;
        o[1] = p[0];
        o[2] = p[1];
        o[3] = p[2];
        o[4] = 0xff;
        o[0xb] = (uint8_t)tc_floor_height((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
        o[0xc] |= tc_side == 0 ? 1 : 2;
    }
    uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    ref[0x35] = ref[0x36] = 0xff;
}

/* a unit dead (0x24110) */
static void unit_dies(int u)
{
    tc_uniref[tc_unit_ref[u]][0xd] = 0;
    tc_unit_down(u, true);
}

/* 0x29c30: the weight of its items */
static int weight(int u)
{
    int w = 0;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != (uint8_t)u)
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        if (d)
            w += d[0x2b];
    }
    return w;
}

/* 0x37f10 */
static void panic_box(int u)
{
    const uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    tc_select(u);
    tc_draw_screen();
    tc_box(12, 30, 120, 260, 0);
    char name[26];
    memcpy(name, ref + 0x56, 25);
    name[25] = 0;
    tc_text_center(160, 0x32, 1, name, true);
    tc_text_center(160, 0x46, 1, tc_str(ref[0x3c] == 3 ? 63 : 64), true);
    wait_click(150 * 1000 / 18);
}

/* 0x37810: the side's panic */
static void panics(void)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[9] != tc_side || ((p[0xa] & 4) && (p[0xa] & 0x18)))
            continue;
        uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        /* 0x377c0 */
        if (!ref[0x3c] && ref[0x3a] < 50) {
            if (gs_rand(50) > ref[0x3a])
                ref[0x3c] = (uint8_t)(gs_rand(2) + 1);
            else if (p[9] == 0)
                ref[0x55]++;
        }
        if (!ref[0x3c])
            continue;
        tc_select(u);
        if (tc_side == 0)
            panic_box(u);
        if (ref[0x3c] == 2) { /* running */
            drop_hands(u);
            const int x = (int8_t)p[0] + gs_rand(15), y = (int8_t)p[1] + gs_rand(15);
            tc_walk_to(u, x, y, (int8_t)p[2]);
            while (tc_walking()) {
                tc_walk_frame();
                tc_draw_screen();
                gs_input in = {0};
                plat_poll(&in);
                gs_ui_present(&in);
            }
        }
        if (ref[0x3c] == 3) /* berserk */
            tc_berserk(u);
        ref[0xc] = 0;
        ref[0x3c] = 0;
        ref[0x3a] = (uint8_t)(ref[0x3a] + 15);
    }
}

/* 0x29490: the turn of side */
void tc_turn_begin(int side)
{
    tc_grenades_turn(); /* 0x352a0 */
    if (tc_battle_end(false)) /* 0x294c2 */
        return;
    tc_side = side;
    tc_opt[TC_OPT_MOVE] = tc_opt[side ? TC_OPT_ALIENS : TC_OPT_XCOM]; /* 0x9357a */
    tc_doors_close(); /* 0x2bb80 */
    if (side == 0)
        tc_fire_turn(); /* 0x42c40, 0x42f60, 0x43550, 0x437f0, 0x43f80 */
    for (int i = 0; i < TC_ITEMS; ++i)
        tc_obpos[i][0xc] &= side == 0 ? ~1 : ~2;
    for (int u = 0; u < TC_UNITS; ++u)
        tc_unipos[u][0xa] &= ~1;
    tc_bodies_turn(side); /* 0x29880 */
    for (int u = 0; u < TC_UNITS; ++u) {
        uint8_t *p = tc_unipos[u];
        uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        ref[0x78] &= 0xe7;
        if ((p[0xa] & 2) && p[9] == side && (p[0xa] & 0x40)) {
            p[0xa] &= ~0x40;
            p[9] = side ? 0 : 1;
        }
        if (!(p[0xa] & 2) || p[9] != side || ((p[0xa] & 4) && (p[0xa] & 0x18)))
            goto seen;
        {
            int wounds = 0;
            for (int k = 0; k < 6; ++k)
                wounds += ref[0x3f + k];
            if (wounds >= ref[0xd]) {
                if (wounds) {
                    unit_dies(u);
                    goto seen;
                }
            } else {
                ref[0xd] = (uint8_t)(ref[0xd] - wounds);
            }
            /* stunned as much as its health: unconscious (0x245e0), with the fighting */
            if (ref[0xe])
                ref[0xe]--;
            int pct = 100 - 10 * (ref[0x43] + ref[0x44]);
            const int w = weight(u);
            if (w > ref[0x11] && w)
                pct = pct * ref[0x11] / w;
            ref[0xc] = (uint8_t)(ref[0x19] * pct / 100);
            const int e = ref[0xf] + (100 - 10 * ref[0x42]) * ref[0x23] / 100;
            ref[0xf] = (uint8_t)(e > ref[0x1b] ? ref[0x1b] : e);
            tc_sight(u);
            ref[0x3e] = 0;
            if (side == 0) {
                const int n = (p[0xa] & 4) ? 4 : 1;
                for (int q = 0; q < n && u + q < TC_UNITS; ++q)
                    tc_unipos[u + q][0xa] |= 1;
            }
        }
seen:
        if (p[8] != 0xff)
            p[8]++;
    }
    if (side == 0)
        tc_turn++;
    tc_halfturn++; /* 0x72728 */
    tc_light_ambient();
    tc_light_units();
    if (side == 0 && tc_turn > 0)
        turn_screen();
    panics();
    tc_state = 0;
    tc_selected = -1;
    if (side == 0)
        tc_next_unit();
}

/* the end button: the aliens' turn, then X-COM's */
void tc_end_turn(void)
{
    tc_cursor_mode = 0;
    tc_turn_begin(1);
    if (!tc_battle_over)
        tc_ai_turn(); /* 0x156f0 */
    if (!tc_battle_over)
        tc_turn_begin(0);
}
