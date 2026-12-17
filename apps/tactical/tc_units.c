/*
 * Native TACTICAL: the units and the items of a new battle (0x31360's
 * part after the map), their light, and how the original draws them.
 *
 * MISSDAT (written by GEOSCAPE): OBPOSREF.DAT the items (0x87114, 16
 * bytes each: the type (GEODATA/OBDATA.DAT's, -1 none), x, y, z, the
 * owner (-1 on the ground), its place, the item it is in (word, -1 none),
 * its height on the floor (0x0b), who has seen it (0x0c)); UNIPOS.DAT
 * the units' places (0x87bb4, 14 bytes: x, y, z (x -1 to be placed), the
 * side (9: 0 X-COM, 1 the aliens, 2 civilians), the flags (0x0a: 1 seen,
 * 2 in the battle, 4 a big unit's, 0x18 which of its four)); UNIREF.DAT
 * the units (0x88014, 0x7c bytes: the type (0), the facing (0x0a), the
 * hands' items (0x35, 0x36), aiming (0x6f), the flags (0x78) ...), the
 * four places of a big unit one unit.
 *
 * A unit's pictures (UNITS/name.PCK and .TAB by its type, the table
 * 0x7234a; the chryssalid's zombies as well), placed (0x33130) on the
 * route nodes of its rank (0x72d8d for X-COM's, 0x72d55 by the alien's
 * rank) not taken, its kind's (flying, small) able, at random, facing at
 * random; the nodes from ROUTES/name.RMP (0x32610: 24 bytes each, its
 * place moved with its block, its links (4, 7 .. 16, below 0FBh) past the
 * nodes before), a terrain's block's only where nothing landed on it.
 *
 * The light (0x2efe0, 0x2edd0): the sky's (MISSION.DAT 0x4a's, through
 * 0x7343c, a site's; an X-COM base 8; others 16) on the top level and down
 * to the first floor, 4 more below it; a light source's (MCD 0x3a) and
 * each X-COM unit's the pattern 0x73070 (31 x 31) around it on all levels.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t tc_unipos[TC_UNITS][TC_UNIPOS_SIZE];
uint8_t tc_uniref[TC_UNITS][TC_UNIREF_SIZE];
uint8_t tc_obpos[TC_ITEMS][TC_OBPOS_SIZE];
uint8_t tc_unit_ref[TC_UNITS];
int tc_selected = -1;

static uint8_t *obdata; /* GEODATA/OBDATA.DAT: 54 bytes an item type */
static size_t obdata_size;

typedef struct {
    uint8_t *pck, *tab;
    size_t pck_size, tab_size;
} tc_gfx;

static tc_gfx unit_gfx[18], handob, floorob;
static uint8_t marker[80]; /* 0x74820: the selected unit's arrow */

#define NODES 250
uint8_t tc_nodes[NODES][24];
int tc_node_count;
static int block_count;
#define nodes tc_nodes
#define node_count tc_node_count

static const uint8_t *gfx_frame(const tc_gfx *g, int frame)
{
    if (!g->pck || frame < 0 || (size_t)frame * 2 + 2 > g->tab_size)
        return NULL;
    const unsigned at = tc_le16u(g->tab + frame * 2);
    return at < g->pck_size ? g->pck + at : NULL;
}

/* 0x3fee0 */
static void spr(const tc_gfx *g, int frame, int y, int x, int shade)
{
    tc_sprite32(gfx_frame(g, frame), x, y, shade);
}

static bool load_gfx(tc_gfx *g, const char *name)
{
    char path[40];
    snprintf(path, sizeof(path), "units/%s.pck", name);
    g->pck = tc_load(path, &g->pck_size);
    snprintf(path, sizeof(path), "units/%s.tab", name);
    g->tab = tc_load(path, &g->tab_size);
    if (!g->pck || !g->tab) {
        printf("TACTICAL: cannot open %s\n", path);
        return false;
    }
    return true;
}

/* 0x3fee0's: a unit drawn as a picture of its fall (0x269e0) */
static const uint8_t *fall_ref;
static int fall_frame = -1;

static const char *const names[18] = {
    "xcom_0", "xcom_1", "xcom_2", "tanks", "sectoid", "snakeman", "ethereal", "muton",
    "floater", "celatid", "silacoid", "chrys", "x_reap", "x_rob", "cyber", "civm",
    "civf", "zombie",
};

/*
 * 0x1e3c0: the unit made a chryssalid (a zombie's end) or a zombie (a
 * chryssalid's victim), the aliens' and in the battle again: its figures
 * as the original sets them, its name (0x156b8, 0x156d1), no time units
 */
