/*
 * Native GEOSCAPE: the start of the game (geoscape "0"): the main menu, the
 * difficulty, the saved games; Options over the geoscape, loading and
 * saving. Positions and colours as the original draws them.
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
#define STR_SAVE_TITLE 791
#define STR_OPTIONS 315
#define STR_LOAD_GAME_OPT 316
#define STR_SAVE_GAME 317
#define STR_ABANDON 800
#define STR_NAME 68
#define STR_CANCEL 49
#define STR_BASE_NAME 145 /* "Base name?" */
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
    gs_ui_window_open(144, 90, 32, 20, 32, 20, 256, 160, 20, 136); /* 0x13399 */
    snprintf(title, sizeof(title), "%s", gs_str(&gs_text, STR_TITLE));
    char *sub = strchr(title, 2);
    if (sub)
        *sub++ = 0;
    gs_ui_text_center(&gs_big, 32, 256, 45, 138, title);
    if (sub)
        gs_ui_text_center(&gs_small, 32, 256, 61, 138, sub);
    for (int i = 0; i < 3; ++i)
        gs_ui_button(64, ys[i], 192, 20, gs_str(&gs_text, labels[i]), 134);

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
    gs_ui_window_open(64, 90, 192, 20, 64, 10, 192, 180, 20, 136); /* 0x13490 */
    gs_ui_text_center(&gs_small, 64, 192, 30, 138, gs_str(&gs_text, STR_DIFFICULTY));
    for (int i = 0; i < 5; ++i)
        gs_ui_button(80, 55 + 25 * i, 160, 18, gs_str(&gs_text, STR_BEGINNER + i), 134);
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

/* a row's time and date, as the original lists them */
/* a number as the original's 0x390a0/0x38f90 draw it: 2 pixels after each
 * digit that ends a group of three (0x6d444), the last one too */
static int number_gaps(int x, int y, int v)
{
    char s[12];
    snprintf(s, sizeof(s), "%d", v);
    const int n = (int)strlen(s);
    for (int i = 0; i < n; ++i) {
        const char d[2] = {s[i], 0};
        gs_draw_text(&gs_small, x, y, 138, d);
        x += gs_text_width(&gs_small, d);
        if ((n - i) % 3 == 1)
            x += 2;
    }
    return x;
}

/* a row's time and date as the original's 0x13acd: the hour at 195, ':',
 * the minute (a 0 before it under 10), the day at 225 and its suffix, the
 * month's name at 255, the year at 285 */
static void draw_when(int ty, int hour, int minute, int day, int month, int year)
{
    int x = number_gaps(195, ty, hour);
    gs_draw_text(&gs_small, x, ty, 138, ":");
    x += gs_text_width(&gs_small, ":");
    if (minute < 10)
        x = number_gaps(x, ty, 0);
    number_gaps(x, ty, minute);
    x = number_gaps(225, ty, day);
    gs_draw_text(&gs_small, x, ty, 138, gs_ui_day_suffix(day));
    gs_draw_text(&gs_small, 255, ty, 138, gs_str(&gs_text, STR_JANUARY + month));
    number_gaps(285, ty, year);
}

/* a row's name and the dots after it up to the time (0x275e0) */
static void draw_name(int ty, const char *name)
{
    gs_draw_text(&gs_small, 36, ty, 138, name);
    const int dot = gs_text_width(&gs_small, ".");
    for (int x = 36 + gs_text_width(&gs_small, name); x < 195 && dot > 0; x += dot)
        gs_draw_text(&gs_small, x, ty, 138, ".");
}

/* Linux key codes to the characters of a name: the Latin letters (the
 * Russian font's ЙЦУКЕН letters) and digits the original takes */
