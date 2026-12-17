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

bool tc_map_build(void); /* 0x31360's map */

/* the sprite of a part's MCD at animation frame f (0..7), NULL if none */
const uint8_t *tc_mcd_sprite(int mcd, int frame);

/* ---- the battlescape: tc_draw.c ---- */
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
bool tc_units_load(void);
void tc_light_ambient(void); /* 0x2efe0 */
void tc_light_units(void);   /* 0x2edd0 */
void tc_window_build(int x0, int y0); /* 0x3eaa0 */
void tc_unit_draw(uint8_t *ref, int y, int x, int phase, int shade, int part); /* 0x45fc0 */
void tc_tile_contents(int sy, int sx, int x, int y, int z, int shade);

#endif