void tc_chryssalid(int u, bool zombie)
{
    static const uint8_t common[][2] = {
        {0x01, 0}, {0x0a, 3}, {0x0b, 0}, {0x0e, 0}, {0x17, 0}, {0x18, 0}, {0x22, 0},
        {0x23, 0x14}, {0x24, 0}, {0x25, 0}, {0x26, 0x39}, {0x27, 0x12}, {0x29, 0},
        {0x2a, 7}, {0x2b, 0}, {0x2c, 2}, {0x2d, 1}, {0x2e, 0}, {0x30, 3}, {0x33, 0},
        {0x34, 3}, {0x35, 0xff}, {0x36, 0xff}, {0x38, 0x50}, {0x3a, 0x64}, {0x3c, 0},
        {0x3d, 4}, {0x3e, 0}, {0x3f, 0}, {0x40, 0}, {0x41, 0}, {0x42, 0}, {0x43, 0},
        {0x44, 0}, {0x45, 0}, {0x46, 0}, {0x47, 0}, {0x4a, 0xff}, {0x6f, 0}, {0x70, 0},
        {0x71, 0}, {0x0c, 0},
    };
    /* type, health, energy, strength, armour (5), time units, health, energy,
     * reactions, armour (5), height, standing, psi, morale, intelligence, the
     * damage modifier's kind */
    static const uint8_t own[2][19] = {
        {0x0b, 0x60, 0x8c, 0x46, 0x6e, 0x22, 0x6e, 0x60, 0x8c, 0x46, 0x22, 0x15, 0x15, 0x32, 1, 4, 9},
        {0x11, 0x54, 0x8c, 0x28, 0x54, 0x04, 0x28, 0x54, 0x6e, 0x28, 0x04, 0x12, 0x12, 0x50, 0, 3, 0xd},
    };
    tc_unipos[u][9] = 1;
    tc_unipos[u][0xa] |= 2;
    uint8_t *r = tc_uniref[tc_unit_ref[u]];
    for (size_t i = 0; i < sizeof(common) / sizeof(common[0]); ++i)
        r[common[i][0]] = common[i][1];
    r[0x78] &= 0x18;
    const uint8_t *o = own[zombie ? 1 : 0];
    r[0] = o[0], r[0xd] = o[1], r[0xf] = o[2], r[0x10] = o[3], r[0x11] = o[4];
    for (int k = 0; k < 5; ++k)
        r[0x12 + k] = o[5], r[0x1d + k] = o[10];
    r[0x19] = o[6], r[0x1a] = o[7], r[0x1b] = o[8], r[0x1c] = o[9];
    r[0x31] = o[11], r[0x32] = o[12], r[0x39] = o[13], r[0x3b] = o[14], r[0x49] = o[15];
    r[0x37] = o[16];
    tc_org_read((zombie ? 0x156d1L : 0x156b8L) + 0x1b000L, r + 0x56, 25);
    const int type = o[0];
    if (!unit_gfx[type].pck)
        load_gfx(&unit_gfx[type], names[type]);
}

/* MISSDAT/name: as much as there is, the rest as it was */
static size_t read_some(const char *path, void *dst, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("TACTICAL: cannot open %s\n", path);
        return 0;
    }
    const size_t n = fread(dst, 1, len, f);
    fclose(f);
    return n;
}

/* 0x32610's routes: ROUTES/name.RMP for the block at (x, y) */
void tc_routes_load(const char *name, int x, int y, int levels)
{
    char path[40];
    snprintf(path, sizeof(path), "routes/%s.rmp", name);
    size_t size = 0;
    uint8_t *r = tc_load(path, &size);
    if (!r) {
        printf("TACTICAL: cannot open %s\n", path);
        return;
    }
    const int n = (int)(size / 24);
    if (node_count + n < NODES) {
        for (int i = 0; i < n; ++i) {
            uint8_t *d = nodes[node_count + i];
            memcpy(d, r + i * 24, 24);
            d[0] = (uint8_t)(d[0] + x);
            d[1] = (uint8_t)(d[1] + y);
            d[2] = (uint8_t)(d[2] + tc_h - levels);
            d[3] = (uint8_t)block_count;
            for (int k = 0; k < 5; ++k)
                if (d[4 + k * 3] < 0xfb)
                    d[4 + k * 3] = (uint8_t)(d[4 + k * 3] + node_count);
        }
        node_count += n;
        block_count++;
    }
    free(r);
}

void tc_routes_reset(void)
{
    node_count = block_count = 0;
}

