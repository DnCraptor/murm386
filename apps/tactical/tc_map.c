/*
 * Native TACTICAL: the battle's map, built as the original's 0x31360 builds
 * a new battle's (the saved battle's MAP.DAT is a later step).
 *
 * MISSDAT/GEODATA.DAT (written by GEOSCAPE): the blocks across and down,
 * the levels, the craft's and the UFO's types, the terrain, the 6x6
 * blocks' numbers (0x0c), their flags (0x30), the crafts and UFOs placed
 * (0x54: their count, then their type, x and y in tiles). MISSION.DAT's
 * type (0x14): 0 a UFO's site, 1 a terror site, 2 an X-COM base's defence,
 * 3 an alien base, 4 and 5 Cydonia's two stages.
 *
 * The terrain sets (0x322f0): TERRAIN/name.TAB, .PCK and .MCD, the MCD's
 * dead and altered numbers moved past the sets before (the dead one only
 * when not 0); "blanks" first, then the terrain's (the table 0x72826, 56
 * bytes each: its name, the sets' count at 0x0a, their names from 0x0b, 9
 * bytes each), the craft's and the UFO's (0x72a56, 59 bytes each: the
 * flag at 3 (0 craft, 1 UFO), the sets' count at 4, their names from 5,
 * the MAP's name at 0x32). A block (0x32610): MAPS/name.MAP, its size
 * across, down and its levels, placed on the lowest levels; a part above 1
 * written (plus the set's first MCD less 2 for a craft's or UFO's),
 * a block whose floor is above 1 clearing the objects where it has none;
 * its routes (tc_units.c) for a craft's, a UFO's and a terrain's block
 * where nothing landed (GEODATA.DAT 0x30).
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

tc_mcd tc_mcds[TC_MCDS];
int tc_mcd_count;
tc_set tc_sets[24];
int tc_set_count;

int tc_w, tc_l, tc_h, tc_wl;
uint8_t *tc_map, *tc_seen, *tc_light, *tc_light2;
uint8_t tc_geodata[0x5c], tc_mission[0xaa];

enum {
    G_W = 0x00, G_L = 0x02, G_H = 0x04, G_CRAFT = 0x06, G_UFO = 0x08,
    G_TERRAIN = 0x0a, G_BLOCK = 0x0c, G_FLAG = 0x30, G_PLACED = 0x54,
    M_TYPE = 0x14,
};

#define TERRAINS_AT 0x72826L /* 10 x 56 */
#define TERRAIN_SIZE 0x38
#define CRAFTS_AT 0x72a56L /* 13 x 59 */
#define CRAFT_SIZE 0x3b

static void fail(const char *what, const char *name)
{
    printf("TACTICAL: %s %s\n", what, name);
}

/* 0x322f0: a terrain set and its MCDs */
static bool load_set(const char *name)
{
    char path[40];
    if (tc_set_count >= (int)(sizeof(tc_sets) / sizeof(tc_sets[0])))
        return false;
    tc_set *s = &tc_sets[tc_set_count];
    memset(s, 0, sizeof(*s));
    snprintf(s->name, sizeof(s->name), "%s", name);
    snprintf(path, sizeof(path), "terrain/%s.tab", name);
    s->tab = tc_load(path, &s->tab_size);
    if (!s->tab) {
        fail("cannot open", path);
        return false;
    }
    s->frames = (int)(s->tab_size / 2);
    snprintf(path, sizeof(path), "terrain/%s.pck", name);
    s->pck = tc_load(path, &s->pck_size);
    if (!s->pck) {
        fail("cannot open", path);
        return false;
    }
    snprintf(path, sizeof(path), "terrain/%s.mcd", name);
    size_t size = 0;
    uint8_t *mcd = tc_load(path, &size);
    if (!mcd) {
        fail("cannot open", path);
        return false;
    }
    const int n = (int)(size / TC_MCD_SIZE), first = tc_mcd_count;
    if (first + n > TC_MCDS) {
        free(mcd);
        fail("too many mapcodes loaded!", name);
        return false;
    }
    for (int i = 0; i < n; ++i) {
        tc_mcd *m = &tc_mcds[first + i];
        memcpy(m->rec, mcd + i * TC_MCD_SIZE, TC_MCD_SIZE);
        m->set = (uint8_t)tc_set_count;
        if (m->rec[MCD_DIE])
            m->rec[MCD_DIE] = (uint8_t)(m->rec[MCD_DIE] + first);
        m->rec[MCD_ALT] = (uint8_t)(m->rec[MCD_ALT] + first);
    }
    free(mcd);
    tc_mcd_count += n;
    tc_set_count++;
    return true;
}

