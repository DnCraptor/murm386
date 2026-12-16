/*
 * Native GEOSCAPE: the geoscape screen.
 *
 * geoscape "0": the start of the game (gs_menu.c), then the geoscape;
 * geoscape "1" (back from TACTICAL): straight to the geoscape with MISSDAT.
 * Esc leaves for DOS (errorlevel 0). A saved game made in a battle goes to
 * TACTICAL as the original sends it (gs_state_to_tactical, errorlevel 2).
 *
 * The sidebar as the original draws it over GEOBORD.SCR: the hours in the
 * big font in two 10-pixel cells ending at x 279, the colons at 279 and 303, the minutes at 283,
 * the seconds in the small font at 307; the weekday centred, the day with
 * its suffix, the month at 295, the year; the chosen speed's button with
 * its colours 246..251 turned over.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* GEODATA/ENGLISH.DAT */
#define STR_SUNDAY 185
#define STR_JANUARY 626
#define STR_NEW_BASE 283

#define TEXT_COLOR 244 /* the sidebar's light blue */
#define CLOCK_MS 80    /* a step of the clock */
#define BLINK_MS 100   /* the markers' blink: each state, all at once (OpenXcom's Globe::blink) */
#define MAX_EVENTS 128
/* the globe's turn while an arrow is held: once a step of the clock (the
 * original's loop, 0x29077..0x2930b), by the zoom: 120, 90, 60, 45, 30, 15
 * (1/8 degree) at the radii 90..720 */
static const int16_t rotate_steps[6] = {120, 90, 60, 45, 30, 15};

typedef struct {
    int16_t x, y, w, h;
} rect;

static const rect speed_buttons[6] = {
    {257, 112, 31, 13}, {289, 112, 31, 13}, {257, 126, 31, 13},
    {289, 126, 31, 13}, {257, 140, 31, 13}, {289, 140, 31, 13},
};
/* 5 s steps a clock tick: 5 Secs, 1 Min, 5 Mins, 30 Mins, 1 Hour, 1 Day */
static const int16_t speed_steps[6] = {1, 12, 60, 360, 720, 17280};

/* the globe's arrows and zoom as the original tests them (0x29040..,
 * 0x29323..) */
static const rect btn_left = {259, 176, 10, 11}, btn_right = {286, 176, 10, 11};
static const rect btn_up = {271, 162, 13, 11}, btn_down = {271, 188, 13, 12};
static const rect btn_zoom_in = {296, 156, 21, 21}, btn_zoom_out = {300, 182, 13, 17};
static const rect btn_intercept = {257, 0, 63, 11};
static const rect btn_options = {257, 48, 63, 11};
static const rect btn_funding = {257, 60, 63, 11};
static const rect btn_bases = {257, 12, 63, 11};
static const rect btn_ufopaedia = {257, 36, 63, 11};
static const rect btn_graphs = {257, 24, 63, 11};

/* run_geoscape's and options' outcomes besides GS_EXIT_* */
enum { GS_RUN_ON = -1, GS_RUN_ABANDON = -2, GS_RUN_LOADED = -3 };

static uint8_t *geobord;