/* 0x33130: the units still to be placed, on the route nodes */
static void place_units(void)
{
    uint8_t x_ranks[7], a_ranks[8 * 7];
    if (!tc_org_read(0x72d8dL, x_ranks, sizeof(x_ranks)) ||
        !tc_org_read(0x72d55L, a_ranks, sizeof(a_ranks)))
        return;
    for (int i = 0; i < node_count; ++i)
        nodes[i][0x13] &= ~8;
    for (int u = 0; u < TC_UNITS; ++u) {
        uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[0] != 0xff)
            continue;
        if ((p[0xa] & 4) && (p[0xa] & 0x18))
            continue;
        uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        for (int k = 0; k < 7; ++k) {
            int rank = p[9] == 0 ? x_ranks[k] : a_ranks[(ref[0x2a] & 7) * 7 + k];
            if (ref[0x2b]) {
                rank = 0;
                k = 6;
            }
            uint8_t cand[30];
            int n = 0;
            for (int i = 0; i < node_count && n < 30; ++i) {
                const uint8_t *d = nodes[i];
                if (!d[0x17] || d[0x14] != rank || (d[0x13] & 8))
                    continue;
                if ((d[0x13] & 1) && !(ref[0x78] & 2))
                    continue;
                if ((d[0x13] & 2) && (p[0xa] & 4))
                    continue;
                cand[n++] = (uint8_t)i;
            }
            if (n) {
                const int ni = cand[gs_rand(n - 1)];
                uint8_t *d = nodes[ni];
                d[0x13] += 8;
                p[0] = d[0];
                p[1] = d[1];
                p[2] = d[2];
                if ((p[0xa] & 4) && u + 3 < TC_UNITS) {
                    static const int8_t dx[] = {0, 1, 1}, dy[] = {1, 0, 1};
                    for (int q = 0; q < 3; ++q) {
                        tc_unipos[u + 1 + q][0] = (uint8_t)(d[0] + dx[q]);
                        tc_unipos[u + 1 + q][1] = (uint8_t)(d[1] + dy[q]);
                        tc_unipos[u + 1 + q][2] = d[2];
                    }
                }
                ref[0xa] = (uint8_t)gs_rand(7);
                if (p[9] >= 1) { /* 0x332e9 */
                    if (rank == 0)
                        ref[0x2b] = 1;
                    tc_ai_start(u, ni);
                }
                break;
            }
            if (k == 6) {
                p[0xa] &= ~2;
                if (p[0xa] & 4)
                    for (int q = 1; q < 4 && u + q < TC_UNITS; ++q)
                        tc_unipos[u + q][0xa] &= ~2;
            }
        }
    }
}

/* 0x2ee50: the pattern around (x, y) on all levels, the lesser kept */
static void light_at(uint8_t *a, const uint8_t *pat, int x, int y)
{
    for (int i = x - 15; i < x + 16; ++i) {
        if (i < 0 || i >= tc_w)
            continue;
        for (int j = y - 15; j < y + 16; ++j) {
            if (j < 0 || j >= tc_l)
                continue;
            const uint8_t v = pat[(i - x + 15) * 31 + (j - y + 15)];
            for (int z = 0; z < tc_h; ++z) {
                uint8_t *t = a + (z * tc_w + i) * tc_l + j;
                if (v < *t)
                    *t = v;
            }
        }
    }
}

static uint8_t light_pat[31 * 31];
static uint8_t sky, below;

/* 0x2efe0: the sky's light and the light sources' */
void tc_light_ambient(void)
{
    for (int x = 0; x < tc_w; ++x)
        for (int y = 0; y < tc_l; ++y) {
            uint8_t v = sky;
            tc_light2[x * tc_l + y] = v;
            for (int z = 1; z < tc_h; ++z) {
                if (tc_map[(((z - 1) * tc_w + x) * tc_l + y) * 4])
                    v = below;
                tc_light2[(z * tc_w + x) * tc_l + y] = v;
            }
        }
    for (int z = 0; z < tc_h; ++z)
        for (int x = 0; x < tc_w; ++x)
            for (int y = 0; y < tc_l; ++y) {
                const uint8_t *t = tc_map + (((z * tc_w + x) * tc_l + y) * 4);
                if ((t[0] && t[0] < tc_mcd_count && tc_mcds[t[0]].rec[MCD_LIGHT]) ||
                    (t[3] && t[3] < tc_mcd_count && tc_mcds[t[3]].rec[MCD_LIGHT]))
                    light_at(tc_light2, light_pat, x, y);
            }
    for (int i = 0; i < TC_ITEMS; ++i) /* the electro-flares on the ground */
        if (tc_obpos[i][0] == 0x1b && tc_obpos[i][4] == 0xff)
            light_at(tc_light2, light_pat, (int8_t)tc_obpos[i][1], (int8_t)tc_obpos[i][2]);
}

