/*
 * Native TACTICAL for murm386: shared definitions.
 *
 * A replacement for UFO: Enemy Unknown's UFO2EXE\TACTICAL.EXE (the battle),
 * built on the native GEOSCAPE's platform, resources, sound and music
 * (apps/geoscape). The original's code is the model; its tables are read
 * at run time from the original kept as UFO2EXE\TACTICAL.ORG.
 */
#ifndef TC_INCLUDED_H
#define TC_INCLUDED_H

#include "../geoscape/gs.h"

/* the original's data at its linear address (UFO2EXE\TACTICAL.ORG) */
bool tc_org_read(long linear, void *dst, size_t len);

static inline int tc_le16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static inline unsigned tc_le16u(const uint8_t *p) { return p[0] | p[1] << 8; }
static inline uint32_t tc_le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* a whole file, NULL when missing (0x1e870) */
uint8_t *tc_load(const char *path, size_t *size);

/* ---- the map: tc_map.c ---- */

/* MCD records (0x82504): 62 bytes, the original's own pointers at 0x16 (its
 * terrain's TAB) and 0x1a (its PCK) kept here as the set's number */
#define TC_MCD_SIZE 62
#define TC_MCDS 256
enum {
    MCD_FRAMES = 0x00, MCD_LOFT = 0x08, MCD_DOOR_UFO = 0x1e, MCD_DOOR = 0x23,
    MCD_DIE = 0x2c, MCD_ALT = 0x2e, MCD_LEVEL = 0x31, MCD_LIGHT = 0x3a,
};
typedef struct {
    uint8_t rec[TC_MCD_SIZE];
    uint8_t set; /* its terrain set (the PCK and TAB) */
} tc_mcd;

typedef struct {
    char name[10];
    uint8_t *pck, *tab;
    size_t pck_size, tab_size;
    int frames;
} tc_set;

extern tc_mcd tc_mcds[TC_MCDS];
extern int tc_mcd_count;
extern tc_set tc_sets[24];
extern int tc_set_count;

/* the map (0x8dd60): 4 bytes a tile (floor, west wall, north wall, object),
 * tile (z, x, y) at (z * w + x) * l + y, z 0 the top level; and its byte a
 * tile arrays: 0x8dd54 what is seen (more than 3: seen, bits 0, 1 its
 * walls), 0x8dd5c and 0x8dd58 the light */
extern int tc_w, tc_l, tc_h, tc_wl;
extern uint8_t *tc_map, *tc_seen, *tc_light, *tc_light2;
extern uint8_t tc_geodata[0x5c], tc_mission[0xaa];

bool tc_map_build(const char *saved); /* 0x31360's map; a saved battle's (0x2d610) */

/* the sprite of a part's MCD at animation frame f (0..7), NULL if none */
const uint8_t *tc_mcd_sprite(int mcd, int frame);

/* ---- the battlescape: tc_draw.c ---- */
extern int tc_scroll_ox, tc_scroll_oy; /* the view's pixels still to scroll (0x42280) */
extern int tc_cam_x, tc_cam_y, tc_cam_z; /* 0x723f6, 0x723f8, 0x723fa */
extern int tc_anim;                      /* 0x72705: 0..7 */
extern int tc_clip_r, tc_clip_l, tc_clip_b, tc_clip_t; /* 0x93580/2/4/6 */

void tc_sprite(const uint8_t *s, int x, int y, int w); /* 0x1483c */
void tc_sprite32(const uint8_t *s, int x, int y, int shade); /* 0x14b38 */
void tc_draw_map(void); /* 0x3ef00 */
bool tc_draw_load(void);
void tc_draw_screen(void);

/* ---- the units and items: tc_units.c ---- */
#define TC_UNITS 80
#define TC_UNIPOS_SIZE 14
#define TC_UNIREF_SIZE 0x7c
#define TC_ITEMS 170
#define TC_OBPOS_SIZE 16
extern uint8_t tc_unipos[TC_UNITS][TC_UNIPOS_SIZE]; /* 0x87bb4 */
extern uint8_t tc_uniref[TC_UNITS][TC_UNIREF_SIZE]; /* 0x88014 */
extern uint8_t tc_obpos[TC_ITEMS][TC_OBPOS_SIZE];   /* 0x87114 */
extern uint8_t tc_unit_ref[TC_UNITS]; /* a place's unit (the original's pointer at 4) */
extern int tc_selected;               /* the chosen unit's place (0x8c2cc) */