static bool inside(const rect *r, int x, int y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

/* a sidebar button pressed, as the original's 0x29b34 and 0x39810: every
 * pixel of it 1F1h less itself, the label too */
static void press_button(const rect *r)
{
    for (int y = r->y; y < r->y + r->h; ++y)
        for (int x = r->x; x < r->x + r->w; ++x) {
            uint8_t *p = gs_fb + y * GS_W + x;
            *p = (uint8_t)(497 - *p);
        }
}

static void draw_sidebar(const gs_time *t, int speed)
{
    char s[16];
    for (int y = 0; y < GS_H; ++y)
        memcpy(gs_fb + y * GS_W + GS_GLOBE_W, geobord + y * GS_W + GS_GLOBE_W,
               GS_W - GS_GLOBE_W);

    /* the hours right-aligned as if every digit were 10 wide */
    snprintf(s, sizeof(s), "%d", t->hour);
    gs_draw_text(&gs_big, t->hour < 10 ? 269 : 259, 74, TEXT_COLOR, s);
    gs_draw_text(&gs_big, 279, 74, TEXT_COLOR, ":");
    snprintf(s, sizeof(s), "%02d", t->minute);
    gs_draw_text(&gs_big, 283, 74, TEXT_COLOR, s);
    gs_draw_text(&gs_big, 303, 74, TEXT_COLOR, ":");
    snprintf(s, sizeof(s), "%02d", t->second);
    gs_draw_text(&gs_small, 307, 80, TEXT_COLOR, s);

    const char *weekday = gs_str(&gs_text, STR_SUNDAY + t->weekday);
    gs_draw_text(&gs_small, 289 - gs_text_width(&gs_small, weekday) / 2, 87, TEXT_COLOR, weekday);
    snprintf(s, sizeof(s), "%d", t->day);
    gs_draw_text(&gs_small, 267, 94, TEXT_COLOR, s);
    gs_draw_text(&gs_small, 269 + gs_text_width(&gs_small, s), 94, TEXT_COLOR,
                 gs_ui_day_suffix(t->day));
    gs_draw_text(&gs_small, 295, 94, TEXT_COLOR, gs_str(&gs_text, STR_JANUARY + t->month));
    snprintf(s, sizeof(s), "%d", t->year);
    gs_draw_text(&gs_small, 288 - gs_text_width(&gs_small, s) / 2, 101, TEXT_COLOR, s);

    press_button(&speed_buttons[speed]);
}

/* "Select the site for a new base" over the globe (0x3ab5b: 0,0,256,28,
 * the words small at 8,10) */
static void draw_new_base_banner(void)
{
    gs_ui_window(0, 0, GS_GLOBE_W, 28, 242);
    gs_draw_text(&gs_small, 8, 10, 239, gs_str(&gs_text, STR_NEW_BASE));
}

/* the side's top buttons as the original's 0x397a0 finds them: x from 257,
 * the row y / 12 */
static bool side_hit(const rect *r, int x, int y)
{
    return x >= 257 && y >= 0 && y / 12 == r->y / 12;
}

/* pressed as there: shown, 10 retraces, then until the button is let go;
 * Funding (the 6th) is not pressed */
static void side_press(const rect *r, gs_input *in)
{
    press_button(r);
    plat_present(gs_fb);
    const uint32_t until = plat_ms() + 10 * 1000 / 70;
    do
        plat_present(gs_fb);
    while (plat_running() && (int32_t)(plat_ms() - until) < 0);
    while (plat_running() && (in->buttons & GS_MOUSE_LEFT)) {
        plat_poll(in);
        plat_present(gs_fb);
    }
}

static bool key_pressed(const gs_input *in, int key)
{
    for (int i = 0; i < in->pressed_count; ++i)
        if (in->pressed[i] == key)
            return true;
    return false;
}

/* A saved game made in a battle goes to TACTICAL as the original sends it. */
static int to_tactical(const char *dir)
{
    if (gs_state_to_tactical(dir))
        return GS_EXIT_TACTICAL;
    puts("GEOSCAPE: MISSDAT cannot be written.");
    return GS_EXIT_QUIT;
}

/*
 * Options over the geoscape: load (a battle's save goes to TACTICAL), save
 * (the state with its clock and its name into GAME_N), abandon the game (back
 * to the main menu). GS_RUN_ON to go on, GS_RUN_LOADED after a load.
 */
static int options(gs_time *now, bool new_game)
{
    char dir[16], name[32];
    switch (gs_menu_options()) {
    case GS_OPT_LOAD: {
        const int slot = gs_menu_saves(false, now, name);
        if (slot < 0)
            break;
        snprintf(dir, sizeof(dir), "GAME_%d", slot + 1);
        if (!gs_state_load(dir))
            break;
        if (gs_state_in_battle())
            return to_tactical(dir);
        return GS_RUN_LOADED;
    }
    case GS_OPT_SAVE: {
        /* a new game is not saved before its first base */
        if (new_game || !gs_state_loaded())
            break;
        const int slot = gs_menu_saves(true, now, name);
        if (slot < 0)
            break;
        snprintf(dir, sizeof(dir), "GAME_%d", slot + 1);
        gs_state_set_time(now);
        gs_state_set_name(name);
        if (!gs_state_save(dir))
            puts("GEOSCAPE: the game cannot be saved.");
        break;
    }
    case GS_OPT_ABANDON:
        return GS_RUN_ABANDON;
    default:
        break;
    }
    return GS_RUN_ON;
}

/* The geoscape until it is left: GS_EXIT_*, or GS_RUN_ABANDON. */
static int run_geoscape(gs_time *now, bool new_game)
{
    gs_music_play(GS_MUSIC_GEOSCAPE);
    gs_ui_palette(0);
    memcpy(gs_fb, geobord, GS_W * GS_H);

    gs_globe globe = {.cen_x = GS_GLOBE_W / 2, .cen_y = GS_H / 2};
    globe.radius = gs_globe_radius(globe.zoom);
    gs_input in;
    memset(&in, 0, sizeof(in));
    in.mouse_x = GS_W / 2;
    in.mouse_y = GS_H / 2;
    unsigned prev_buttons = ~0u;
    int speed = 0;
    uint32_t clock_at = plat_ms();
    bool globe_dirty = true;
    unsigned blink = 0;
    uint32_t turned_at = 0; /* the globe's last turn */
    int targeting = -1; /* the craft whose target is being chosen */
    bool placing_base = false; /* a new base's place being chosen (0x6d40c 2) */
    int saved_zoom = -1; /* the zoom before an interception */
    int dogfights = gs_dogfight_count();
    if (dogfights)
        gs_music_play(GS_MUSIC_INTERCEPT);

    while (plat_running()) {
        gs_ui_buttons_clear(); /* no button of a window closed clicks here */
        plat_poll(&in);
        const unsigned clicked = in.buttons & ~prev_buttons;
        prev_buttons = in.buttons;

        if (key_pressed(&in, GS_KEY_ESC))
            break;
        /* the original's 0x6d40c: while a base's place or a craft's target
           is chosen, the side's top buttons are not taken (0x397ab) and the
           clock stands (0x29537) */
        const bool modal = new_game || placing_base || targeting >= 0;

        /* a minimised interception's icon */
        if ((clicked & GS_MOUSE_LEFT) && gs_dogfight_click(in.mouse_x, in.mouse_y))
            globe_dirty = true;

        /* Options */
        if ((clicked & GS_MOUSE_LEFT) && !modal && side_hit(&btn_options, in.mouse_x, in.mouse_y)) {
            side_press(&btn_options, &in); /* held down while its window is open */
            const int r = options(now, new_game);
            if (r == GS_RUN_LOADED) {
                new_game = false;
                gs_state_time(now);
            } else if (r != GS_RUN_ON) {
                return r;
            }
            gs_ui_palette(0);
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            continue;
        }

        /* Bases */
        if ((clicked & GS_MOUSE_LEFT) && !modal && side_hit(&btn_bases, in.mouse_x, in.mouse_y)) {
            side_press(&btn_bases, &in);
            placing_base = gs_bases(&in, now->month);
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            speed = 0; /* as the original: 5 Secs after */
            continue;
        }

        /* Graphs */
        if ((clicked & GS_MOUSE_LEFT) && !modal && side_hit(&btn_graphs, in.mouse_x, in.mouse_y)) {
            side_press(&btn_graphs, &in);
            gs_graphs(&in, now->month, now->year);
            gs_ui_palette(0);
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            continue;
        }

        /* UFOpaedia */
        if ((clicked & GS_MOUSE_LEFT) && !modal && side_hit(&btn_ufopaedia, in.mouse_x, in.mouse_y)) {
            side_press(&btn_ufopaedia, &in);
            gs_ufopaedia(&in);
            gs_ui_palette(0);
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            continue;
        }

        /* Funding */
        if ((clicked & GS_MOUSE_LEFT) && !modal && side_hit(&btn_funding, in.mouse_x, in.mouse_y)) {
            gs_funding(&in, now->month);
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            continue;
        }

        /* Intercept: a ready craft gets a target, as the original (0x39d32) */
        if ((clicked & GS_MOUSE_LEFT) && !modal && side_hit(&btn_intercept, in.mouse_x, in.mouse_y)) {
            side_press(&btn_intercept, &in);
            const int c = gs_craft_intercept(&in, -1);
            if (gs_craft_ready(c))
                targeting = c;
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            continue;
        }

        /* the clock (standing while a place or a target is chosen) */
        const uint32_t ms = plat_ms();
        /* the original tells each at once; a busy hour's room, as OpenXcom's
           queue of popups has */
        static gs_craft_event events[MAX_EVENTS];
        int n_events = 0;
        while ((int32_t)(ms - clock_at) >= CLOCK_MS && !n_events) {
            clock_at += CLOCK_MS;
            if (modal)
                continue;
            const int before = now->minute;
            bool moved;
            n_events = gs_craft_run(now, speed_steps[speed], events, MAX_EVENTS, &moved);
            if (now->minute != before || speed_steps[speed] > 12 || moved)
                globe_dirty = true;
        }
        if (n_events) {
            /* the clock stands while the player answers, in turn */
            for (int i = 0; i < n_events; ++i) {
                /* over the globe and the clock at that moment */
                for (int y = 0; y < GS_H; ++y)
                    memcpy(gs_fb + y * GS_W, geobord + y * GS_W, GS_GLOBE_W);
                gs_globe_draw(&globe, now, gs_fb);
                gs_globe_markers(&globe, gs_fb, blink);
                draw_sidebar(now, speed);
                if (events[i].kind == GS_CRAFT_EV_INTERCEPT) {
                    /* as the original: 5 secs, the globe on the craft, zoomed in */
                    speed = 0;
                    gs_loc_pos(events[i].item, &globe.cen_lon, &globe.cen_lat);
                    if (globe.zoom < 3) {
                        if (saved_zoom < 0)
                            saved_zoom = globe.zoom;
                        globe.zoom = 3;
                        globe.radius = gs_globe_radius(globe.zoom);
                    }
                    if (!dogfights)
                        gs_music_play(GS_MUSIC_INTERCEPT);
                    dogfights = gs_dogfight_count();
                } else if (events[i].kind == GS_CRAFT_EV_SITE) {
                    /* as the original: asked, the battle written, the craft home */
                    const bool yes = gs_craft_site(&in, &events[i]);
                    bool battle = false;
                    if (yes) {
                        const int me = gs_loc_of_craft(events[i].craft);
                        if (gs_loc_kind(events[i].item) == 4) {
                            gs_music_play(GS_MUSIC_ALIEN_BASE);
                            battle = gs_battle_alien_base(me, events[i].item);
                        } else if (gs_loc_kind(events[i].item) == 8) {
                            gs_music_play(GS_MUSIC_TERROR);
                            battle = gs_battle_terror(me, events[i].item, now);
                        } else {
                            gs_music_play(GS_MUSIC_BRIEFING);
                            battle = gs_battle_site(me, events[i].item, now);
                        }
                        if (!battle) {
                            puts("GEOSCAPE: the battle cannot be written to MISSDAT.");
                            gs_music_play(GS_MUSIC_GEOSCAPE);
                        }
                    }
                    gs_craft_after_site(&events[i], battle);
                    speed = 0;
                    if (battle) {
                        gs_craft_briefing(&in, &events[i]);
                        if (gs_state_to_battle(now))
                            return GS_EXIT_TACTICAL;
                        puts("GEOSCAPE: MISSDAT cannot be written.");
                    }
                } else if (events[i].kind == GS_CRAFT_EV_TERROR) {
                    if (gs_craft_terror(&in, &events[i])) {
                        gs_loc_pos(events[i].item, &globe.cen_lon, &globe.cen_lat);
                        speed = 0;
                    }
                } else if (events[i].kind == GS_CRAFT_EV_MONTH) {
                    speed = 0;
                    if (gs_month_show(&in)) {
                        gs_game_ended();
                        return GS_RUN_ABANDON; /* the council's end: to the menu */
                    }
                } else if (events[i].kind == GS_CRAFT_EV_DAY) {
                    if (gs_day_show(&in))
                        speed = 0;
                } else if (events[i].kind == GS_CRAFT_EV_TRANSFERS) {
                    if (gs_econ_arrivals(&in))
                        speed = 0;
                } else if (events[i].kind == GS_CRAFT_EV_PRODUCTION) {
                    gs_econ_production(&in, events[i].id, events[i].craft, events[i].item);
                    speed = 0;
                } else if (events[i].kind == GS_CRAFT_EV_BASE_ATTACK) {
                    /* as the original: then 5 secs */
                    speed = 0;
                    if (gs_base_attack(&in, events[i].item) == GS_BASE_BATTLE) {
                        if (gs_state_to_battle(now))
                            return GS_EXIT_TACTICAL;
                        puts("GEOSCAPE: MISSDAT cannot be written.");
                    }
                    if (gs_game_lost()) {
                        gs_end_game(&in, 2); /* 0x17326 */
                        gs_game_ended();
                        return GS_RUN_ABANDON;
                    }
                } else if (events[i].kind == GS_CRAFT_EV_ARRIVED) {
                    if (gs_craft_arrived(&in, &events[i]))
                        targeting = events[i].craft;
                    speed = 0;
                } else if (gs_craft_message(&in, &events[i])) {
                    speed = 0;
                    if (events[i].kind == GS_CRAFT_EV_UFO_SEEN)
                        gs_loc_pos(events[i].item, &globe.cen_lon, &globe.cen_lat);
                }
            }
            memcpy(gs_fb, geobord, GS_W * GS_H);
            prev_buttons = ~0u;
            clock_at = plat_ms();
            globe_dirty = true;
            continue;
        }
        if ((int32_t)(ms - clock_at) > 1000) /* too far behind: drop it */
            clock_at = ms;
        bool markers_dirty = false; /* the blink: the markers alone drawn again */
        if (ms / BLINK_MS != blink) {
            blink = ms / BLINK_MS;
            markers_dirty = true;
        }

        /* the sidebar's buttons as the original takes a click of either
           button (0x2930b): the zoom (the right one to the end), the speeds
           by rows of 14 from y 112 and halves at x 289 */
        if (clicked & (GS_MOUSE_LEFT | GS_MOUSE_RIGHT)) {
            const bool right = (clicked & GS_MOUSE_RIGHT) != 0;
            const int mx = in.mouse_x, my = in.mouse_y;
            if (mx >= 257 && my >= 112 && my < 152)
                speed = (my - 112) / 14 * 2 + (mx >= 289);
            if (inside(&btn_zoom_in, mx, my) && globe.zoom < 5)
                globe.zoom = right ? 5 : globe.zoom + 1, globe_dirty = true;
            if (inside(&btn_zoom_out, mx, my) && globe.zoom > 0)
                globe.zoom = right ? 0 : globe.zoom - 1, globe_dirty = true;
        }
        if ((key_pressed(&in, GS_KEY_EQUAL) || key_pressed(&in, GS_KEY_KP_PLUS) ||
             key_pressed(&in, GS_KEY_PAGEUP)) && globe.zoom < 5)
            ++globe.zoom, globe_dirty = true;
        if ((key_pressed(&in, GS_KEY_MINUS) || key_pressed(&in, GS_KEY_KP_MINUS) ||
             key_pressed(&in, GS_KEY_PAGEDOWN)) && globe.zoom > 0)
            --globe.zoom, globe_dirty = true;
        globe.radius = gs_globe_radius(globe.zoom);
        /* any other key but Esc turns the globe's details over (0x28fe4); the
           arrows and the zoom keys are this port's own */
        for (int i = 0; i < in.pressed_count; ++i) {
            const int k = in.pressed[i];
            if (k != GS_KEY_ESC && k != GS_KEY_EQUAL && k != GS_KEY_KP_PLUS && k != GS_KEY_MINUS &&
                k != GS_KEY_KP_MINUS && k != GS_KEY_PAGEUP && k != GS_KEY_PAGEDOWN &&
                k != GS_KEY_UP && k != GS_KEY_DOWN && k != GS_KEY_LEFT && k != GS_KEY_RIGHT) {
                gs_globe_toggle_details();
                globe_dirty = true;
            }
        }

        /* rotation while an arrow is held */
        const bool held = (in.buttons & GS_MOUSE_LEFT) != 0;
        const int step = rotate_steps[globe.zoom < 0 ? 0 : globe.zoom > 5 ? 5 : globe.zoom];
        int dlon = 0, dlat = 0;
        if (in.keys[GS_KEY_LEFT] || (held && inside(&btn_left, in.mouse_x, in.mouse_y)))
            dlon -= step;
        if (in.keys[GS_KEY_RIGHT] || (held && inside(&btn_right, in.mouse_x, in.mouse_y)))
            dlon += step;
        if (in.keys[GS_KEY_UP] || (held && inside(&btn_up, in.mouse_x, in.mouse_y)))
            dlat -= step;
        if (in.keys[GS_KEY_DOWN] || (held && inside(&btn_down, in.mouse_x, in.mouse_y)))
            dlat += step;
        if (!dlon && !dlat) {
            turned_at = plat_ms() - CLOCK_MS; /* the next press turns at once */
        } else if ((int32_t)(plat_ms() - turned_at) >= CLOCK_MS) {
            turned_at = plat_ms();
            globe.cen_lon = gs_wrap(globe.cen_lon + dlon);
            /* over the poles as the original turns its tilt (0x290e0), whole
               turns here (the original's wrap at 2820 is not kept) */
            globe.cen_lat = gs_wrap(globe.cen_lat + dlat);
            globe_dirty = true;
        }

        /* the new game's first base: a left click on the globe, its name */
        if (new_game && (clicked & GS_MOUSE_LEFT) && in.mouse_x < GS_GLOBE_W) {
            int lon, lat;
            char name[GS_BASE_NAME_MAX + 1];
            if (gs_globe_point(&globe, in.mouse_x, in.mouse_y, &lon, &lat)) {
                if (gs_menu_base_name(&in, name) && gs_new_base(lon, lat, name)) {
                    new_game = false;
                    globe.cen_lon = lon; /* the original turns the globe to it */
                    globe.cen_lat = lat;
                }
                prev_buttons = ~0u;
                clock_at = plat_ms();
                globe_dirty = true;
            }
        }

        /* a new base's place: a click on the globe, or Cancel on the banner */
        if (placing_base && (clicked & GS_MOUSE_LEFT)) {
            int lon, lat;
            if (in.mouse_x >= 186 && in.mouse_x < 240 && in.mouse_y >= 8 && in.mouse_y < 20) {
                placing_base = false;
            } else if (in.mouse_x < GS_GLOBE_W && in.mouse_y >= 28 &&
                       gs_globe_point(&globe, in.mouse_x, in.mouse_y, &lon, &lat)) {
                if (gs_base_new(&in, lon, lat, now->month)) {
                    placing_base = false;
                    globe.cen_lon = lon; /* 0x239b0 */
                    globe.cen_lat = lat;
                }
                memcpy(gs_fb, geobord, GS_W * GS_H);
                prev_buttons = ~0u;
                clock_at = plat_ms();
            }
            globe_dirty = true;
        }

        /* a craft's target: a click on the globe, or Cancel on the banner */
        if (targeting >= 0 && (clicked & GS_MOUSE_LEFT)) {
            int lon, lat;
            if (gs_craft_target_cancel(in.mouse_x, in.mouse_y)) {
                targeting = -1;
            } else if (gs_craft_target_cydonia(&in, targeting, in.mouse_x, in.mouse_y)) {
                /* to Mars (0x3aa1c): the first stage written, its briefing */
                const int me = gs_loc_of_craft(targeting);
                targeting = -1;
                speed = 0;
                gs_music_play(GS_MUSIC_CYDONIA);
                if (gs_battle_cydonia(me)) {
                    gs_craft_cydonia_briefing(&in, 1, me);
                    if (gs_state_to_battle(now))
                        return GS_EXIT_TACTICAL;
                    puts("GEOSCAPE: MISSDAT cannot be written.");
                } else {
                    puts("GEOSCAPE: the battle cannot be written to MISSDAT.");
                }
                gs_music_play(GS_MUSIC_GEOSCAPE);
                gs_ui_palette(0);
                memcpy(gs_fb, geobord, GS_W * GS_H);
                prev_buttons = ~0u;
                clock_at = plat_ms();
            } else if (in.mouse_x < GS_GLOBE_W && in.mouse_y >= 28 &&
                       gs_globe_point(&globe, in.mouse_x, in.mouse_y, &lon, &lat)) {
                int found[8];
                const int n = gs_pick(&globe, in.mouse_x, in.mouse_y, true, found);
                if (n) { /* a UFO, a site, an alien base */
                    const int l = gs_pick_one(&in, found, n);
                    if (l >= 0 && gs_craft_to_object(&in, targeting, l))
                        targeting = -1;
                } else if (gs_craft_to_point(&in, targeting, lon, lat)) {
                    targeting = -1;
                }
                prev_buttons = ~0u;
                clock_at = plat_ms();
            }
            globe_dirty = true;
        } else if (!new_game && (clicked & GS_MOUSE_LEFT) && in.mouse_x < GS_GLOBE_W) {
            /* an object on the globe, by its kind (0x39926): a UFO's or a
             * site's window, a craft's orders, a base's crafts to launch, an
             * alien base's, a terror site's or a waypoint's window */
            int found[8];
            const int n = gs_pick(&globe, in.mouse_x, in.mouse_y, false, found);
            const int l = gs_pick_one(&in, found, n);
            const int c = gs_loc_craft(l);
            const int kind = l >= 0 ? gs_loc_kind(l) : 0;
            if (c >= 0) {
                if (gs_craft_orders(&in, c) == GS_CRAFT_TARGET)
                    targeting = c;
            } else if (kind == 1 || kind == 5 || kind == 6) {
                if (gs_ufo_info(&in, l)) {
                    gs_loc_pos(l, &globe.cen_lon, &globe.cen_lat);
                    speed = 0;
                }
            } else if (kind == 3) {
                const int b = gs_craft_intercept(&in, l);
                if (gs_craft_ready(b))
                    targeting = b;
            } else if (kind == 4 || kind == 7 || kind == 8) {
                gs_craft_site_info(&in, l);
            }
            if (n) {
                memcpy(gs_fb, geobord, GS_W * GS_H);
                prev_buttons = ~0u;
                clock_at = plat_ms();
                globe_dirty = true;
            }
        }

        /* a right click on the globe centres it there */
        if ((clicked & GS_MOUSE_RIGHT) && in.mouse_x < GS_GLOBE_W) {
            int lon, lat;
            if (gs_globe_point(&globe, in.mouse_x, in.mouse_y, &lon, &lat)) {
                globe.cen_lon = lon;
                globe.cen_lat = lat;
                globe_dirty = true;
            }
        }

        if (globe_dirty || markers_dirty) {
            if (globe_dirty) {
                for (int y = 0; y < GS_H; ++y)
                    memcpy(gs_fb + y * GS_W, geobord + y * GS_W, GS_GLOBE_W);
                gs_globe_draw(&globe, now, gs_fb);
            }
            gs_globe_markers(&globe, gs_fb, blink);
            if (new_game) {
                draw_new_base_banner();
            } else if (placing_base) { /* 0x3ab5b: with Cancel */
                draw_new_base_banner();
                gs_ui_button(186, 8, 54, 12, gs_str(&gs_text, 49), 0xf0);
            }
            else if (targeting >= 0)
                gs_craft_target_banner(targeting);
            globe_dirty = false;
        }
        draw_sidebar(now, speed);
        if (dogfights) {
            gs_dogfight_icons();
            if (gs_dogfight_open()) { /* the geoscape stands while one is open */
                uint8_t *backdrop = malloc(GS_W * GS_H);
                if (backdrop) {
                    memcpy(backdrop, gs_fb, GS_W * GS_H);
                    gs_dogfight_run(&in, backdrop, now->month);
                    free(backdrop);
                }
                gs_ui_palette(0);
                prev_buttons = ~0u;
                clock_at = plat_ms();
                globe_dirty = true;
            }
            if (!gs_dogfight_count()) { /* the last one over */
                dogfights = 0;
                gs_music_play(GS_MUSIC_GEOSCAPE);
                if (saved_zoom >= 0 && saved_zoom < globe.zoom) {
                    globe.zoom = saved_zoom;
                    globe.radius = gs_globe_radius(globe.zoom);
                }
                saved_zoom = -1;
                globe_dirty = true;
            }
        }
        gs_ui_present(&in);
    }

    return GS_EXIT_QUIT;
}

/* Leaving for DOS or TACTICAL: the music stopped, the machine as it was. */
static int leave(int code)
{
    gs_music_stop();
    gs_sound_stop();
    if (code == GS_EXIT_QUIT)
        gs_state_quit();
    plat_shutdown(code == GS_EXIT_QUIT);
    return code;
}

int gs_main(int argc, char **argv)
{
    geobord = malloc(GS_W * GS_H);
    if (!geobord || !gs_load_trig() || !gs_ui_load() ||
        !gs_load_scr("GEOGRAPH/GEOBORD.SCR", geobord) || !gs_globe_load()) {
        puts("GEOSCAPE: cannot read the game's files (run it from the game's directory).");
        return GS_EXIT_QUIT;
    }
    if (!plat_init()) {
        puts("GEOSCAPE: no video.");
        return GS_EXIT_QUIT;
    }
    gs_sound_init();

    bool from_tactical = argc > 1 && argv[1][0] == '1';
    for (;;) {
        gs_time now = {1999, 0, 1, 5, 12, 0, 0}; /* 1 January 1999, a Friday, noon */
        char dir[16] = "MISSDAT";
        bool new_game = false;
        int difficulty = 0;

        if (!from_tactical) {
            switch (gs_menu_start(&difficulty, dir, sizeof(dir))) {
            case GS_MENU_NEW:
                new_game = true;
                break;
            case GS_MENU_QUIT:
                return leave(GS_EXIT_QUIT);
            default:
                break;
            }
        }
        const bool back_from_battle = from_tactical;
        from_tactical = false;
        /* the original's tables (GEOSCAPE.ORG): without them nothing flies */
        gs_craft_init();
        gs_ufo_init();
        /* kept for this session only, as the original (IGLOB.DAT has no place) */
        if (new_game)
            gs_ufo_difficulty(difficulty);
        if (new_game && !gs_new_game())
            continue; /* without the original's tables: back to the menu */
        if (!new_game) {
            if (gs_state_load(dir))
                gs_state_time(&now);
            else
                puts("GEOSCAPE: the saved game cannot be read.");
            if (strcmp(dir, "MISSDAT") && gs_state_loaded() && gs_state_in_battle()) {
                return leave(to_tactical(dir));
            }
            if (back_from_battle && gs_state_loaded()) {
                gs_input in;
                memset(&in, 0, sizeof(in));
                in.mouse_x = GS_W / 2;
                in.mouse_y = GS_H / 2;
                gs_after_battle(&in, now.month);
                if (gs_game_ended())
                    continue; /* Cydonia's end: to the menu */
                if (gs_cydonia_next()) { /* its second stage (0x14adc) */
                    if (gs_state_to_battle(&now))
                        return leave(GS_EXIT_TACTICAL);
                    puts("GEOSCAPE: MISSDAT cannot be written.");
                }
                if (gs_game_lost()) {
                    gs_end_game(&in, 2); /* 0x17326 */
                    gs_game_ended();
                    continue; /* the last base lost: to the menu */
                }
            }
        }
        const int r = run_geoscape(&now, new_game);
        if (r != GS_RUN_ABANDON)
            return leave(r);
    }
}