/* 0x2edd0: X-COM's units' light */
void tc_light_units(void)
{
    memset(tc_light, 0x10, (size_t)tc_wl * tc_h);
    for (int u = 0; u < TC_UNITS; ++u)
        if ((tc_unipos[u][0xa] & 2) && tc_unipos[u][9] == 0)
            light_at(tc_light, light_pat, (int8_t)tc_unipos[u][0], (int8_t)tc_unipos[u][1]);
}

void tc_sky_light(uint8_t b[2])
{
    b[0] = sky;
    b[1] = below;
}

bool tc_units_load(const char *saved)
{
    memset(tc_unipos, 0, sizeof(tc_unipos));
    memset(tc_uniref, 0, sizeof(tc_uniref));
    memset(tc_obpos, 0xff, sizeof(tc_obpos));
    for (int u = 0; u < TC_UNITS; ++u) {
        tc_uniref[u][0] = 0xff;
        tc_uniref[u][0x28] = 0xff;
    }
    if (saved) {
        if (!tc_load_units(saved))
            return false;
    } else {
        read_some("missdat/obposref.dat", tc_obpos, sizeof(tc_obpos));
        read_some("missdat/unipos.dat", tc_unipos, sizeof(tc_unipos));
        read_some("missdat/uniref.dat", tc_uniref, sizeof(tc_uniref));
        for (int u = 0; u < TC_UNITS; ++u)
            tc_uniref[u][0x29] = 0;
    }
    /* a big unit's four places one unit */
    for (int u = 0, r = 0; u < TC_UNITS && r < TC_UNITS; ++r) {
        const int n = (tc_unipos[u][0xa] & 4) ? 4 : 1;
        for (int q = 0; q < n && u < TC_UNITS; ++q)
            tc_unit_ref[u++] = (uint8_t)r;
    }
    obdata = tc_load("geodata/obdata.dat", &obdata_size);
    if (!obdata || !load_gfx(&handob, "handob") || !load_gfx(&floorob, "floorob"))
        return false;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t f = tc_unipos[u][0xa];
        if (!(f & 2) || ((f & 4) && (f & 0x18)))
            continue;
        const int type = (int8_t)tc_uniref[tc_unit_ref[u]][0];
        if (type < 0 || type > 17 || unit_gfx[type].pck)
            continue;
        if (!load_gfx(&unit_gfx[type], names[type]))
            return false;
        if (type == 0x0b && !unit_gfx[0x11].pck && !load_gfx(&unit_gfx[0x11], names[0x11]))
            return false;
        if (type == 0x11 && !unit_gfx[0x0b].pck && !load_gfx(&unit_gfx[0x0b], names[0x0b]))
            return false;
    }
    if (!saved)
        place_units();
    if (!tc_org_read(0x73070L, light_pat, sizeof(light_pat)) ||
        !tc_org_read(0x74820L, marker, sizeof(marker)))
        return false;
    /* the sky's light: 0x320cf */
    const int type = tc_le16(tc_mission + 0x14);
    if (type < 2) {
        int l = tc_le16(tc_mission + 0x4a);
        if (l > 24)
            l = 24;
        if (l < 0)
            l = 0;
        uint8_t t[2];
        if (!tc_org_read(0x7343cL + l * 2, t, 2))
            return false;
        sky = t[0];
        below = (uint8_t)(t[0] + 4);
    } else {
        sky = below = type == 2 ? 8 : 16;
    }
    if (saved) /* the light as it was saved; the next unit chosen (0x29130) */
        return true;
    tc_light_ambient();
    tc_light_units();
    /* the first X-COM unit chosen, the view on it (0x28180) */
    for (int u = 0; u < TC_UNITS; ++u)
        if ((tc_unipos[u][0xa] & 2) && tc_unipos[u][9] == 0 && tc_unipos[u][0] != 0xff) {
            tc_select(u);
            tc_state = 1;
            tc_view_on((int8_t)tc_unipos[u][0], (int8_t)tc_unipos[u][1], (int8_t)tc_unipos[u][2]);
            break;
        }
    return true;
}

/* ---- the window's units and items (0x3eaa0): by (x, y, z) in view ---- */

#define WIN 29
static uint8_t win_unit[WIN * WIN * 4], win_item[WIN * WIN * 4];
static int win_x0, win_y0;

