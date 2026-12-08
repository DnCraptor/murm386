/*
 * Native GEOSCAPE: the geoscape screen.
 *
 * Stage 1: the globe (day and night, rotation, zoom, centring on a right
 * click), the clock and its speeds, the sidebar of GEOBORD.SCR. The game's
 * state is read from MISSDAT. Esc leaves with errorlevel 2 (GO.COM's END).
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* GEODATA/ENGLISH.DAT */
#define STR_SUNDAY 185
#define STR_JANUARY 626

#define TEXT_COLOR 244   /* the sidebar's light blue */
#define CLOCK_MS 80      /* a step of the clock */
#define ROTATE_LON 46    /* 0.10 rad a step, in 1/8 degree */
#define ROTATE_LAT 28    /* 0.06 rad */

typedef struct {
    int16_t x, y, w, h;
} rect;

static const rect speed_buttons[6] = {
    {257, 112, 31, 13}, {289, 112, 31, 13}, {257, 126, 31, 13},
    {289, 126, 31, 13}, {257, 140, 31, 13}, {289, 140, 31, 13},
};
/* 5 s steps a clock tick: 5 Secs, 1 Min, 5 Mins, 30 Mins, 1 Hour, 1 Day */
static const int16_t speed_steps[6] = {1, 12, 60, 360, 720, 17280};

static const rect btn_left = {259, 176, 12, 10}, btn_right = {283, 176, 12, 10};
static const rect btn_up = {271, 162, 13, 12}, btn_down = {271, 187, 13, 12};
static const rect btn_zoom_in = {295, 156, 23, 23}, btn_zoom_out = {300, 182, 13, 17};

static uint8_t *background;
static gs_font big, small;
static gs_strings strings;

