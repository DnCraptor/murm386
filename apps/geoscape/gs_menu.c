/*
 * Native GEOSCAPE: the start of the game (geoscape "0"): the main menu, the
 * difficulty, the saved games. Positions and colours as the original draws
 * them; the load screen's columns are approximate.
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

#define STR_TITLE 779     /* "UFO" \x02 "Enemy Unknown" */
#define STR_NEW_GAME 780
#define STR_LOAD_GAME 781
#define STR_DIFFICULTY 782
#define STR_BEGINNER 783  /* .. 787 */
#define STR_TIME 788
#define STR_DATE 789
#define STR_LOAD_TITLE 790
#define STR_QUIT 801
#define STR_NAME 68
#define STR_CANCEL 49
#define STR_JANUARY 626

#define SAVE_SLOTS 10

static void clear(void)
{
    memset(gs_fb, 0, GS_W * GS_H);
}

/* waits for a click (pressed) and returns where it was; false: Esc */
static bool click(gs_input *in, unsigned *prev)
{
    for (;;) {
        plat_poll(in);
        const unsigned now = in->buttons;
        const unsigned pressed = now & ~*prev;
        *prev = now;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return false;
        gs_ui_present(in);
        if (pressed & GS_MOUSE_LEFT)
            return true;
        if (!plat_running())
            return false;
    }
}

static int main_menu(gs_input *in, unsigned *prev)
{
    static const int16_t ys[3] = {90, 118, 146};
    static const int16_t labels[3] = {STR_NEW_GAME, STR_LOAD_GAME, STR_QUIT};
    char title[64];

    gs_ui_palette(0);
    clear();
    gs_ui_window(32, 20, 256, 160, 136);
    snprintf(title, sizeof(title), "%s", gs_str(&gs_text, STR_TITLE));
    char *sub = strchr(title, 2);
    if (sub)
        *sub++ = 0;
    gs_ui_text_center(&gs_big, 32, 256, 45, 138, title);
    if (sub)
        gs_ui_text_center(&gs_small, 32, 256, 61, 138, sub);
    for (int i = 0; i < 3; ++i)
        gs_ui_button(64, ys[i], 192, 20, gs_str(&gs_text, labels[i]));

    for (;;) {
        if (!click(in, prev)) {
            if (!plat_running())
                return 2;
            continue;
        }
        for (int i = 0; i < 3; ++i)
            if (gs_ui_inside(64, ys[i], 192, 20, in))
                return i;
    }
}

static int difficulty_menu(gs_input *in, unsigned *prev)
{
    gs_ui_palette(0);
    clear();
    gs_ui_window(64, 10, 192, 180, 136);
    gs_ui_text_center(&gs_small, 64, 192, 30, 138, gs_str(&gs_text, STR_DIFFICULTY));
    for (int i = 0; i < 5; ++i)
        gs_ui_button(80, 55 + 25 * i, 160, 18, gs_str(&gs_text, STR_BEGINNER + i));
    for (;;) {
        if (!click(in, prev))
            return -1;
        for (int i = 0; i < 5; ++i)
            if (gs_ui_inside(80, 55 + 25 * i, 160, 18, in))
                return i;
    }
}

/* SAVEINFO.DAT: 0x02 the name, 0x1C year, month (0..11), day, hour, minute */
typedef struct {
    bool used;
    char name[28];
    int year, month, day, hour, minute;
} save_info;

static void read_save_info(int slot, save_info *s)
{
    char path[32];
    uint8_t d[0x26];
    snprintf(path, sizeof(path), "GAME_%d/SAVEINFO.DAT", slot + 1);
    memset(s, 0, sizeof(*s));
    if (!gs_read_file(path, 0, d, sizeof(d)))
        return;
    s->used = true;
    memcpy(s->name, d + 2, 26);
    s->name[26] = 0;
    s->year = d[0x1c] | d[0x1d] << 8;
    s->month = d[0x1e] | d[0x1f] << 8;
    s->day = d[0x20] | d[0x21] << 8;
    s->hour = d[0x22] | d[0x23] << 8;
    s->minute = d[0x24] | d[0x25] << 8;
    if (s->month < 0 || s->month > 11)
        s->month = 0;
}