void tc_window_build(int x0, int y0)
{
    win_x0 = x0;
    win_y0 = y0;
    memset(win_unit, 0xff, sizeof(win_unit));
    memset(win_item, 0xff, sizeof(win_item));
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || !(p[0xa] & 1)) /* in the battle and seen */
            continue;
        const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
        if (z < tc_view_top() || z >= 4)
            continue;
        const uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        if ((ref[0x78] & 1) || ref[0xd] < ref[0xe])
            continue;
        if (x < x0 || y < y0 || x >= x0 + WIN || y >= y0 + WIN)
            continue;
        win_unit[(x - x0) * WIN + (y - y0) + z * WIN * WIN] = (uint8_t)u;
    }
    const int ntypes = (int)(obdata_size / 54);
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != 0xff || tc_le16(o + 6) != -1 || o[0] >= ntypes ||
            !(o[0xc] & 1)) /* seen by X-COM (0x723ec 0) */
            continue;
        const int x = (int8_t)o[1], y = (int8_t)o[2], z = (int8_t)o[3];
        if (z < tc_view_top() || z >= 4 || x < x0 || y < y0 || x >= x0 + WIN || y >= y0 + WIN)
            continue;
        uint8_t *w = &win_item[(x - x0) * WIN + (y - y0) + z * WIN * WIN];
        if (*w == 0xff || obdata[o[0] * 54 + 0x17] > obdata[tc_obpos[*w][0] * 54 + 0x17])
            *w = (uint8_t)i;
    }
}

/* ---- the unit drawers (0x45fc0) ---- */

static int8_t t_aim_y[8], t_aim_x[8], t_walk[8], t_float[8], t_snake_y[9], t_snake_x[9];
static int8_t t_tank_y[8], t_tank_x[8];

static bool tables_load(void)
{
    static bool done;
    if (done)
        return true;
    uint8_t b[144];
    if (!tc_org_read(0x74c14L, b, sizeof(b)))
        return false;
    for (int i = 0; i < 8; ++i) {
        t_aim_y[i] = (int8_t)b[i * 2];
        t_aim_x[i] = (int8_t)b[16 + i * 2];
        t_walk[i] = (int8_t)b[32 + i * 2];
        t_float[i] = (int8_t)b[50 + i * 2];
        t_tank_y[i] = (int8_t)b[104 + i * 2];
        t_tank_x[i] = (int8_t)b[120 + i * 2];
    }
    for (int i = 0; i < 9; ++i) {
        t_snake_y[i] = (int8_t)b[68 + i * 2];
        t_snake_x[i] = (int8_t)b[86 + i * 2];
    }
    done = true;
    return true;
}

/* the item in the unit's hand: 0x36, else 0x35; with both 0x36 when flag
 * 0x20 is set, else 0x35: its type (OBDATA's), 0xff none */
static int hand_item(const uint8_t *ref)
{
    const uint8_t a = ref[0x36], b = ref[0x35];
    if (a != 0xff && b != 0xff)
        return (ref[0x78] & 0x20) ? a : b;
    return a != 0xff ? a : b;
}

static const uint8_t *item_type(int t)
{
    return t != 0xff && (size_t)(t + 1) * 54 <= obdata_size ? obdata + t * 54 : NULL;
}

void tc_floorob(int frame, int y, int x, int shade)
{
    spr(&floorob, frame, y, x, shade);
}

const uint8_t *tc_obdata(int type)
{
    return item_type(type);
}

static int f_of(int frame) { return frame & 0xff; }

/* 0x46190: X-COM's soldiers, sectoids (a, b 5, 5), mutons (0, -2) */
static void draw_humanoid(uint8_t *ref, int y, int x, int phase, int shade, int a, int b)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7;
    int f34 = dir, f10 = dir + 8, fc = dir + 16, f8 = dir + 32, f4 = 0;
    if (ref[0] == 2 && (ref[0x78] & 2))
        f8 += 0xeb;
    if (ref[0] < 2 && ref[0x73])
        f8 = 0x10b + dir;
    int y14 = y, y3c = y, y18 = y, y30 = y, y38, x20 = x;
    if (ref[0x78] & 4) {
        fc = 0x113 + dir;
    } else if (phase) {
        fc = 0x37 + dir * 24 + phase;
        f34 = 0x27 + dir * 24 + phase;
        f10 = 0x2f + dir * 24 + phase;
        if (b == -2)
            y3c += t_walk[phase & 7];
        else if (phase == 1 || phase == 5)
            y3c++;
        else if (phase == 3 || phase == 7)
            y3c--;
    } else if (ref[0x78] & 0x40) {
        fc = 0x18 + dir;
        y3c += 4;
        y18 += 4;
        y30 += 4;
    }
    y38 = y3c;
    const int item = hand_item(ref);
    const uint8_t *o = item_type(item);
    if (o) {
        const int ya = y38 + a;
        if (o[0x32]) {
            y18 = y30 = y3c;
            if (ref[0x6f]) {
                f34 = 0xf0 + dir;
                f10 = 0x100 + dir;
                f4 = o[0x1d] * 8 + ((dir + 2) & 7);
                y38 += t_aim_y[dir] + b;
                x20 += t_aim_x[dir];
            } else {
                f34 = 0xf0 + dir;
                f10 = 0xf8 + dir;
                f4 = o[0x1d] * 8 + dir;
                y38 = ya;
            }
        } else {
            y30 = y3c;
            f10 = 0xe8 + dir;
            f4 = o[0x1d] * 8 + dir;
            y38 = ya;
        }
    }
    if (!(ref[0x78] & 1) && ref[0x2f]) {
        const int fl = (int8_t)ref[0x2f];
        y14 += fl;
        y3c += fl;
        y38 += fl;
        y18 += fl;
        y30 += fl;
    }
    /* the parts in the order of the facing */
    enum { A34, LEG, ITEM, TORSO, A10 };
    static const uint8_t order[8][5] = {
        {A34, LEG, ITEM, TORSO, A10}, {A34, LEG, TORSO, ITEM, A10},
        {A34, LEG, TORSO, ITEM, A10}, {LEG, TORSO, A34, A10, ITEM},
        {A10, LEG, TORSO, A34, ITEM}, {A10, LEG, ITEM, TORSO, A34},
        {A10, LEG, ITEM, TORSO, A34}, {ITEM, A34, A10, LEG, TORSO},
    };
    for (int k = 0; k < 5; ++k)
        switch (order[dir][k]) {
        case A34: spr(g, f34, y18, x, shade); break;
        case LEG: spr(g, fc, y14, x, shade); break;
        case TORSO: spr(g, f8, y3c, x, shade); break;
        case A10: spr(g, f10, y30, x, shade); break;
        default:
            if (o)
                spr(&handob, f_of(f4), y38, x20, shade);
            break;
        }
}

