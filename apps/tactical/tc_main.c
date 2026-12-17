/*
 * Native TACTICAL: the program (the original's main, 0x2f200).
 *
 * Run as GO.COM runs it, TACTICAL "1" from the game's directory (anything
 * else: nothing done, as the original). A new battle's map from MISSDAT
 * (0x31360) with its units, items and light (tc_units.c), the view on the
 * first X-COM unit, the battlescape drawn as the original draws it.
 *
 * The map's cursor, the panel's buttons and the chosen unit's figures,
 * choosing and turning units (tc_panel.c); sight, walking, the turns,
 * the inventory, shooting (tc_fire.c: the hand's menu, aiming, the shot
 * in flight a step of the loop at a time), the aliens' turn (tc_ai.c), the
 * battle's end and its results for GEOSCAPE (tc_end.c), the options and the
 * battle saved, a saved one run again (tc_save.c); the sound effects
 * (tc_sound.c).
 * The camera also moves with the arrow keys and the mouse at the screen's
 * edges, the levels with Page Up / Page Down; Esc ends.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>

#define ANIM_MS 100 /* the original turns its frame each pass of its loop, unpaced */
#define MSG_MS 40 /* a pass of the original's loop for its messages */
#define WALK_MS 20 /* a step of a shot: the original's pass of its loop (a walk's: tc_walk_ms) */

/* 0x42280 (0x422e0 ... 0x42ac0 by the direction): the view moved a tile in
 * 2 ^ (speed - 1) steps of its pixels, a tick (1 / 72.8 s) each */
static void scroll_smooth(int dcx, int dcy)
{
    const int n = tc_scroll_steps(), ox = 16 * (dcy - dcx), oy = 8 * (dcx + dcy);
    tc_cam_x += dcx;
    tc_cam_y += dcy;
    for (int k = n - 1; k >= 0 && plat_running(); --k) {
        const uint32_t t0 = plat_ms();
        tc_scroll_ox = ox * k / n;
        tc_scroll_oy = oy * k / n;
        tc_draw_screen();
        gs_input in = {0};
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 1000 / 73);
    }
    tc_scroll_ox = tc_scroll_oy = 0;
}