void tc_routes_reset(void);
void tc_routes_load(const char *name, int x, int y, int levels);
bool tc_units_load(const char *saved);
void tc_sky_light(uint8_t b[2]); /* 0x935ab, 0x935aa: BGLOB.DAT */
void tc_chryssalid(int u, bool zombie); /* 0x1e3c0 */
void tc_unit_fall_frame(const uint8_t *ref, int frame); /* NULL: none */
void tc_light_ambient(void); /* 0x2efe0 */
void tc_light_units(void);   /* 0x2edd0 */
void tc_window_build(int x0, int y0); /* 0x3eaa0 */
void tc_unit_draw(uint8_t *ref, int y, int x, int phase, int shade, int part); /* 0x45fc0 */
void tc_tile_contents(int sy, int sx, int x, int y, int z, int shade);
bool tc_window_unit(int x, int y, int z);
const uint8_t *tc_obdata(int type); /* GEODATA/OBDATA.DAT's record, NULL */
void tc_floorob(int frame, int y, int x, int shade); /* UNITS/FLOOROB.PCK's */

/* ---- the controls: tc_panel.c ---- */
extern int tc_state;          /* 0x72404: 0 nothing chosen, 1 a unit */
extern int tc_view_mode;      /* 0x723fc: 1 the levels up to the one viewed, 2 all */
extern int tc_reserve;        /* 0x73e66 */
extern int tc_cursor_on, tc_cursor_x, tc_cursor_y, tc_cursor_mode; /* 0x723f2, ee, f0, f4 */
extern int tc_blink, tc_anim4; /* 0x72d94, 0x72d96 */
static inline int tc_view_top(void) { return tc_view_mode == 2 ? 0 : tc_cam_z; }

bool tc_panel_load(void);
void tc_panel_draw(void);
void tc_cursor_from_mouse(int mx, int my); /* 0x3ee40 */
void tc_cursor_back(int sy, int sx, int x, int y, int z);
void tc_cursor_front(int sy, int sx, int x, int y, int z);
void tc_panel_click(int mx, int my, unsigned clicked);
void tc_view_on(int x, int y, int z); /* 0x28180 */
void tc_select(int u);                /* 0x38780 */
void tc_next_unit(void);              /* 0x29130 */
void tc_turn_to(int dir);             /* 0x39d50: a time unit an eighth */
const uint8_t *tc_smoke(int frame);   /* UFOGRAPH/SMOKE.PCK's */
const uint8_t *tc_cursor_frame(int f); /* UFOGRAPH/CURSOR.PCK's */

/* ---- sight: tc_sight.c ---- */
extern int tc_spotted_count, tc_spotted[10]; /* 0x72412, 0x824dc */
bool tc_sight_load(void);
void tc_sight(int u);       /* 0x48230 */
void tc_sight_units(int u); /* 0x49300 alone */
void tc_sight_trail(int x, int y, int z, int dir); /* 0x489e0 */
int tc_distance(int x0, int y0, int x1, int y1); /* 0x2eda0: 2 the longer + the shorter */
extern int tc_spotted_new; /* counts the aliens newly seen (0x72414) */
int tc_facing(int x0, int y0, int x1, int y1); /* 0x39c80 */
bool tc_spend(uint8_t *ref, int cost);          /* 0x280a0 */
void tc_turn_free(int u, int dir);

void tc_spk(const uint8_t *p, size_t size); /* 0x131a3: an SPK picture */
void tc_number(int x, int y, int v, uint8_t color); /* 0x1f3b0 */

/* ---- the inventory: tc_inv.c ---- */
extern int tc_inv_mx, tc_inv_my;
bool tc_inv_load(void);
void tc_inv_open(void);
void tc_inv_draw(void);
void tc_inv_click(int mx, int my, unsigned clicked);
void tc_inv_hands(void); /* 0x446b0 */
int tc_inv_hand(int u, int hand); /* the hand's item (0: section 3, 1: 2), -1 */
int tc_inv_clip(int item);        /* the clip in it, -1 */
int tc_inv_section(int u, int slot); /* a slot's section (2, 3 the hands) */

/* ---- texts: tc_text.c ---- */
extern uint8_t *tc_tac00; /* UFOGRAPH/TAC00.SCR */
bool tc_text_load(void);
const char *tc_str(int i); /* GEODATA/ENGLISH2.DAT's */
int tc_text_width(const char *s, bool large);
void tc_text(int x, int y, uint8_t color, const char *s, bool large); /* 0x35520 */
void tc_text_center(int cx, int y, uint8_t color, const char *s, bool large);
void tc_box_back(int y, int x, int h, int w, int c); /* 0x13204 */
void tc_box(int y, int x, int h, int w, int style);  /* 0x36100 */