/* 0x46ab0: floaters */
static void draw_floater(uint8_t *ref, int y, int x, int phase, int shade)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7;
    int f18 = dir, f24 = dir + 8, f3c, f40 = 0, y20 = y, x34;
    if (phase) {
        f3c = dir * 5 + ref[0x29] + 0x18;
        ref[0x29] = (uint8_t)(ref[0x29] + 1 >= 5 ? 0 : ref[0x29] + 1);
        y20 -= t_float[phase & 7];
    } else {
        f3c = dir + 16;
        ref[0x29] = 0;
    }
    int y1c = y20;
    x34 = x;
    const uint8_t *o = item_type(hand_item(ref));
    if (o) {
        if (o[0x32]) {
            if (ref[0x6f]) {
                f40 = o[0x1d] * 8 + ((dir + 2) & 7);
                f18 = 0x53 + dir;
                y1c += t_aim_y[dir];
                x34 += t_aim_x[dir];
            } else {
                f24 = 0x43 + dir;
                f18 = 0x4b + dir;
                f40 = o[0x1d] * 8 + dir;
            }
        } else {
            f18 = 0x5b + dir;
            f40 = o[0x1d] * 8 + dir;
        }
    }
    if (!(ref[0x78] & 1) && ref[0x2f]) {
        y1c += (int8_t)ref[0x2f];
        y20 += (int8_t)ref[0x2f];
    }
    enum { ITEM, F24, F3C, F18 };
    static const uint8_t order[8][4] = {
        {ITEM, F24, F3C, F18}, {F24, F3C, ITEM, F18}, {F24, F3C, ITEM, F18},
        {F3C, F24, ITEM, F18}, {F18, F3C, ITEM, F24}, {F18, ITEM, F3C, F24},
        {F18, ITEM, F3C, F24}, {ITEM, F24, F18, F3C},
    };
    for (int k = 0; k < 4; ++k)
        switch (order[dir][k]) {
        case F24: spr(g, f24, y20, x, shade); break;
        case F3C: spr(g, f3c, y20, x, shade); break;
        case F18: spr(g, f18, y20, x, shade); break;
        default:
            if (o)
                spr(&handob, f_of(f40), y1c, x34, shade);
            break;
        }
}