int gs_main(int argc, char **argv)
{
    if (argc < 2 || atoi(argv[1]) != 1)
        return 0;
    /* 0x2f2c8: a saved battle (MISSDAT/SAVEINFO.DAT's flag, DIRECT.DAT) */
    const char *saved = tc_saved_dir();
    tc_options_load(); /* 0x2f450 */
    if (!tc_map_build(saved))
        return 1;
    tc_cam_z = tc_h - 1;
    tc_cam_x = tc_w / 2 - 10;
    tc_cam_y = tc_l / 2 - 2;
    if (!tc_units_load(saved) || !tc_panel_load() || !tc_sight_load() || !tc_turn_load() ||
        !tc_inv_load() || !tc_fire_load() || !tc_blast_load() || !tc_kit_load() ||
        !tc_end_load()) {
        puts("TACTICAL: cannot read the units.");
        return 1;
    }
    if (saved) {
        tc_load_rest(saved);
    } else if (tc_mission[0x4f]) { /* 0x31f7e, the light made after it (0x320a7) */
        tc_start_blasts();
        tc_light_ambient();
        tc_light_units();
    }
    if (!plat_init()) {
        puts("TACTICAL: no video.");
        return 1;
    }
    if (!tc_draw_load()) {
        plat_shutdown(true);
        puts("TACTICAL: cannot read the game's files.");
        return 1;
    }
    tc_sound_load(); /* SOUND.CFG's card, SOUND/SOUND1.CAT */
    gs_music_play(TC_MUSIC); /* 0x4ad5b: the battle's (11h) */
    if (saved) { /* 0x2f2f9: X-COM's side, no turn begun, the next unit */
        tc_side = 0;
        tc_opt[TC_OPT_MOVE] = tc_opt[TC_OPT_XCOM];
        tc_next_unit();
    } else { /* 0x2f200: twice 0x29490, the aliens' turn, then X-COM's first */
        tc_turn_begin(1);
        tc_turn_begin(0);
    }
    gs_input in = {0};
    uint32_t anim_at = plat_ms(), walk_at = plat_ms(), msg_at = plat_ms();
    bool dirty = true;
    unsigned held = 0;
    while (plat_running() && !tc_battle_over) {
        plat_poll(&in);
        const unsigned clicked = in.buttons & ~held;
        held = in.buttons;
        {
            const int on = tc_cursor_on, cx = tc_cursor_x, cy = tc_cursor_y;
            tc_cursor_from_mouse(in.mouse_x, in.mouse_y);
            if (on != tc_cursor_on || cx != tc_cursor_x || cy != tc_cursor_y)
                dirty = true;
        }
        if (tc_state == 2) { /* the inventory */
            if (in.mouse_x != tc_inv_mx || in.mouse_y != tc_inv_my)
                dirty = true;
            tc_inv_mx = in.mouse_x;
            tc_inv_my = in.mouse_y;
            if (clicked) {
                tc_inv_click(in.mouse_x, in.mouse_y, clicked);
                dirty = true;
            }
        } else if (tc_firing()) {
            /* the shot in flight: nothing taken */
        } else if (tc_state == 4) { /* the hand's menu */
            static int last_h = -1;
            tc_fire_mouse(in.mouse_x, in.mouse_y);
            const int h = in.mouse_x > 0x17 && in.mouse_x < 0x128 ? (200 - in.mouse_y) / 40 : -1;
            if (h != last_h)
                dirty = true;
            last_h = h;
            if (clicked) {
                tc_fire_menu_click(in.mouse_x, in.mouse_y, clicked);
                dirty = true;
            }
        } else if (clicked && !tc_walking()) {
            if (tc_state == 12 || tc_state == 14 || tc_state == 15 || tc_state == 18)
                tc_psi_click(in.mouse_x, in.mouse_y, clicked);
            else if ((tc_state == 3 || tc_state == 5 || tc_state == 7) &&
                ((clicked & GS_MOUSE_RIGHT) || ((clicked & GS_MOUSE_LEFT) && tc_cursor_on)))
                tc_fire_click(clicked);
            else
                tc_panel_click(in.mouse_x, in.mouse_y, clicked);
            dirty = true;
        }
        bool quit = false;
        for (int k = 0; k < in.pressed_count; ++k) {
            const int key = in.pressed[k];
            if (key == GS_KEY_ESC)
                quit = true;
            else if (key == GS_KEY_PAGEUP && tc_cam_z > 0)
                tc_cam_z--, dirty = true;
            else if (key == GS_KEY_PAGEDOWN && tc_cam_z < tc_h - 1)
                tc_cam_z++, dirty = true;
        }
        if (quit)
            break;
        const uint32_t now = plat_ms();
        if ((int32_t)(now - msg_at) >= MSG_MS) {
            msg_at = now;
            if (tc_message_tick())
                dirty = true;
        }
        if (tc_walking() && (int32_t)(now - walk_at) >= tc_walk_ms()) {
            walk_at = now;
            tc_walk_frame();
            dirty = true;
        }
        if (tc_firing() && (int32_t)(now - walk_at) >= WALK_MS) {
            walk_at = now;
            tc_fire_frame();
            dirty = true;
        }
        if (tc_state != 2 && !tc_firing()) {
            /* 0x2a800: the mouse at the edges (held there with a button
             * unless the scrolling is automatic, 0x2a837): by its third of
             * the edge up, down or across, the view kept within the map's
             * width less 12 and 8 before it, its length less 2 and 1 */
            const bool edge = tc_opt[TC_OPT_SCROLL_TYPE] || in.buttons;
            int mx = in.mouse_x, my = in.mouse_y;
            if (!edge)
                mx = my = 100;
            if (in.keys[GS_KEY_LEFT])
                mx = 0;
            if (in.keys[GS_KEY_RIGHT])
                mx = GS_W - 1;
            if (in.keys[GS_KEY_UP])
                my = 0;
            if (in.keys[GS_KEY_DOWN])
                my = GS_H - 1;
            int cx = tc_cam_x, cy = tc_cam_y;
            const bool xl = cx > -8, xh = cx < tc_w - 12, yl = cy > 1, yh = cy < tc_l - 2;
            if (mx < 4) {
                if (my < 50 && yl)
                    cy--;
                else if (my > 150 && xh)
                    cx++;
                else if (yl && xh)
                    cy--, cx++;
            } else if (mx > 0x13b) {
                if (my < 50 && xl)
                    cx--;
                else if (my > 150 && yh)
                    cy++;
                else if (xl && yh)
                    cx--, cy++;
            } else if (my < 4) {
                if (mx <= 50 && yl)
                    cy--;
                else if (mx >= 0x10e && xl)
                    cx--;
                else if (yl && xl)
                    cy--, cx--;
            } else if (my > 0xc5) {
                if (mx >= 0x10e && yh)
                    cy++;
                else if (mx <= 50 && xh)
                    cx++;
                else if (yh && xh)
                    cy++, cx++;
            }
            if (cx != tc_cam_x || cy != tc_cam_y) {
                scroll_smooth(cx - tc_cam_x, cy - tc_cam_y);
                dirty = true;
            }
        }
        if ((int32_t)(now - anim_at) >= ANIM_MS) {
            anim_at = now;
            tc_anim = (tc_anim + 1) & 7;
            tc_blink ^= 1;
            tc_anim4 = (tc_anim4 + 1) & 3;
            dirty = true;
        }
        if (dirty) {
            if (tc_state == 2)
                tc_inv_draw();
            else
                tc_draw_screen();
            dirty = false;
        }
        gs_ui_present(&in);
    }
    gs_music_stop();
    gs_sound_stop();
    plat_shutdown(true);
    return 0;
}