static int load_menu(gs_input *in, unsigned *prev)
{
    save_info saves[SAVE_SLOTS];
    char s[16];

    gs_ui_palette(6);
    clear();
    gs_ui_window(0, 0, 320, 200, 136);
    gs_ui_text_center(&gs_big, 0, 320, 8, 239, gs_str(&gs_text, STR_LOAD_TITLE));
    gs_draw_text(&gs_small, 36, 24, 239, gs_str(&gs_text, STR_NAME));
    gs_draw_text(&gs_small, 195, 24, 239, gs_str(&gs_text, STR_TIME));
    gs_draw_text(&gs_small, 225, 24, 239, gs_str(&gs_text, STR_DATE));
    for (int i = 0; i < SAVE_SLOTS; ++i) {
        const int y = 32 + 14 * i;
        snprintf(s, sizeof(s), "%d", i + 1);
        gs_ui_button(10, y, 24, 12, s);
        read_save_info(i, &saves[i]);
        if (!saves[i].used)
            continue;
        const save_info *v = &saves[i];
        const int ty = y + 2;
        gs_draw_text(&gs_small, 36, ty, 138, v->name);
        /* the leader up to the time, 142 and 143 by turns */
        for (int x = 36 + gs_text_width(&gs_small, v->name) + 1; x < 195; ++x)
            gs_fb[(ty + 7) * GS_W + x] = (uint8_t)(142 + (x & 1));
        snprintf(s, sizeof(s), "%d", v->hour);
        int x = 195;
        gs_draw_text(&gs_small, x, ty, 138, s);
        x += gs_text_width(&gs_small, s) + 2;
        gs_draw_text(&gs_small, x, ty, 138, ":");
        snprintf(s, sizeof(s), "%02d", v->minute);
        gs_draw_text(&gs_small, x + 2, ty, 138, s);
        snprintf(s, sizeof(s), "%d", v->day);
        gs_draw_text(&gs_small, 225, ty, 138, s);
        gs_draw_text(&gs_small, 227 + gs_text_width(&gs_small, s), ty, 138,
                     gs_ui_day_suffix(v->day));
        gs_draw_text(&gs_small, 255, ty, 138, gs_str(&gs_text, STR_JANUARY + v->month));
        /* the year with a gap after its thousands, as the original lists it */
        snprintf(s, sizeof(s), "%d", v->year);
        const char first[2] = {s[0], 0};
        gs_draw_text(&gs_small, 285, ty, 138, first);
        gs_draw_text(&gs_small, 291, ty, 138, s + 1);
    }
    gs_ui_button(120, 172, 80, 16, gs_str(&gs_text, STR_CANCEL));

    for (;;) {
        if (!click(in, prev))
            return -1;
        if (gs_ui_inside(120, 172, 80, 16, in))
            return -1;
        for (int i = 0; i < SAVE_SLOTS; ++i)
            if (saves[i].used && gs_ui_inside(10, 32 + 14 * i, 24, 12, in))
                return i;
    }
}

int gs_menu_start(int *difficulty, char *dir, size_t dir_size)
{
    gs_input in;
    unsigned prev = ~0u; /* a button held from before is not a click */
    memset(&in, 0, sizeof(in));
    in.mouse_x = GS_W / 2;
    in.mouse_y = GS_H / 2;

    for (;;) {
        switch (main_menu(&in, &prev)) {
        case 0: {
            const int d = difficulty_menu(&in, &prev);
            if (d < 0)
                continue;
            *difficulty = d;
            return GS_MENU_NEW;
        }
        case 1: {
            const int slot = load_menu(&in, &prev);
            if (slot < 0)
                continue;
            snprintf(dir, dir_size, "GAME_%d", slot + 1);
            return GS_MENU_LOADED;
        }
        default:
            return GS_MENU_QUIT;
        }
    }
}