char gs_key_char(int key, bool shift)
{
    static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";
    char c = 0;
    if (key >= 2 && key <= 10)
        c = (char)('1' + key - 2);
    else if (key == 11)
        c = '0';
    else if (key == 12)
        c = '-';
    else if (key == 57)
        c = ' ';
    else if (key >= 16 && key <= 25)
        c = row1[key - 16];
    else if (key >= 30 && key <= 38)
        c = row2[key - 30];
    else if (key >= 44 && key <= 50)
        c = row3[key - 44];
    if (shift && c >= 'a' && c <= 'z')
        c = (char)(c - 32);
    /* the Russian release's own letters (its font's 0x80..0x8B, small and
     * capital by turns) on their ЙЦУКЕН keys: [ х, ] ъ, ; ж, ' э, , б, . ю */
    static const struct { uint8_t key, code; } ru[6] = {
        {26, 0x84}, {27, 0x86}, {39, 0x82}, {40, 0x88}, {51, 0x80}, {52, 0x8a},
    };
    for (int i = 0; i < 6; ++i)
        if (key == ru[i].key)
            c = (char)(ru[i].code + (shift ? 1 : 0));
    return c;
}

#define KEY_BACKSPACE 14
#define KEY_ENTER 28
#define KEY_KP_ENTER 96
#define KEY_LSHIFT 42
#define KEY_RSHIFT 54

/*
 * "Base name?" over the globe, as the original asks it for a new base: the
 * name typed in the big font with a blinking '*', Enter with a name to take
 * it, Esc to give up.
 */
bool gs_menu_base_name(gs_input *in, char *name)
{
    size_t len = 0;
    name[0] = 0;
    for (;;) {
        gs_ui_window(32, 60, 192, 80, 242);
        gs_ui_text_center(&gs_big, 32, 192, 76, 239, gs_str(&gs_text, STR_BASE_NAME));
        char shown[GS_BASE_NAME_MAX + 2];
        const bool cursor = (plat_ms() / 300) & 1;
        snprintf(shown, sizeof(shown), "%s%s", name, cursor ? "*" : "");
        gs_draw_text(&gs_big, 54, 108, 239, shown);
        plat_poll(in);
        gs_ui_present(in);
        const bool shift = in->keys[KEY_LSHIFT] || in->keys[KEY_RSHIFT];
        for (int i = 0; i < in->pressed_count; ++i) {
            const int k = in->pressed[i];
            if (k == GS_KEY_ESC)
                return false;
            if ((k == KEY_ENTER || k == KEY_KP_ENTER) && len)
                return true;
            if (k == KEY_BACKSPACE && len)
                name[--len] = 0;
            const char c = gs_key_char(k, shift);
            if (c && len < GS_BASE_NAME_MAX && gs_text_width(&gs_big, name) < 150) {
                name[len++] = c;
                name[len] = 0;
            }
        }
        if (!plat_running())
            return false;
    }
}

/*
 * The saved games' list: to load (a used slot) or to save (any slot, its
 * name typed in its row with the game's time and date beside it). Returns
 * the slot, -1 for Cancel or Esc.
 */
