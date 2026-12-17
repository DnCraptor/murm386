/*
 * Native GEOSCAPE for murm386: shared definitions.
 *
 * A replacement for UFO: Enemy Unknown's UFOEXE\GEOSCAPE.EXE that reads and
 * writes the original game's files. GO.COM's loop is kept: geoscape "0",
 * then tactical "1" / geoscape "1" while the geoscape exits with 2.
 */
#ifndef GS_INCLUDED_H
#define GS_INCLUDED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GS_W 320
#define GS_H 200
#define GS_GLOBE_W 256

/* exit codes, as the original's (checked in DOSBox): 0 quit to DOS, 2 the
 * battle (GO.COM runs TACTICAL on errorlevel 2) */
#define GS_EXIT_QUIT 0
#define GS_EXIT_TACTICAL 2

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
void plat_shutdown(bool to_dos); /* to_dos: text mode 3 */
void plat_set_palette(const uint8_t *rgb6, int first, int count);
void plat_present(const uint8_t *fb);
void plat_poll(gs_input *in);
uint32_t plat_ms(void);
bool plat_running(void);
/* the OPL2 (AdLib) when the machine has one: a register and its value */
bool plat_opl(void);
void plat_opl_write(uint8_t reg, uint8_t val);
/* the MPU-401 at 330h in UART mode: whether there is one, a command to its
 * port 331h (FFh reset, 3Fh UART), a byte of MIDI out */
bool plat_mpu(void);
void plat_mpu_command(uint8_t cmd);
void plat_midi_write(uint8_t b);
/* the sound effects' bytes (unsigned 8-bit, mono) at rate on the Sound
 * Blaster at port and its DMA channel, taken from gs_sound_mix() as they
 * are played; false without one */
bool plat_pcm_start(unsigned rate, unsigned port, unsigned dma);
void plat_pcm_stop(void);

/* resources: gs_res.c */
/* BIGLETS.DAT / SMALLSET.DAT with the original's metrics (gs_res.c):
 * the small font's advances (0x67c30, a byte a code), the big font's
 * kerning (0x67cd1, 8 bytes a code from the space); without them a glyph
 * advances by its width plus adv, a space by space */