/* ---- turns and messages: tc_turn.c ---- */
extern int tc_side, tc_turn; /* 0x723ec, 0x7272e */
bool tc_turn_load(void);
void tc_turn_begin(int side); /* 0x29490 */
void tc_end_turn(void);
void tc_message(int m);       /* 0x72410 */
void tc_hidden_movement(void); /* 0x36550 */
bool tc_message_tick(void);
void tc_message_draw(void);

/* ---- the walk: tc_walk.c ---- */
int tc_floor_height(int x, int y, int z); /* 0x26f70 */
bool tc_walk_to(int unit, int x, int y, int z); /* 0x38820 */
bool tc_walking(void);
void tc_unit_level(bool down); /* the panel's unit up (0x2a230) / down (0x29c90) */
typedef struct { int x, y, z, part; } tc_door_t;
extern tc_door_t tc_doors[3]; /* 0x7270a ...: a UFO door opening */
extern int tc_door_pic;       /* its picture, -1 none */
void tc_doors_close(void);    /* 0x2bb80 */
bool tc_free_near(int unit, int x, int y, int z, int *nx, int *ny); /* 0x28230 + 0x3bea0 */
void tc_walk_frame(void); /* a step of its animation */
void tc_walk_draw(void);  /* the walking unit over the map */
/* the aliens' walks (0x16760): why one stopped (0x72740: 1 its time units,
 * 3 the check before a step, 4 a unit seen or a reaction, 5 no way, 6 it
 * fell), the time units kept (0x769e4) and the check before each step,
 * false to stop */
extern int tc_walk_why, tc_walk_keep;
extern bool (*tc_walk_ahead)(int x, int y, int z);
extern bool (*tc_walk_stop)(void); /* after a step: stopped when true (0x1e290) */
int tc_route_cost(int unit, int x, int y, int z); /* 0x3a610 */
void tc_route_first(int *x, int *y, int *z);
bool tc_route_at(int i, int *x, int *y, int *z); /* 0x93152's places */
bool tc_way_beside(int unit, int tx, int ty, int tz, int *bx, int *by); /* 0x164e0 */

/* ---- shooting: tc_fire.c ---- */
bool tc_fire_load(void);
void tc_fire_menu(int hand);  /* 0x33d20: a hand's button */
void tc_fire_mouse(int mx, int my);
void tc_fire_menu_draw(void); /* 0x33de0 */
void tc_fire_menu_click(int mx, int my, unsigned clicked);
void tc_fire_click(unsigned clicked); /* aiming: 0x22910, 0x249c0 */
void tc_psi_click(int mx, int my, unsigned clicked); /* states 12, 14, 15, 18 */
void tc_waypoints_tile(int sy, int sx, int x, int y, int z); /* 0x3fdca */
void tc_waypoints_draw(void);         /* 0x3e760: the launch's button */
void tc_unit_info(int u);             /* 0x1f500: tc_info.c */
void tc_minimap(void); /* the panel's map, 0x41a70 */
bool tc_firing(void);
int tc_kind_field(int kind, int off); /* 0x73e6e's */
void tc_fire_frame(void);
void tc_fire_tile(int sy, int sx, int x, int y, int z); /* the shot's trail */
void tc_fire_draw(void);      /* its hit */
void tc_hurt(int u, int side, int body, int power, int dtype, int actor); /* 0x23ba0 */
extern bool tc_hurt_quiet;  /* 0x23ba0's edx 0: no fall shown (an explosion's) */
extern bool tc_zombie_blow; /* 0x71c94: a chryssalid's victim, its fall not shown */
void tc_unit_down(int u, bool dead); /* 0x24110, 0x245e0 */
int tc_damage_mod(int dtype, int kind); /* 0x74740 */
bool tc_sees(int viewer, int u);        /* 0x455f0 */
bool tc_react(int actor);               /* 0x257c0: reaction fire */
bool tc_ahead_of(int vx, int vy, int tx, int ty, int dir); /* 0x49950 */
extern bool tc_react_seen;    /* the actor seen by the other side (0x73aa0) */
bool tc_ai_weapon(int u, int pct[3]); /* 0x17ba0, 0x18ae0 */
bool tc_can_react(int u);             /* 0x25b10: a snap shot now */
bool tc_ai_line(int u, int target);   /* 0x44a10, 0x184b0 */
int tc_ai_own_power(int u);           /* 0x17ba0's for its own weapon */
bool tc_ai_fire(int u, int target, int mode); /* 0x175c0's shot */
bool tc_ai_fire_at(int u, int x, int y, int z, int mode); /* at the object of a place */
void tc_berserk(int u);               /* 0x37bf0 */
bool tc_ai_throw_aim(int u, int item, int x, int y, int z); /* 0x45720 */
void tc_ai_throw(int u, int item, int x, int y, int z);     /* 0x19e20 */
bool tc_ai_blaster_way(int u, const int (*pts)[3], int n, int x, int y, int z); /* 0x1acb0 */
void tc_ai_blaster(int u, int type, int power, const int (*pts)[3], int n, bool seen); /* 0x1a4d0 */
bool tc_cover_line(int u, int x0, int y0, int x1, int y1, int z); /* 0x41770 */
bool tc_los(int x0, int y0, int z0, int x1, int y1, int z1); /* 0x49710: tile to tile, through smoke */
int tc_smoke_at(int x, int y, int z); /* the smoke's density on the tile */