const uint8_t *tc_mcd_sprite(int mcd, int frame)
{
    if (mcd <= 0 || mcd >= tc_mcd_count)
        return NULL;
    const tc_mcd *m = &tc_mcds[mcd];
    const tc_set *s = &tc_sets[m->set];
    const int f = m->rec[MCD_FRAMES + (frame & 7)];
    if (f >= s->frames)
        return NULL;
    const unsigned at = tc_le16u(s->tab + f * 2);
    return at < s->pck_size ? s->pck + at : NULL;
}

/* 0x32610: MAPS/name.MAP at (x, y) on the lowest levels */
static bool load_block(const char *name, int x, int y, int base, bool routes)
{
    char path[40];
    snprintf(path, sizeof(path), "maps/%s.map", name);
    size_t size = 0;
    uint8_t *b = tc_load(path, &size);
    if (!b) {
        fail("cannot open", path);
        return false;
    }
    if (size < 3) {
        free(b);
        return false;
    }
    const int rows = b[0], cols = b[1], levels = b[2];
    if (x + rows > tc_w) {
        free(b);
        fail("couldn't fit X axis", path);
        return false;
    }
    if (y + cols > tc_l) {
        free(b);
        fail("couldn't fit Y axis", path);
        return false;
    }
    if (tc_h - levels < 0) {
        free(b);
        fail("couldn't fit Z axis", path);
        return false;
    }
    if (size < 3 + (size_t)rows * cols * levels * 4) {
        free(b);
        fail("couldnt read", path);
        return false;
    }
    const uint8_t *p = b + 3;
    const int z0 = tc_h - levels;
    for (int z = 0; z < levels; ++z)
        for (int i = 0; i < rows; ++i) {
            uint8_t *d = tc_map + (((z0 + z) * tc_w + x + i) * tc_l + y) * 4;
            for (int j = 0; j < cols; ++j, d += 4, p += 4) {
                if (p[0] > 1) {
                    for (int k = 0; k < 4; ++k) {
                        if (p[k] > 1)
                            d[k] = (uint8_t)(p[k] + base);
                        else if (k == 3)
                            d[k] = 0;
                    }
                } else {
                    for (int k = 0; k < 4; ++k)
                        if (p[k] > 1)
                            d[k] = (uint8_t)(p[k] + base);
                }
            }
        }
    free(b);
    if (routes)
        tc_routes_load(name, x, y, levels);
    return true;
}

/* bytes written at a tile's part, the original's offsets from a place */
static void put(int at, int offset, uint8_t v)
{
    const long i = (long)at * 4 + offset;
    if (i >= 0 && i < (long)tc_wl * tc_h * 4)
        tc_map[i] = v;
}

/* an X-COM base's corridors between its modules (0x317f7) */
static void xbase_corridors(void)
{
    const uint8_t *g = tc_geodata + G_BLOCK;
    for (int si = 0; si < 5; ++si)
        for (int dx = 0; dx < 5; ++dx) {
            const int b = g[si * 6 + dx];
            if (b < 0x14 && b != 0x10 && b != 0x11 && g[(si + 1) * 6 + dx] < 0x14) {
                const int at = dx * 10 + si * 600 + 0x21f + tc_wl;
                static const int16_t o[] = {0, 1, 2, 3, 4, 6, 7, 8, 10, 11, 13, 242, 246, 250};
                static const uint8_t v[] = {9, 0x0f, 0, 0, 9, 0, 0, 9, 0, 0, 0x0f, 0, 0, 0};
                for (unsigned k = 0; k < sizeof(o) / sizeof(o[0]); ++k)
                    put(at, o[k], v[k]);
            }
            if (b < 0x14 && b != 0x10 && b != 0x12 && g[si * 6 + dx + 1] < 0x14) {
                const int at = dx * 10 + si * 600 + 0xbd + tc_wl;
                static const int16_t o[] = {0, 1, 2, 3, 5, 240, 241, 243, 245,
                                            480, 481, 483, 485, 722};
                static const uint8_t v[] = {9, 0, 0x10, 0, 0, 9, 0, 0, 0, 9, 0, 0, 0, 0x10};
                for (unsigned k = 0; k < sizeof(o) / sizeof(o[0]); ++k)
                    put(at, o[k], v[k]);
            }
        }
}