static bool inside(const rect *r, int x, int y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

static void frame_rect(const rect *r, uint8_t color)
{
    for (int x = r->x; x < r->x + r->w; ++x) {
        gs_fb[r->y * GS_W + x] = color;
        gs_fb[(r->y + r->h - 1) * GS_W + x] = color;
    }
    for (int y = r->y; y < r->y + r->h; ++y) {
        gs_fb[y * GS_W + r->x] = color;
        gs_fb[y * GS_W + r->x + r->w - 1] = color;
    }
}

static void text_right(const gs_font *f, int right, int y, const char *s)
{
    gs_draw_text(f, right - gs_text_width(f, s), y, TEXT_COLOR, s);
}

static void text_center(const gs_font *f, int x, int w, int y, const char *s)
{
    int left = x + (w - gs_text_width(f, s)) / 2;
    if (left < GS_GLOBE_W) /* a long Russian weekday: keep it off the globe */
        left = GS_GLOBE_W;
    gs_draw_text(f, left, y, TEXT_COLOR, s);
}

static void draw_sidebar(const gs_time *t, int speed)
{
    char s[16];
    for (int y = 0; y < GS_H; ++y)
        memcpy(gs_fb + y * GS_W + GS_GLOBE_W, background + y * GS_W + GS_GLOBE_W,
               GS_W - GS_GLOBE_W);

    snprintf(s, sizeof(s), "%02d", t->hour);
    text_right(&big, 279, 74, s);
    gs_draw_text(&big, 280, 74, TEXT_COLOR, ":");
    snprintf(s, sizeof(s), "%02d", t->minute);
    text_right(&big, 303, 74, s);
    snprintf(s, sizeof(s), "%02d", t->second);
    gs_draw_text(&small, 307, 80, TEXT_COLOR, s);

    text_center(&small, 259, 59, 87, gs_str(&strings, STR_SUNDAY + t->weekday));
    snprintf(s, sizeof(s), "%d", t->day);
    text_center(&small, 259, 29, 94, s);
    text_center(&small, 288, 29, 94, gs_str(&strings, STR_JANUARY + t->month));
    snprintf(s, sizeof(s), "%d", t->year);
    text_center(&small, 259, 59, 101, s);

    frame_rect(&speed_buttons[speed], TEXT_COLOR);
}

static void draw_cursor(int mx, int my)
{
    /* a plain arrow, until the original's pointer is read */
    static const char *const arrow[] = {
        "X.........", "XX........", "XWX.......", "XWWX......", "XWWWX.....",
        "XWWWWX....", "XWWWWWX...", "XWWWWWWX..", "XWWWXXXX..", "XWXWX.....",
        "XX.XWX....", "X...XWX...", "....XX....",
    };
    for (int y = 0; y < 13; ++y)
        for (int x = 0; x < 10; ++x) {
            const char c = arrow[y][x];
            const int px = mx + x, py = my + y;
            if (c == '.' || px >= GS_W || py >= GS_H)
                continue;
            gs_fb[py * GS_W + px] = c == 'X' ? 0 : TEXT_COLOR;
        }
}

static bool key_pressed(const gs_input *in, int key)
{
    for (int i = 0; i < in->pressed_count; ++i)
        if (in->pressed[i] == key)
            return true;
    return false;
}

int gs_main(int argc, char **argv)
{
    uint8_t pal[768];
    gs_time now = {1999, 0, 1, 5, 0, 0, 0}; /* 1 January 1999, a Friday */
    const char *dir = "MISSDAT";
    (void)argc;
    (void)argv;

    background = malloc(GS_W * GS_H);
    if (!background || !gs_load_trig() || !gs_load_palette(0, pal) ||
        !gs_load_font(&big, "GEODATA/BIGLETS.DAT", 16, 16, 8) ||
        !gs_load_font(&small, "GEODATA/SMALLSET.DAT", 8, 9, 4) ||
        !gs_load_strings(&strings, "GEODATA/ENGLISH.DAT") ||
        !gs_load_scr("GEOGRAPH/GEOBORD.SCR", background) || !gs_globe_load()) {
        puts("GEOSCAPE: cannot read the game's files (run it from the game's directory).");
        return GS_EXIT_QUIT;
    }
    if (!gs_load_time(dir, &now))
        puts("GEOSCAPE: no saved state in MISSDAT, starting on 1 January 1999.");
    if (!plat_init()) {
        puts("GEOSCAPE: no video.");
        return GS_EXIT_QUIT;
    }
    plat_set_palette(pal, 0, 256);
    memcpy(gs_fb, background, GS_W * GS_H);

    gs_globe globe = {.cen_x = GS_GLOBE_W / 2, .cen_y = GS_H / 2, .cen_lat = -320};
    globe.radius = gs_globe_radius(globe.zoom);
    gs_input in = {0};
    unsigned prev_buttons = 0;
    int speed = 0;
    uint32_t clock_at = plat_ms();
    int exit_code = GS_EXIT_QUIT;
    bool globe_dirty = true;

    while (plat_running()) {
        plat_poll(&in);
        const unsigned clicked = in.buttons & ~prev_buttons;
        prev_buttons = in.buttons;

        if (key_pressed(&in, GS_KEY_ESC))
            break;

        /* the clock */
        const uint32_t ms = plat_ms();
        while ((int32_t)(ms - clock_at) >= CLOCK_MS) {
            clock_at += CLOCK_MS;
            const int before = now.minute;
            for (int i = 0; i < speed_steps[speed]; ++i)
                gs_time_step(&now, 5);
            if (now.minute != before || speed_steps[speed] > 12)
                globe_dirty = true;
        }
        if ((int32_t)(ms - clock_at) > 1000) /* too far behind: drop it */
            clock_at = ms;

        /* the sidebar's buttons */
        if (clicked & GS_MOUSE_LEFT) {
            for (int i = 0; i < 6; ++i)
                if (inside(&speed_buttons[i], in.mouse_x, in.mouse_y))
                    speed = i;
            if (inside(&btn_zoom_in, in.mouse_x, in.mouse_y) && globe.zoom < 5)
                ++globe.zoom, globe_dirty = true;
            if (inside(&btn_zoom_out, in.mouse_x, in.mouse_y) && globe.zoom > 0)
                --globe.zoom, globe_dirty = true;
        }
        if ((key_pressed(&in, GS_KEY_EQUAL) || key_pressed(&in, GS_KEY_KP_PLUS) ||
             key_pressed(&in, GS_KEY_PAGEUP)) && globe.zoom < 5)
            ++globe.zoom, globe_dirty = true;
        if ((key_pressed(&in, GS_KEY_MINUS) || key_pressed(&in, GS_KEY_KP_MINUS) ||
             key_pressed(&in, GS_KEY_PAGEDOWN)) && globe.zoom > 0)
            --globe.zoom, globe_dirty = true;
        globe.radius = gs_globe_radius(globe.zoom);

        /* rotation while an arrow is held */
        const bool held = (in.buttons & GS_MOUSE_LEFT) != 0;
        int dlon = 0, dlat = 0;
        if (in.keys[GS_KEY_LEFT] || (held && inside(&btn_left, in.mouse_x, in.mouse_y)))
            dlon -= ROTATE_LON;
        if (in.keys[GS_KEY_RIGHT] || (held && inside(&btn_right, in.mouse_x, in.mouse_y)))
            dlon += ROTATE_LON;
        if (in.keys[GS_KEY_UP] || (held && inside(&btn_up, in.mouse_x, in.mouse_y)))
            dlat -= ROTATE_LAT;
        if (in.keys[GS_KEY_DOWN] || (held && inside(&btn_down, in.mouse_x, in.mouse_y)))
            dlat += ROTATE_LAT;
        if (dlon || dlat) {
            /* the zoomed-in globe turns slower */
            const int div = globe.zoom + 1;
            globe.cen_lon = gs_wrap(globe.cen_lon + dlon / div);
            globe.cen_lat += dlat / div;
            if (globe.cen_lat < -720) globe.cen_lat = -720;
            if (globe.cen_lat > 720) globe.cen_lat = 720;
            globe_dirty = true;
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

        if (globe_dirty) {
            gs_globe_draw(&globe, &now, gs_fb);
            globe_dirty = false;
        }
        draw_sidebar(&now, speed);

        /* the cursor over a copy, so the globe needs no redraw under it */
        static uint8_t under[13 * 10];
        const int cx = in.mouse_x, cy = in.mouse_y;
        for (int y = 0; y < 13; ++y)
            for (int x = 0; x < 10; ++x)
                if (cx + x < GS_W && cy + y < GS_H)
                    under[y * 10 + x] = gs_fb[(cy + y) * GS_W + cx + x];
        draw_cursor(cx, cy);
        plat_present(gs_fb);
        for (int y = 0; y < 13; ++y)
            for (int x = 0; x < 10; ++x)
                if (cx + x < GS_W && cy + y < GS_H)
                    gs_fb[(cy + y) * GS_W + cx + x] = under[y * 10 + x];
    }

    plat_shutdown();
    return exit_code;
}