/* ---- the battle's end: tc_end.c ---- */
extern bool tc_battle_over;  /* 0x73ac2: the results written */
extern bool tc_control_gone; /* 0x73f0e */
extern int tc_acting;        /* the alien acting */
bool tc_end_load(void);
void tc_score_death(int u);  /* 0x244e4 */
bool tc_battle_end(bool abort); /* 0x2ac10 */
void tc_abort(void);         /* 0x2d9c0 */
void tc_button(int y, int x, int h, int w, int c, const char *s); /* 0x36810 */
void tc_end_scores(int16_t v[7], bool set); /* 0x73ac8 ... but the tanks' lost */

/* ---- the aliens' turn: tc_ai.c ---- */
void tc_ai_start(int u, int node); /* 0x33309: a unit placed at its node */
void tc_ai_turn(void);             /* 0x156f0 */
extern uint8_t tc_nodes[][24];     /* 0x80d6c: the route nodes */
extern int tc_node_count;          /* 0x72822 */

/* ---- explosions and grenades: tc_blast.c ---- */
extern int tc_halfturn; /* 0x72728: the sides' turns */
extern bool tc_blast_start; /* 0x71d64 */
void tc_start_blasts(void); /* 0x31f7e */
bool tc_blast_load(void);
void tc_explode(int x, int y, int z, int power, int reach, int kind); /* 0x20a10 */
void tc_items_fall(int x, int y, int z); /* 0x26da0 */
void tc_grenades_turn(void);             /* 0x352a0 */
void tc_mine_set(int item);
void tc_mines(int x, int y, int z);      /* 0x35450 */
void tc_burn(int u);                     /* 0x43b70 */
void tc_fire_effects(void);              /* 0x437f0 */
void tc_ignite(int x, int y, int z, int d); /* 0x43bd0 */
void tc_fire_turn(void);                 /* X-COM's turn: 0x42c40 ... */
int tc_smoke_on(int x, int y, int z);
void tc_cloud_tile(int sy, int sx, int x, int y, int z, int shade);
void tc_clouds_io(uint8_t *bits, size_t bits_len, uint8_t *refs, bool set); /* SMOKBIT, SMOKREF */

/* ---- the scanner, the medikit, waking: tc_kit.c ---- */
bool tc_kit_load(void);
void tc_scanner(void);        /* 0x1ff70 */
void tc_medikit(int kit);     /* 0x20120 */
bool tc_wake(int item);       /* 0x29a40 */
void tc_bodies_turn(int side); /* 0x29880 */

/* ---- the options, the battle saved and loaded: tc_save.c ---- */
enum { TC_OPT_SCROLL, TC_OPT_MOVE, TC_OPT_XCOM, TC_OPT_ALIENS, TC_OPT_FIRE, TC_OPT_SCROLL_TYPE };
extern int tc_opt[6]; /* 0x73e5a, 0x9357a, 0x73e5c, 0x73e5e, 0x73e60, 0x73e64 */
void tc_options_load(void);          /* MISSDAT/OPTION.DAT */
void tc_options_bytes(uint8_t b[12]);
int tc_walk_ms(void);                /* a step of a walk: 0x9357a's retraces */
int tc_scroll_steps(void);
const char *tc_saved_dir(void);      /* 0x2f2c8: the saved battle's directory, NULL */
bool tc_load_map(const char *dir);   /* 0x2cfd0 */
bool tc_load_units(const char *dir);
void tc_load_rest(const char *dir);
void tc_options(void);               /* 0x2b840 */

/* ---- the sound effects: tc_sound.c; the battle's music, ADLIB.CAT's ---- */
#define TC_MUSIC 17
extern int tc_floor_sound;  /* 0x72d9a */
bool tc_sound_load(void);
void tc_sound(int effect);  /* 0x4b2db */
int tc_walk_sound(int u);   /* 0x3d080's effect, 0 footsteps */
int tc_death_sound(int u);  /* 0x71fac */

#endif