/* an alien base's (and Cydonia's) corridors (0x31970) */
static void alien_corridors(void)
{
    const int n = tc_le16(tc_geodata + G_W);
    const uint8_t *g = tc_geodata + G_BLOCK;
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b) {
            const int row = a * n * 100;
            if (a < n - 1) {
                const int c = g[(a + 1) * n + b];
                if (c != 0xfe && c != 0xfd) {
                    const int at = row + n * 90 + b * 10 + 3 + tc_wl;
                    static const int16_t o[] = {0, 1, 2, 3, 4, 6, 7, 8, 10, 11, 13};
                    static const uint8_t v[] = {0x41, 0x57, 0, 0, 0x41, 0, 0, 0x41, 0, 0, 0x57};
                    for (unsigned k = 0; k < sizeof(o) / sizeof(o[0]); ++k)
                        put(at, o[k], v[k]);
                    const int q = 2 + n * 40;
                    const long w = (long)at * 4 + q - 1;
                    if (w >= 0 && w < (long)tc_wl * tc_h * 4 && !tc_map[w])
                        tc_map[w] = 0x58;
                    put(at, q, 0);
                    put(at, q + 4, 0);
                    put(at, q + 8, 0);
                }
            }
            if (b < n - 1) {
                const int c = g[a * n + b + 1];
                if (c != 0xff && c != 0xfd) {
                    const int at = b * 10 + row + n * 30 + 9 + tc_wl;
                    const int r = n * 40;
                    const int o[] = {0, 1, 2, 3, 5, r, r + 1, r + 3, r + 5,
                                     2 * r, 2 * r + 1, 2 * r + 3, 2 * r + 5, 3 * r + 2};
                    static const uint8_t v[] = {0x41, 0, 0x56, 0, 0x58, 0x41, 0, 0, 0,
                                                0x41, 0, 0, 0, 0x56};
                    for (unsigned k = 0; k < sizeof(o) / sizeof(o[0]); ++k)
                        put(at, o[k], v[k]);
                }
            }
        }
}

static bool read_mission_file(const char *path, void *dst, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fail("cannot open", path);
        return false;
    }
    const bool ok = fread(dst, 1, len, f) == len;
    fclose(f);
    if (!ok)
        fail("couldnt read", path);
    return ok;
}