typedef struct {
    uint8_t *data;
    int w, h, count, space, adv;
    const uint8_t *advance, *kern;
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
void gs_font_metrics(void); /* the original's metrics, from GEOSCAPE.ORG */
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
void gs_ui_back(const char *path);
void gs_ui_spk(const char *path); /* an SPK picture onto the screen (0x1278d) */
void gs_ui_window(int x, int y, int w, int h, int border);
void gs_ui_window_open(int x0, int y0, int w0, int h0, int x, int y, int w, int h, int steps,
                       int border); /* growing from x0..h0 (0x24ae0) */
void gs_ui_button(int x, int y, int w, int h, const char *label, int base);
void gs_ui_text_center(const gs_font *f, int x, int w, int y, uint8_t color, const char *s);
/* numbers and money as the original's 0x38f90 draws them (2 pixels after
 * each group of three digits and after the last); the x after them */
int gs_ui_number(const gs_font *f, int x, int y, uint8_t color, long v);
int gs_ui_money(const gs_font *f, int x, int y, uint8_t color, long v);
void gs_ui_cursor_draw(int x, int y);
void gs_ui_cursor_hide(void);
void gs_ui_present(const gs_input *in);
bool gs_ui_inside(int x, int y, int w, int h, const gs_input *in);
/* text in lines of at most w pixels (broken at spaces and at '\n'), each
 * centred on cx, the block centred on cy (the original's 0x6d41a, 0x6d41c,
 * 0x6d418) */
void gs_ui_text_block(const gs_font *f, int cx, int w, int cy, int step, uint8_t color,
                      const char *s);
void gs_ui_wait_button(gs_input *in, int x, int y, int w, int h); /* or Esc */
/* the click of a button pressed (gs_ui_button's since the last window),
 * from plat_poll(); none kept on the geoscape itself */
void gs_ui_clicks(const gs_input *in);
void gs_ui_buttons_clear(void);

/* the original's list window (0x24c00): a window, its header and buttons
 * (drawn by header), the rows from y + top + 8 by row_h up to y + bottom - 16
 * (drawn by row) with up to 2 icons each (from the original's 11x8 ones),
 * the arrows to scroll it, the row under the pointer lit */
typedef struct gs_list {
    int x, y, w, h, color;
    int row_h, top, bottom;
    int count;
    const int16_t *items;
    void (*header)(const struct gs_list *l);
    void (*row)(const struct gs_list *l, int item, int y);
    int buttons;
    struct { int x, y, w, h; } button[2];
    int icons;
    int icon_x[2], icon_type[2];
    const void *ctx;
    int open_steps; /* > 0: the window opened from open_* in steps (0x24cad) */
    int open_x, open_y, open_w, open_h;
} gs_list;
typedef struct {
    int item;   /* the row's item clicked, -1 */
    int button; /* 1.. the button clicked (Esc: the last), 0 */
    int icon;   /* 1.. the row's icon pressed (item set), 0 */
} gs_list_pick;
/* a name typed over itself (0x3dfb0): max bytes with the 0, Enter ends */
void gs_ui_edit(gs_input *in, char *name, int max, int x, int y, bool big, int color);
/* until a button, a row or an icon; *first: the first row shown */
gs_list_pick gs_ui_list(gs_input *in, const gs_list *l, int *first);
const char *gs_ui_day_suffix(int day);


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

/*
 * The saved game: the original's files, kept as they are in memory (the
 * game's state is these records, as in the original). gs_state_save writes
 * them back byte for byte, with the clock put into IGLOB, SAVEINFO, UIGLOB.
 */
enum {
    GS_F_ACTS, GS_F_AKNOW, GS_F_ALIEN, GS_F_ASTORE, GS_F_BASE, GS_F_BPROD,
    GS_F_CRAFT, GS_F_DIPLOM, GS_F_FACIL, GS_F_IGLOB, GS_F_INTER, GS_F_LEASE,
    GS_F_LIGLOB, GS_F_LOC, GS_F_MISSIONS, GS_F_PRODUCT, GS_F_PROJECT,
    GS_F_PURCHASE, GS_F_RESEARCH, GS_F_SAVEINFO, GS_F_SOLDIER, GS_F_TRANSFER,
    GS_F_UIGLOB, GS_F_UP, GS_F_XBASES, GS_F_XCOM, GS_F_ZONAL,
    GS_F_COUNT
};

typedef struct {
    uint8_t *data;
    uint32_t size;
} gs_file;

extern gs_file gs_state[GS_F_COUNT];
extern const char *const gs_state_names[GS_F_COUNT];

bool gs_state_load(const char *dir);
bool gs_state_blank(void);
bool gs_state_save(const char *dir);
void gs_state_time(gs_time *t);
void gs_state_set_time(const gs_time *t);
bool gs_state_loaded(void);
bool gs_state_in_battle(void);
bool gs_state_to_tactical(const char *dir);
bool gs_state_to_battle(const gs_time *t);
/* MISSDAT/CODE.DAT 0, as the original leaves it when it quits to DOS */
void gs_state_quit(void);
void gs_state_set_name(const char *name);

/* a new game: gs_new.c */
bool gs_new_game(void);
int gs_new_soldier(void); /* hired, on its way: its index, -1 */
bool gs_new_base(int lon, int lat, const char *name);
/* the original's craft and UFO types: 13 records of 28 bytes (speed first) */
bool gs_org_craft_types(uint8_t *dst, size_t size);
/* the crafts' weapons: 6 records of 18 bytes (name, range, accuracy, damage,
 * reload, ..., the most ammunition 0x0C, ammunition an hour 0x0E, the
 * ammunition's item 0x10) */
bool gs_org_craft_weapons(uint8_t *dst, size_t size);
int gs_org_item_name(int item); /* its string, -1 if not known */
/* the UFOs' tables: 10 flight plans of 52 bytes (stages; per stage the
 * place, altitude, speed %; the time landed), 12 zones' places (6 kinds of
 * 10 boxes, lon/lat/lon range/lat range), the regions' (34) and the
 * countries' (37) boxes of 10 bytes (lon from/to, lat from/to, number);
 * the missions' 8 waves of 8 bytes (UFO type, UFOs, plan, time) for 8
 * kinds; the races by months played (5 x 7 missions x 10) */
bool gs_org_ufo_tables(uint8_t *plans, uint8_t *zones, uint8_t *regions, uint8_t *countries,
                       uint8_t *waves, uint8_t *races);
int gs_rand(int n); /* 0..n */
bool gs_org_read(long linear, void *dst, size_t len); /* the original's data at its address */

/* gs_battle.c: a crash or landing site's battle written to MISSDAT */
bool gs_battle_site(int craft_loc, int site_loc, const gs_time *t);
bool gs_battle_terror(int craft_loc, int site_loc, const gs_time *t);
bool gs_battle_alien_base(int craft_loc, int site_loc);
bool gs_battle_base_defence(int base_idx, int ufo_loc);
bool gs_battle_cydonia(int craft_loc);              /* the first stage (0x35140) */
bool gs_battle_cydonia2(const uint8_t *mission);    /* the second (0x35490) */

/* gs_basedef.c: a UFO at an X-COM base (its LOC entry): fired at, then the
 * base defended (the battle written) or destroyed; the UFO gone */
enum { GS_BASE_HELD, GS_BASE_BATTLE, GS_BASE_LOST };
int gs_base_attack(gs_input *in, int ufo_loc);
void gs_base_lost(int base_loc);
void gs_base_radars(int idx); /* its radars and hyperwave decoder counted */
/* after a base's defence battle: MISSION2.DAT's facilities kept, or all lost */
void gs_base_after_defence(int base_loc, const uint8_t *mission, bool held);
bool gs_game_lost(void); /* the last base lost */
/* the game's end (0x22450): 1 the council's, 2 lost, 3 won */
void gs_end_game(gs_input *in, int kind);
bool gs_game_ended(void); /* gs_end_game() shown since asked last */
bool gs_cydonia_next(void); /* Cydonia's second stage written since asked last */

/* gs_debrief.c: back from TACTICAL, its outcome taken and told */
bool gs_after_battle(gs_input *in, int month);
/* the interceptions' tables: the crafts' and UFOs' types (13 x 28 bytes from
 * the name), the weapons (6 x 18), the UFO shapes (9 x 13x13), the shots' (6
 * x 3x6), the shots' speeds and the reloading (27 int16), the messages (14) */
bool gs_org_dogfight(uint8_t *types, uint8_t *weapons, uint8_t *ufos, uint8_t *shots,
                     int16_t *numbers, int16_t *messages);

/* X-COM's crafts: gs_craft.c */
enum { GS_CRAFT_RETURN, GS_CRAFT_TARGET, GS_CRAFT_PATROL, GS_CRAFT_CANCEL };
enum {
    GS_CRAFT_EV_ARRIVED = 1, GS_CRAFT_EV_LOW_FUEL, GS_CRAFT_EV_NO_ITEM, GS_CRAFT_EV_UFO_SEEN,
    GS_CRAFT_EV_UFO_LOST, GS_CRAFT_EV_INTERCEPT, /* item: the craft's LOC entry */
    GS_CRAFT_EV_SITE,                           /* item: the site's LOC entry */
    GS_CRAFT_EV_TERROR,                         /* item: the new terror site's LOC entry */
    GS_CRAFT_EV_BASE_ATTACK,                    /* item: the UFO's LOC entry */
    GS_CRAFT_EV_TRANSFERS,                      /* gs_econ_arrivals() */
    GS_CRAFT_EV_PRODUCTION,                     /* craft: the base, item: the product, id: why */
    GS_CRAFT_EV_DAY,                            /* gs_day_show() */
    GS_CRAFT_EV_MONTH,                          /* gs_month_show() */
};
typedef struct {
    int kind, craft, item; /* the item missing (NO_ITEM), the waypoint (ARRIVED),
                              the UFO's LOC entry (UFO_SEEN, UFO_LOST) */
    bool refuel;           /* missing to refuel, else to rearm */
    int id, lon, lat;      /* the lost UFO's number and last place */
} gs_craft_event;

/* gs_econ.c: every hour, the transfers' arrivals and the manufacture */
int gs_econ_hour(int month, gs_craft_event *ev, int n, int max);
bool gs_econ_arrivals(gs_input *in); /* true: OK - 5 secs */
void gs_econ_production(gs_input *in, int why, int base_idx, int item);

/* gs_day.c: every day, the facilities, the research, the wounds */
const char *gs_item_name(int cls);                  /* an item's or craft's (0x17540) */
const char *gs_topic_name(int t, char *s, size_t size); /* a research topic's (0x19820) */
int gs_day_run(int month, gs_craft_event *ev, int n, int max);
bool gs_day_show(gs_input *in); /* true: 5 secs */

/* gs_month.c: the month's end: funding, maintenance, the report */
int gs_month_run(int month, int year, gs_craft_event *ev, int n, int max);
bool gs_month_show(gs_input *in); /* true: the game is over */
void gs_funding(gs_input *in, int month); /* the sidebar's Funding */
void gs_ufopaedia(gs_input *in);                /* the sidebar's UFOpaedia (0x44250) */
void gs_graphs(gs_input *in, int month, int year); /* the sidebar's Graphs (0x23ab0) */
void gs_ufopaedia_article(gs_input *in, int up); /* UP.DAT's entry up (0x448b0) */

/* gs_base.c: the sidebar's Bases */
bool gs_bases(gs_input *in, int month); /* true for a new base's place */
bool gs_base_new(gs_input *in, int lon, int lat, int month); /* placed (0x1e0b0) */
void gs_base_message(gs_input *in, int n, int color); /* the original's message n (0x391c0) */
int gs_base_free_hangars(int idx);                    /* 0x20160 */
void gs_base_sprite(int n, int x, int y);             /* BASEBITS.PCK's n */
/* gs_crew.c: the bases' soldiers (0x27670) and crafts (0x3d970) */
void gs_soldiers(gs_input *in, int idx, int base_loc);
void gs_crafts(gs_input *in, int idx, int base_loc);
/* gs_work.c: the bases' research (0x19140) and manufacture (0x1a420) */
void gs_research(gs_input *in, int idx);
void gs_manufacture(gs_input *in, int idx);
bool gs_craft_init(void);
/* the clock and the crafts on by steps of 5 seconds, stopped after the
 * moment that gave events: their number (to the player in that order) */
int gs_craft_run(gs_time *t, int steps, gs_craft_event *ev, int max, bool *moved);
/* true: OK - 5 secs; for a UFO seen: centre on it (and 5 secs) */
bool gs_craft_message(gs_input *in, const gs_craft_event *ev);

/* the UFOs and the alien missions: gs_ufo.c */
bool gs_ufo_init(void);
void gs_ufo_difficulty(int difficulty); /* this session's, 0 after a battle */
int gs_difficulty(void);
void gs_xcom_score(int lon, int lat, int points, int month); /* XCOM.DAT */
void gs_mission_after_battle(const uint8_t *ufo, const uint8_t *craft); /* a UFO brought down */
void gs_mission_start(void);
void gs_mission_first_base(int lon, int lat);
void gs_missions_half_hour(int month);
void gs_missions_day(int month);
void gs_missions_month(int month, int year); /* the new month's */
/* each half hour: the UFOs newly seen, the UFOs lost */
int gs_ufo_detect(int month, int *seen, int max, int *lost, int *nlost);
void gs_ufo_find_bases(void);                     /* each 10 minutes */
void gs_ufo_find_xbases(void);                    /* each 10 minutes */
int gs_ufo_zone(int lon, int lat);                /* the mission zone there */
int gs_ufo_country(int lon, int lat);             /* the country there, -1 */
int gs_ufo_heading(int loc);                      /* 0 north .. 7 north-west */
void gs_loc_pos(int loc, int *lon, int *lat);
bool gs_ufo_next_stage(int loc);     /* at the end of a stage of its flight plan: true when
                                        a terror ship made a terror site */
int gs_ufo_city(int loc);            /* a terror site's city: its name's string, -1 */
void gs_ufo_activity(int lon, int lat, int points, int month); /* ALIEN.DAT */
int gs_craft_intercept(gs_input *in, int base_loc); /* all (-1) or a base's: the craft chosen, or -1 */
void gs_craft_site_info(gs_input *in, int l);        /* a site, an alien base, a waypoint (0x399a0) */
void gs_craft_target_banner(int craft);
bool gs_craft_target_cydonia(gs_input *in, int craft, int x, int y); /* asked: true to go */
void gs_craft_cydonia_briefing(gs_input *in, int stage, int craft_loc);
bool gs_craft_target_cancel(int x, int y);
bool gs_craft_to_point(gs_input *in, int craft, int lon, int lat);
bool gs_craft_arrived(gs_input *in, const gs_craft_event *ev); /* true: redirect it */
int gs_craft_orders(gs_input *in, int craft);   /* GS_CRAFT_* */
int gs_pick_one(gs_input *in, const int *found, int n);                /* -1 none */
bool gs_craft_to_object(gs_input *in, int craft, int loc);
bool gs_ufo_info(gs_input *in, int loc); /* true: centre on it (and 5 secs) */
int gs_loc_craft(int loc); /* the craft of a LOC entry, -1 if not a craft */
int gs_loc_of_craft(int c); /* a craft's LOC entry, -1 if none */
int gs_loc_kind(int loc);   /* a LOC entry's type */
void gs_craft_go_home(int loc); /* the craft of LOC entry loc to its base */
bool gs_craft_site(gs_input *in, const gs_craft_event *ev);     /* "Начать задание?" */
void gs_craft_briefing(gs_input *in, const gs_craft_event *ev); /* the battle's briefing */
bool gs_craft_terror(gs_input *in, const gs_craft_event *ev);   /* a terror site: centre? */
void gs_craft_after_site(const gs_craft_event *ev, bool battle); /* then home */

/* interceptions: gs_dogfight.c */
bool gs_dogfight_init(void);
int gs_dogfight_count(void);
int gs_dogfight_engage(int craft_loc, int ufo_loc); /* its slot, -1 none */
void gs_dogfight_icons(void);                       /* the minimised ones */
bool gs_dogfight_run(gs_input *in, const uint8_t *backdrop, int month);
bool gs_dogfight_click(int x, int y); /* a minimised one's icon: opened */
bool gs_dogfight_open(void);           /* a window open */
bool gs_loc_is_ufo(int loc);
bool gs_craft_flying(int craft);
bool gs_craft_ready(int craft);

/* the menus: gs_menu.c */
enum { GS_MENU_NEW, GS_MENU_LOADED, GS_MENU_QUIT };
int gs_menu_start(int *difficulty, char *dir, size_t dir_size);
enum { GS_OPT_LOAD, GS_OPT_SAVE, GS_OPT_ABANDON, GS_OPT_CANCEL };
int gs_menu_options(void);
int gs_menu_saves(bool save, const gs_time *now, char *name); /* the slot, or -1 */
#define GS_BASE_NAME_MAX 15
bool gs_menu_base_name(gs_input *in, char *name); /* true with a name, false on Esc */
char gs_key_char(int key, bool shift); /* a key's character for a name, 0 if none */


static inline int gs_le16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static inline unsigned gs_le16u(const uint8_t *p) { return (unsigned)(p[0] | p[1] << 8); }
static inline int32_t gs_le32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
                     (uint32_t)p[3] << 24);
}
static inline void gs_put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void gs_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* globe: gs_globe.c */
typedef struct {
    int cen_x, cen_y, radius;
    int cen_lon, cen_lat; /* X-COM units */
    int zoom;             /* 0..5 */
} gs_globe;