static int saves_list(gs_input *in, unsigned *prev, bool save, const gs_time *now,
                      char *name)
{
    save_info saves[SAVE_SLOTS];
    char s[16];

    gs_ui_palette(6);
    for (;;) {
        clear();
        gs_ui_window_open(144, 90, 32, 20, 0, 0, 320, 200, 20, 136); /* 0x1363a, 0x137d7 */
        gs_ui_text_center(&gs_big, 0, 320, 8, 239,
                          gs_str(&gs_text, save ? STR_SAVE_TITLE : STR_LOAD_TITLE));
        gs_draw_text(&gs_small, 36, 24, 239, gs_str(&gs_text, STR_NAME));
        gs_draw_text(&gs_small, 195, 24, 239, gs_str(&gs_text, STR_TIME));
        gs_draw_text(&gs_small, 225, 24, 239, gs_str(&gs_text, STR_DATE));
        for (int i = 0; i < SAVE_SLOTS; ++i) {
            const int y = 32 + 12 * i; /* rows of 12 (0x13c2f) */
            snprintf(s, sizeof(s), "%d", i + 1);
            gs_ui_button(10, y, 24, 12, s, 134);
            read_save_info(i, &saves[i]);
            if (!saves[i].used)
                continue;
            const save_info *v = &saves[i];
            draw_name(y + 2, v->name);
            draw_when(y + 2, v->hour, v->minute, v->day, v->month, v->year);
        }
        gs_ui_button(120, 172, 80, 16, gs_str(&gs_text, STR_CANCEL), 134);

        int slot = -2;
        while (slot == -2) {
            if (!click(in, prev) || gs_ui_inside(120, 172, 80, 16, in)) {
                slot = -1;
                break;
            }
            for (int i = 0; i < SAVE_SLOTS; ++i)
                if ((save || saves[i].used) && gs_ui_inside(10, 32 + 12 * i, 24, 12, in))
                    slot = i;
        }
        if (slot < 0 || !save)
            return slot;
        /* as the original (0x13850): the slot takes the game's date, the
         * window and the list drawn again without Cancel, then its name
         * (the old one to start from) typed by 0x3dfb0 at y 20 + 14 per
         * slot from the first, 26 at most, small, in 0x8b */
        saves[slot].used = true;
        saves[slot].year = now->year;
        saves[slot].month = now->month;
        saves[slot].day = now->day;
        saves[slot].hour = now->hour;
        saves[slot].minute = now->minute;
        clear();
        gs_ui_window(0, 0, 320, 200, 136);
        gs_ui_text_center(&gs_big, 0, 320, 8, 239, gs_str(&gs_text, STR_SAVE_TITLE));
        gs_draw_text(&gs_small, 36, 24, 239, gs_str(&gs_text, STR_NAME));
        gs_draw_text(&gs_small, 195, 24, 239, gs_str(&gs_text, STR_TIME));
        gs_draw_text(&gs_small, 225, 24, 239, gs_str(&gs_text, STR_DATE));
        for (int i = 0; i < SAVE_SLOTS; ++i) {
            const int y = 32 + 12 * i;
            snprintf(s, sizeof(s), "%d", i + 1);
            gs_ui_button(10, y, 24, 12, s, 134);
            if (!saves[i].used)
                continue;
            const save_info *v = &saves[i];
            draw_name(y + 2, v->name);
            draw_when(y + 2, v->hour, v->minute, v->day, v->month, v->year);
        }
        snprintf(name, 27, "%s", saves[slot].name);
        gs_ui_edit(in, name, 26, 36, 20 + 14 * (slot + 1), false, 0x8b);
        return slot;
    }
}

int gs_menu_saves(bool save, const gs_time *now, char *name)
{
    gs_input in;
    unsigned prev = ~0u;
    memset(&in, 0, sizeof(in));
    in.mouse_x = GS_W / 2;
    in.mouse_y = GS_H / 2;
    return saves_list(&in, &prev, save, now, name);
}

/*
 * Options over the geoscape: a window of 242 at 20,20 216x160, its title in
 * the big font at 239, four buttons of 240 at x 38, 180x20.
 */
int gs_menu_options(void)
{
    static const int16_t ys[4] = {60, 85, 110, 140};
    static const int16_t labels[4] = {STR_LOAD_GAME_OPT, STR_SAVE_GAME, STR_ABANDON, STR_CANCEL};
    gs_input in;
    unsigned prev = ~0u;
    memset(&in, 0, sizeof(in));
    in.mouse_x = GS_W / 2;
    in.mouse_y = GS_H / 2;

    gs_ui_window_open(112, 90, 32, 20, 20, 20, 216, 160, 20, 242); /* 0x3b83b */
    gs_ui_text_center(&gs_big, 20, 216, 32, 239, gs_str(&gs_text, STR_OPTIONS));
    for (int i = 0; i < 4; ++i)
        gs_ui_button(38, ys[i], 180, 20, gs_str(&gs_text, labels[i]), 240);
    for (;;) {
        if (!click(&in, &prev))
            return GS_OPT_CANCEL;
        for (int i = 0; i < 4; ++i)
            if (gs_ui_inside(38, ys[i], 180, 20, &in))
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
    gs_music_play(GS_MUSIC_MENU);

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
            const int slot = saves_list(&in, &prev, false, NULL, NULL);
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