bool tc_map_build(const char *saved)
{
    char gpath[32], mpath[32];
    snprintf(gpath, sizeof(gpath), "%s/geodata.dat", saved ? saved : "missdat");
    snprintf(mpath, sizeof(mpath), "%s/%s", saved ? saved : "missdat", saved ? "misdata.dat" : "mission.dat");
    if (!read_mission_file(gpath, tc_geodata, sizeof(tc_geodata)) ||
        !read_mission_file(mpath, tc_mission, sizeof(tc_mission)))
        return false;
    const int terrain = tc_le16(tc_geodata + G_TERRAIN);
    uint8_t t[TERRAIN_SIZE];
    if (terrain < 0 || terrain > 9 || !tc_org_read(TERRAINS_AT + terrain * TERRAIN_SIZE, t, sizeof(t))) {
        puts("TACTICAL: no UFO2EXE\\TACTICAL.ORG (the original TACTICAL.EXE)");
        return false;
    }
    tc_w = tc_le16(tc_geodata + G_W) * 10;
    tc_l = tc_le16(tc_geodata + G_L) * 10;
    tc_h = tc_le16(tc_geodata + G_H);
    tc_wl = tc_w * tc_l;
    if (tc_w <= 0 || tc_l <= 0 || tc_h <= 0 || tc_w > 60 || tc_l > 60 || tc_h > 4)
        return false;
    const size_t tiles = (size_t)tc_wl * tc_h;
    tc_map = calloc(tiles, 4);
    tc_seen = calloc(tiles, 1);
    tc_light = calloc(tiles + 4, 1);
    tc_light2 = calloc(tiles + 4, 1);
    if (!tc_map || !tc_seen || !tc_light || !tc_light2) {
        puts("TACTICAL: couldnt allocate memory for map");
        return false;
    }
    tc_mcd_count = tc_set_count = 0;
    tc_routes_reset();
    if (!load_set("blanks"))
        return false;
    for (int i = 0; i < t[0x0a] && i < 5; ++i) {
        char name[10];
        memcpy(name, t + 0x0b + i * 9, 9);
        name[9] = 0;
        if (!load_set(name))
            return false;
    }
    const int type = tc_le16(tc_mission + M_TYPE);
    const int craft = tc_le16(tc_geodata + G_CRAFT), ufo = tc_le16(tc_geodata + G_UFO);
    int craft_base = 0, ufo_base = 0;
    uint8_t c[CRAFT_SIZE], u[CRAFT_SIZE];
    memset(c, 0, sizeof(c));
    memset(u, 0, sizeof(u));
    if (type < 2 || type == 4) {
        craft_base = tc_mcd_count - 2;
        if (craft < 0 || craft > 12 || !tc_org_read(CRAFTS_AT + craft * CRAFT_SIZE, c, sizeof(c)))
            return false;
        for (int i = 0; i < c[4] && i < 5; ++i) {
            char name[10];
            memcpy(name, c + 5 + i * 9, 9);
            name[9] = 0;
            if (!load_set(name))
                return false;
        }
    }
    if (type == 0 || type >= 4) {
        ufo_base = tc_mcd_count - 2;
        if (ufo < 0 || ufo > 12 || !tc_org_read(CRAFTS_AT + ufo * CRAFT_SIZE, u, sizeof(u)))
            return false;
        for (int i = 0; i < u[4] && i < 5; ++i) {
            char name[10];
            memcpy(name, u + 5 + i * 9, 9);
            name[9] = 0;
            if (!load_set(name))
                return false;
        }
    }
    if (saved) /* 0x2d610: the sets only, the map as it was saved */
        return tc_load_map(saved);
    /* the terrain's blocks: its name and the block's two digits */
    const int bw = tc_le16(tc_geodata + G_W), bl = tc_le16(tc_geodata + G_L);
    char tname[10];
    memcpy(tname, t, 9);
    tname[9] = 0;
    for (int bx = 0; bx < bw; ++bx)
        for (int by = 0; by < bl; ++by) {
            const int code = tc_geodata[G_BLOCK + bx * bl + by];
            if (code >= 100)
                continue;
            char name[16];
            snprintf(name, sizeof(name), "%s%c%c", tname, '0' + code / 10, '0' + code % 10);
            if (!load_block(name, bx * 10, by * 10, 0, tc_geodata[G_FLAG + bx * bl + by] != 0))
                return false;
        }
    if (type == 2)
        xbase_corridors();
    if (type == 3 || type == 5)
        alien_corridors();
    if (type < 2 || type == 4) {
        for (int i = 0; i < tc_geodata[G_PLACED] && i < 2; ++i) {
            const uint8_t *e = tc_geodata + G_PLACED + 1 + i * 3;
            uint8_t k[CRAFT_SIZE];
            if (!tc_org_read(CRAFTS_AT + e[0] * CRAFT_SIZE, k, sizeof(k)))
                return false;
            const uint8_t *which = k[3] ? u : c;
            char name[10];
            memcpy(name, which + 0x32, 9);
            name[9] = 0;
            if (!load_block(name, e[1], e[2], (k[3] ? ufo_base : craft_base) & 0xff, true))
                return false;
        }
    }
    /* what is seen at the start (0x3214d): an X-COM base all, else the
     * craft's blocks (its size from the table, where it was placed first) */
    memset(tc_seen, type == 2 ? 7 : 0, tiles);
    if ((type < 2 || type == 4) && tc_geodata[G_PLACED]) {
        const int x0 = tc_geodata[G_PLACED + 2], y0 = tc_geodata[G_PLACED + 3];
        for (int z = tc_h - c[2]; z < tc_h; ++z)
            for (int x = x0; x < x0 + c[0] * 10 && x < tc_w; ++x)
                for (int y = y0; y < y0 + c[1] * 10 && y < tc_l; ++y)
                    if (z >= 0)
                        tc_seen[(z * tc_w + x) * tc_l + y] = 7;
    }
    return true;
}