/* the objects shown about a point (gs_craft.c), max 8; for a target only
 * what a craft can fly to */
int gs_pick(const gs_globe *g, int x, int y, bool target, int *found); /* max 8 */
bool gs_globe_on_land(int lon, int lat);
int gs_globe_polygon_at(int lon, int lat); /* -1 at sea */
int gs_globe_texture(int polygon_index);

bool gs_globe_load(void);
void gs_globe_draw(const gs_globe *g, const gs_time *t, uint8_t *fb);
bool gs_globe_point(const gs_globe *g, int sx, int sy, int *lon, int *lat);
bool gs_globe_project(const gs_globe *g, int lon, int lat, int *sx, int *sy);
void gs_globe_markers(const gs_globe *g, uint8_t *fb, unsigned blink);
int gs_globe_radius(int zoom);
void gs_globe_toggle_details(void); /* a key but Esc on the geoscape */

/* music: gs_music.c, SOUND/ADLIB.CAT */
#define GS_MUSIC_HZ 70
#define GS_MUSIC_MENU 12   /* the start of the game (the original's 8Ch) */
#define GS_MUSIC_GEOSCAPE 0 /* the geoscape (80h) */
#define GS_MUSIC_INTERCEPT 2 /* an interception (82h) */
#define GS_MUSIC_BRIEFING 3  /* a battle's briefing (83h) */
#define GS_MUSIC_TERROR 7    /* a terror site's briefing (87h) */
#define GS_MUSIC_ALIEN_BASE 4 /* an alien base's briefing (84h) */
#define GS_MUSIC_BASE_DEFENCE 6 /* a base's defence (86h) */
#define GS_MUSIC_CYDONIA 8   /* Cydonia's briefings (88h) */
bool gs_music_play(int track);
void gs_music_stop(void);
void gs_music_tick(void); /* GS_MUSIC_HZ times a second, from the timer */

/* sound effects: gs_sound.c, SOUND/SOUND2.CAT (the original's numbers) */
#define GS_SND_WINDOW 0      /* a window opened: one of 3 at random */
#define GS_SND_BUTTON 1      /* a button pressed */
#define GS_SND_WEAPON 3      /* + the craft weapon's type: fired */
#define GS_SND_UFO_HIT 9     /* a shot on the UFO */
#define GS_SND_UFO_DOWN 10   /* the UFO destroyed or coming down */
#define GS_SND_CRAFT_HIT 11  /* the UFO's shot on the craft */
#define GS_SND_CRAFT_LOST 12
void gs_sound_init(void);
void gs_sound_play(int effect);
void gs_sound_sample(int n); /* the catalog's sample n */
void gs_sound_catalog(const char *path, int most); /* TACTICAL's, at most kept */
void gs_sound_mix(uint8_t *out, unsigned n);
void gs_sound_stop(void);
bool gs_sound_music_wanted(void); /* SOUND.CFG: the music not "none" */
bool gs_sound_music_roland(void); /* SOUND.CFG: the music on the Roland */

/* the geoscape: gs_main.c */
int gs_main(int argc, char **argv);

#endif
