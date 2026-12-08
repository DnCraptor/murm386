/*
 * Native GEOSCAPE for murm386: shared definitions.
 *
 * A replacement for UFO: Enemy Unknown's UFOEXE\GEOSCAPE.EXE that reads and
 * writes the original game's files. GO.COM's loop is kept: geoscape "0",
 * then tactical "1" / geoscape "1" until the geoscape exits with 2.
 */
#ifndef GS_INCLUDED_H
#define GS_INCLUDED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GS_W 320
#define GS_H 200
#define GS_GLOBE_W 256

/* exit codes for GO.COM ("if errorlevel 2 goto END" after each geoscape) */
#define GS_EXIT_TACTICAL 0
#define GS_EXIT_QUIT 2

/* Linux input key codes (the murm386 keyboard queue reports these) */
enum {
    GS_KEY_ESC = 1,
    GS_KEY_MINUS = 12,
    GS_KEY_EQUAL = 13,
    GS_KEY_KP_MINUS = 74,
    GS_KEY_KP_PLUS = 78,
    GS_KEY_UP = 103,
    GS_KEY_PAGEUP = 104,
    GS_KEY_LEFT = 105,
    GS_KEY_RIGHT = 106,
    GS_KEY_DOWN = 108,
    GS_KEY_PAGEDOWN = 109,
};

#define GS_MOUSE_LEFT 1
#define GS_MOUSE_RIGHT 2

typedef struct {
    int mouse_x, mouse_y; /* 0..319, 0..199 */
    unsigned buttons;     /* GS_MOUSE_* held now */
    bool keys[128];       /* held now */
    uint8_t pressed[16];  /* keys pressed since the last poll */
    int pressed_count;
} gs_input;

/* platform: gs_plat_ez.c (murm386) or gs_host.c */
bool plat_init(void);
void plat_shutdown(void);
void plat_set_palette(const uint8_t *rgb6, int first, int count);
void plat_present(const uint8_t *fb);
void plat_poll(gs_input *in);
uint32_t plat_ms(void);
bool plat_running(void);

/* resources: gs_res.c */
/* BIGLETS.DAT / SMALLSET.DAT: a glyph's advance is its width plus adv
 * (0 for the big font; -1 for the small one, whose outlines overlap) */
typedef struct {
    uint8_t *data;
    int w, h, count, space, adv;
} gs_font;

typedef struct {
    char *data;
    const char **str;
    int count;
} gs_strings;

extern uint8_t gs_fb[GS_W * GS_H];
extern int16_t gs_sin[2881], gs_cos[2881];

void *gs_load_file(const char *path, size_t *size);
bool gs_read_file(const char *path, long offset, void *dst, size_t size);
bool gs_load_palette(int index, uint8_t *rgb6);
bool gs_load_backpal(int index, uint8_t *rgb6); /* BACKPALS.DAT into 224..239 */
bool gs_load_scr(const char *path, uint8_t *dst);
bool gs_load_trig(void);
bool gs_load_font(gs_font *font, const char *path, int w, int h, int space, int adv);
int gs_text_width(const gs_font *font, const char *s);
void gs_draw_text(const gs_font *font, int x, int y, uint8_t color, const char *s);
bool gs_load_strings(gs_strings *t, const char *path);
const char *gs_str(const gs_strings *t, int index);

/* the original's interface: gs_ui.c */
extern gs_font gs_big, gs_small;
extern gs_strings gs_text;      /* GEODATA/ENGLISH.DAT */
extern uint8_t *gs_back;        /* GEOGRAPH/BACK01.SCR, the windows' picture */
extern uint8_t gs_palette[768];

bool gs_ui_load(void);
void gs_ui_palette(int backpal);
void gs_ui_window(int x, int y, int w, int h, int border);
void gs_ui_button(int x, int y, int w, int h, const char *label);
void gs_ui_text_center(const gs_font *f, int x, int w, int y, uint8_t color, const char *s);
void gs_ui_cursor_draw(int x, int y);
void gs_ui_cursor_hide(void);
void gs_ui_present(const gs_input *in);
bool gs_ui_inside(int x, int y, int w, int h, const gs_input *in);
const char *gs_ui_day_suffix(int day);

/* the start of the game: gs_menu.c */
enum { GS_MENU_NEW, GS_MENU_LOADED, GS_MENU_QUIT };
int gs_menu_start(int *difficulty, char *dir, size_t dir_size);

/* angles in X-COM units (1/8 degree, 2880 a turn); sines and cosines Q10 */
static inline int gs_wrap(int a)
{
    a %= 2880;
    return a < 0 ? a + 2880 : a;
}
int gs_isqrt(uint32_t v);
int gs_asin(int s);          /* s: Q10, -1024..1024 -> -720..720 */
int gs_atan2(int y, int x);  /* any scale -> 0..2879 */

/* game state: gs_save.c */
typedef struct {
    int year, month, day, weekday; /* month 0..11, weekday 0 = Sunday */
    int hour, minute, second;
} gs_time;

void gs_time_step(gs_time *t, int seconds);
bool gs_load_time(const char *dir, gs_time *t);

/* globe: gs_globe.c */
typedef struct {
    int cen_x, cen_y, radius;
    int cen_lon, cen_lat; /* X-COM units */
    int zoom;             /* 0..5 */
} gs_globe;

bool gs_globe_load(void);
void gs_globe_draw(const gs_globe *g, const gs_time *t, uint8_t *fb);
bool gs_globe_point(const gs_globe *g, int sx, int sy, int *lon, int *lat);
int gs_globe_radius(int zoom);

/* the geoscape: gs_main.c */
int gs_main(int argc, char **argv);

#endif