/* 0x471a0: snakemen */
static void draw_snakeman(uint8_t *ref, int y, int x, int phase, int shade)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7;
    int f10 = dir, f20 = dir + 8, f1c = dir + 16, f3c = dir + 24, f40 = 0;
    int y18 = y, y30 = y, x28 = x;
    if (phase) {
        const int p = phase < 9 ? phase : 8;
        f1c = dir * 8 + 0x1f + phase;
        y18 += t_snake_y[p];
        if (dir < 3)
            x28 += t_snake_x[p];
        if (dir > 4 && dir < 7)
            x28 -= t_snake_x[p];
    }
    int y38 = y18, x34 = x28;
    const uint8_t *o = item_type(hand_item(ref));
    if (o) {
        if (o[0x32]) {
            if (ref[0x6f]) {
                f40 = o[0x1d] * 8 + ((dir + 2) & 7);
                f20 = 0x73 + dir;
                y38 += t_aim_y[dir];
                x34 += t_aim_x[dir];
            } else {
                f10 = 0x63 + dir;
                f20 = 0x6b + dir;
                f40 = o[0x1d] * 8 + dir;
            }
        } else {
            f20 = 0x7b + dir;
            f40 = o[0x1d] * 8 + dir;
        }
    }
    if (!(ref[0x78] & 1) && ref[0x2f]) {
        const int fl = (int8_t)ref[0x2f];
        y30 += fl;
        y18 += fl;
        y38 += fl;
    }
    enum { F10, F1C, ITEM, F3C, F20 };
    static const uint8_t order[8][5] = {
        {F10, F1C, ITEM, F3C, F20}, {F10, F1C, F3C, ITEM, F20}, {F10, F1C, F3C, ITEM, F20},
        {F1C, F3C, F10, ITEM, F20}, {F20, F1C, F3C, F10, ITEM}, {F20, F1C, ITEM, F3C, F10},
        {F20, F1C, ITEM, F3C, F10}, {ITEM, F1C, F3C, F10, F20},
    };
    for (int k = 0; k < 5; ++k)
        switch (order[dir][k]) {
        case F10: spr(g, f10, y18, x, shade); break;
        case F1C: spr(g, f1c, y30, x, shade); break;
        case F3C: spr(g, f3c, y18, x, shade); break;
        case F20: spr(g, f20, y18, x, shade); break;
        default:
            if (o)
                spr(&handob, f_of(f40), y38, x34, shade);
            break;
        }
}

/* 0x47b30: ethereals */
static void draw_ethereal(uint8_t *ref, int y, int x, int phase, int shade)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7;
    int yi = y, xi = x, fi = 0;
    const uint8_t *o = item_type(hand_item(ref));
    if (o) {
        if (o[0x32] && ref[0x6f]) {
            fi = o[0x1d] * 8 + ((dir + 2) & 7);
            yi += t_aim_y[dir];
            xi += t_aim_x[dir];
        } else {
            fi = o[0x1d] * 8 + dir;
        }
    }
    const bool before = dir >= 6 || dir == 0;
    if (o && before)
        spr(&handob, f_of(fi), yi, xi, shade);
    spr(g, phase ? dir * 8 + 7 + phase : dir, y, x, shade);
    if (o && !before)
        spr(&handob, f_of(fi), yi, xi, shade);
}

/* 0x47d30: chryssalids */
static void draw_chryssalid(uint8_t *ref, int y, int x, int phase, int shade)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7;
    int f20 = dir, f10 = dir + 8, f1c = dir + 16, f18 = dir + 24, y24 = y;
    if (phase) {
        f1c = dir * 24 + 0x2f + phase;
        f20 = dir * 24 + 0x1f + phase;
        f10 = dir * 24 + 0x27 + phase;
        if (phase == 1 || phase == 5)
            y24++;
        if (phase == 3 || phase == 7)
            y24--;
    }
    if (!(ref[0x78] & 1) && ref[0x2f]) {
        y24 += (int8_t)ref[0x2f];
        y += (int8_t)ref[0x2f];
    }
    enum { F20, F1C, F18, F10 };
    static const uint8_t order[8][4] = {
        {F20, F1C, F18, F10}, {F20, F1C, F18, F10}, {F20, F1C, F18, F10},
        {F1C, F18, F20, F10}, {F10, F1C, F18, F20}, {F10, F1C, F18, F20},
        {F10, F1C, F18, F20}, {F20, F10, F1C, F18},
    };
    for (int k = 0; k < 4; ++k)
        switch (order[dir][k]) {
        case F20: spr(g, f20, y, x, shade); break;
        case F1C: spr(g, f1c, y, x, shade); break;
        case F18: spr(g, f18, y24, x, shade); break;
        default: spr(g, f10, y, x, shade); break;
        }
}

/* 0x47930: tanks (part: which of the four tiles) */
static void draw_tank(uint8_t *ref, int y, int x, int shade, int part)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7, kind = ref[0x2a];
    if (!(ref[0x78] & 1) && ref[0x2f])
        y += (int8_t)ref[0x2f];
    spr(g, part * 8 + dir + kind * 32, y, x, shade);
    if (kind == 1) {
        if (part) {
            spr(g, 0x60 + part * 8 + ref[0x29], y, x, shade);
            if (part == 3)
                ref[0x29] = (uint8_t)(ref[0x29] + 1 > 7 ? 0 : ref[0x29] + 1);
        }
        y += t_tank_y[dir];
        x += t_tank_x[dir];
    } else {
        y -= 4;
    }
    if (part == 3)
        spr(g, 0x40 + ref[0x2e] * 8 + ((ref[0x18] + dir) & 7), y, x, shade);
}

/* 0x48090: cyberdiscs */
static void draw_cyberdisc(uint8_t *ref, int y, int x, int part)
{
    const tc_gfx *g = &unit_gfx[ref[0]];
    const int dir = ref[0xa] & 7;
    if (!(ref[0x78] & 1) && ref[0x2f])
        y += (int8_t)ref[0x2f];
    int a = ref[0x29];
    if (part == 3) {
        a = a + 1 >= 8 ? 0 : a + 1;
        ref[0x29] = (uint8_t)a;
    }
    spr(g, part * 8 + dir, y, x, 0);
    if (part) {
        static const uint8_t extra[4] = {0, 0x28, 0x20, 0x30};
        spr(g, a + extra[part], y, x, 0);
    }
}

/* 0x45fc0 */
void tc_unit_draw(uint8_t *ref, int y, int x, int phase, int shade, int part)
{
    if (!tables_load() || ref[0] > 17 || !unit_gfx[ref[0]].pck)
        return;
    if (ref == fall_ref && fall_frame >= 0) {
        spr(&unit_gfx[ref[0]], fall_frame, y + (int8_t)ref[0x2f], x, shade);
        return;
    }
    const int dir = ref[0xa] & 7;
    switch (ref[0]) {
    case 0: case 1: case 2: draw_humanoid(ref, y, x, phase, shade, 0, 0); break;
    case 3: draw_tank(ref, y, x, shade, part); break;
    case 4: draw_humanoid(ref, y, x, phase, shade, 5, 5); break;
    case 5: draw_snakeman(ref, y, x, phase, shade); break;
    case 6: draw_ethereal(ref, y, x, phase, shade); break;
    case 7: draw_humanoid(ref, y, x, phase, shade, 0, -2); break;
    case 8: draw_floater(ref, y, x, phase, shade); break;
    case 9: case 10: { /* celatids, silacoids (unshaded) */
        if (!(ref[0x78] & 1) && ref[0x2f])
            y += (int8_t)ref[0x2f];
        ref[0x29] = (uint8_t)(ref[0x29] + 1 > 5 ? 0 : ref[0x29] + 1);
        spr(&unit_gfx[ref[0]], ref[0x29], y, x, ref[0] == 9 ? shade : 0);
        break;
    }
    case 11: draw_chryssalid(ref, y, x, phase, shade); break;
    case 12: case 13: /* reapers, sectopods */
        spr(&unit_gfx[ref[0]], phase ? dir * 16 + 0x20 + part * 4 + phase - 1 : part * 8 + dir,
            y, x, shade);
        break;
    case 14: draw_cyberdisc(ref, y, x, part); break;
    default: { /* civilians, zombies */
        if (!(ref[0x78] & 1) && ref[0x2f])
            y += (int8_t)ref[0x2f];
        spr(&unit_gfx[ref[0]], phase ? phase + dir * 8 + 7 : dir, y, x, shade);
        break;
    }
    }
}

void tc_unit_fall_frame(const uint8_t *ref, int frame)
{
    fall_ref = ref;
    fall_frame = frame;
}

bool tc_window_unit(int x, int y, int z)
{
    if (x < win_x0 || y < win_y0 || x >= win_x0 + WIN || y >= win_y0 + WIN || z < 0 || z >= 4)
        return false;
    return win_unit[(x - win_x0) * WIN + (y - win_y0) + z * WIN * WIN] != 0xff;
}

/* 0x3f590 after a tile's parts: its item, its unit, the chosen one's arrow */
void tc_tile_contents(int sy, int sx, int x, int y, int z, int shade)
{
    const int i = (x - win_x0) * WIN + (y - win_y0) + z * WIN * WIN;
    if (x < win_x0 || y < win_y0 || x >= win_x0 + WIN || y >= win_y0 + WIN || z >= 4)
        return;
    if (win_item[i] != 0xff) {
        const uint8_t *o = tc_obpos[win_item[i]];
        spr(&floorob, obdata[o[0] * 54 + 0x15], sy + (int8_t)o[0xb], sx, shade);
    }
    if (win_unit[i] != 0xff) {
        const int u = win_unit[i];
        const uint8_t f = tc_unipos[u][0xa];
        uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        tc_unit_draw(ref, sy, sx, 0, shade, (f & 4) ? (f >> 3) & 3 : 0);
        if (u == tc_selected && tc_state) { /* 0x3ff10, blinking */
            static uint8_t blink;
            blink ^= 1;
            int my = sy + 0x20 - blink - 0xd + (int8_t)ref[0x2f];
            my -= (ref[0x78] & 0x40) ? ref[0x33] + ref[0x32] + 6 : ref[0x33] + ref[0x31];
            tc_sprite(marker, sx + 11, my, 10);
        }
    }
}
