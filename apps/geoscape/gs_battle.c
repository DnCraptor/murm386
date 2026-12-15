/*
 * A battle at a crash or landing site, set up for TACTICAL as the original
 * GEOSCAPE.EXE sets it up (its 0x34420 and what it calls): the map's blocks
 * (MISSDAT/GEODATA.DAT: the terrain under the site, the UFO's and the
 * craft's blocks, the rest by the terrain's own rules), the craft's soldiers,
 * tanks and equipment and the UFO's crew with their weapons (UNIREF.DAT,
 * UNIPOS.DAT, OBPOSREF.DAT), the light at the site and the alien items
 * researched (MISSION.DAT). The tables are the original's, read from
 * UFOEXE/GEOSCAPE.ORG; OBDATA.DAT is the game's.
 *
 * Not as in the original: the random numbers (the original mixes the
 * pointer's place into them); the bytes the original leaves as they were in
 * memory are 0 here.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, SOLDIER_SIZE = 68, BASE_SIZE = 292,
    SOLDIERS = 250, LOCS = 50,
    UNIPOS_SIZE = 14, UNIREF_SIZE = 124, OBPOS_SIZE = 16, OBDATA_SIZE = 54,
    UNIPOS_MAX = 80, UNIREF_MAX = 80, OBPOS_MAX = 170,
    GEODATA_SIZE = 0x5c, MISSION_SIZE = 0xaa,
    MAX_PLACED = 40, /* units from the craft */
    STR_CIVILIAN = 625,
};

/* GEODATA.DAT (the original's 0x6cfb8) */
enum {
    G_W = 0x00, G_L = 0x02, G_H = 0x04, G_CRAFT = 0x06, G_UFO = 0x08,
    G_TERRAIN = 0x0a, G_BLOCK = 0x0c, G_FLAG = 0x30, G_PLACED = 0x54,
    G_ENTRY = 0x55, /* [type, x*10, y*10] per placed craft (0) or UFO (1) */
};

/* MISSION.DAT (the original's 0x6d294) */
enum {
    M_TYPE = 0x14, M_LIGHT = 0x4a, M_SITE = 0x4c, M_CRAFT = 0x4d,
    M_STAGE = 0x4e, M_CRASH = 0x4f, M_KNOWN = 0x76, M_LANGUAGE = 0xa8, /* 0: ENGLISH.DAT */
};

/* the original's tables (linear addresses in GEOSCAPE.EXE) */
typedef struct {
    long at;
    int len;
} org_table;

enum {
    T_BLOCKS, T_TERRAIN, T_START, T_SCATTER, T_TEXTURE, T_TIER, T_RACE,
    T_UNITS, T_HWP_A, T_HWP_B, T_ARMOR, T_TYPE_STR, T_RANK_STR, T_LOOSE,
    T_CREW, T_TABLES
};

static const org_table tables[T_TABLES] = {
    {0x65464, 13 * 59},  /* craft and UFO blocks: w, l, height, slot */
    {0x65360, 9 * 26},   /* the terrains' blocks */
    {0x67a64, 5 * 78},   /* the soldiers' places in a craft */
    {0x67b4e, 16 * 2},   /* where items fall about a place */
    {0x67b6e, 13 * 2},   /* a globe texture's terrain */
    {0x67b88, 10 * 20},  /* the aliens' weapons by months */
    {0x6888a, 6 * 16},   /* a race's unit by rank */
    {0x688ec, 33 * 39},  /* the units: aliens, civilians (25, 26), tanks (24, 32) */
    {0x68c94, 0x40},     /* the tanks (cannon, rockets, laser) */
    {0x68dcc, 0x40},     /* the tanks (plasma, launcher) */
    {0x662b6, 4 * 10},   /* the armours */
    {0x6615c, 14 * 2},   /* a unit's name (string) */
    {0x66178, 8 * 2},    /* a rank's name (string) */
    {0x65763, 17 * 6},   /* items in a UFO */
    {0x657c9, 55 * 20},  /* a UFO's crew */
};

static struct {
    uint8_t *t[T_TABLES];
    uint8_t *obdata;
    size_t obdata_size;
    uint8_t geo[GEODATA_SIZE];
    uint8_t mission[MISSION_SIZE];
    uint8_t unipos[UNIPOS_MAX * UNIPOS_SIZE];
    uint8_t uniref[UNIREF_MAX * UNIREF_SIZE];
    uint8_t obpos[OBPOS_MAX * OBPOS_SIZE];
    int n_unipos, n_uniref, n_obpos, start; /* 0x6ee14, 0x6ee12, 0x6ee10, 0x6ee16 */
    int16_t used[20];                       /* 0x6ede8 */
} *b;

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }
static uint8_t *soldier(int i) { return gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE; }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static uint8_t *cell(int i) { return b->geo + G_BLOCK + i; }
static int W(void) { return get16(b->geo + G_W); }
static int L(void) { return get16(b->geo + G_L); }
static int H(void) { return get16(b->geo + G_H); }
static int type_of_loc(int l) { return (int8_t)craft(loc(l)[1])[0]; }

static void free_tables(void)
{
    if (!b)
        return;
    for (int i = 0; i < T_TABLES; ++i)
        free(b->t[i]);
    free(b->obdata);
    free(b);
    b = NULL;
}

static bool load_tables(void)
{
    b = calloc(1, sizeof(*b));
    if (!b)
        return false;
    for (int i = 0; i < T_TABLES; ++i) {
        b->t[i] = malloc((size_t)tables[i].len);
        if (!b->t[i] || !gs_org_read(tables[i].at, b->t[i], (size_t)tables[i].len))
            return false;
    }
    b->obdata = gs_load_file("GEODATA/OBDATA.DAT", &b->obdata_size);
    return b->obdata != NULL;
}

/* ---- the map (0x35e70, 0x36070 and the terrains') ---- */

/* the craft's or the UFO's blocks at a random free place (0x35e70) */
static void place(int type, int terrain)
{
    const uint8_t *t = b->t[T_BLOCKS] + type * 59;
    const int w = t[0], l = t[1];
    int x0, y0;
    bool free_place = false;
    do {
        x0 = gs_rand(W() - w);
        y0 = gs_rand(L() - l);
        free_place = true;
        for (int x = x0; x < x0 + w; ++x)
            for (int y = y0; y < y0 + l; ++y)
                if (*cell(x * L() + y) < 0xfc)
                    free_place = false;
    } while (!free_place);
    for (int x = x0; x < x0 + w; ++x)
        for (int y = y0; y < y0 + l; ++y) {
            *cell(x * L() + y) = b->t[T_TERRAIN][terrain * 26 + gs_rand(9)];
            b->geo[G_FLAG + x * L() + y] = 0;
        }
    const int slot = t[3];
    uint8_t *e = b->geo + G_ENTRY + slot * 3;
    e[1] = (uint8_t)(x0 * 10);
    e[2] = (uint8_t)(y0 * 10);
    e[0] = (uint8_t)type;
    gs_put16(b->geo + (slot ? G_UFO : G_CRAFT), (unsigned)type);
    b->geo[G_PLACED]++;
}

/* the cells still free: from 0..n, or the terrain's own 16 (n < 0) */
static void fill_free(int terrain, int n, int from)
{
    for (int i = 0; i < W() * L(); ++i)
        if (*cell(i) == 0xff)
            *cell(i) = n < 0 ? b->t[T_TERRAIN][terrain * 26 + 10 + gs_rand(15)]
                             : (uint8_t)(gs_rand(n) + from);
}

/* up to `times` 2x2 blocks (each tried 20 times): rand(n) + from */
static void big_blocks(int times, int n, int from)
{
    for (int k = 0; k < times; ++k)
        for (int tries = 0; tries < 20; ++tries) {
            const int x = gs_rand(W() - 2), y = gs_rand(L() - 2);
            bool ok = true;
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j)
                    if (*cell((x + i) * L() + y + j) != 0xff)
                        ok = false;
            if (!ok)
                continue;
            int c = x * L() + y;
            *cell(c++) = (uint8_t)(gs_rand(n) + from);
            *cell(c) = 0xfe;
            c += L() - 1;
            *cell(c++) = 0xfe;
            *cell(c) = 0xfe;
            break;
        }
}

/* a row (x) or a column (y) clear of the blocks already placed (0x36300) */
static int clear_line(int at, bool row)
{
    const int n = row ? L() : W(), wrap = row ? W() : L();
    for (;;) {
        bool moved = false;
        for (int i = 0; i < n && !moved; ++i) {
            const int c = *cell(row ? at * L() + i : i * L() + at);
            if (c < 0xff && c > 1) {
                if (++at == wrap)
                    at = 0;
                moved = true;
            }
        }
        if (!moved)
            return at;
    }
}

static void roads(void)
{
    int x = -1, y = -1;
    if (gs_rand(100) > 50) {
        x = gs_rand(W() - 3) + 1;
        if (gs_rand(100) > 50)
            y = gs_rand(L() - 3) + 1;
    } else {
        y = gs_rand(L() - 2) + 1;
    }
    if (x != -1) {
        x = clear_line(x, true);
        for (int i = 0; i < L(); ++i)
            *cell(x * L() + i) = 0;
    }
    if (y != -1) {
        y = clear_line(y, false);
        for (int i = 0; i < W(); ++i)
            *cell(i * L() + y) = 1;
    }
    if (x != -1 && y != -1)
        *cell(x * L() + y) = 2;
}

static void terrain_blocks(int terrain)
{
    memset(b->used, 0, sizeof(b->used));
    switch (terrain) {
    case 0:
        fill_free(0, -1, 0);
        break;
    case 1: /* each of 1..18 three times at most */
        for (int i = 0; i < W() * L(); ++i) {
            if (*cell(i) != 0xff)
                continue;
            int k = 0, v;
            do
                v = gs_rand(17) + 1;
            while (b->used[v] >= 3 && ++k < 250);
            *cell(i) = (uint8_t)v;
            b->used[v]++;
        }
        break;
    case 2:
        big_blocks(2, 1, 10);
        fill_free(2, 7, 2);
        break;
    case 5:
        roads();
        big_blocks(5, 4, 5);
        fill_free(5, -1, 0);
        break;
    case 6:
        big_blocks(3, 2, 9);
        fill_free(6, 8, 0);
        break;
    case 7:
        big_blocks(2, 1, 11);
        fill_free(7, 7, 3);
        break;
    case 8:
        big_blocks(1, 1, 12);
        fill_free(8, 11, 0);
        break;
    default:
        break;
    }
    gs_put16(b->geo + G_TERRAIN, (unsigned)terrain);
}

/* ---- the units (0x369d0, 0x37710) ---- */

static uint8_t *new_pos(void) { return b->unipos + b->n_unipos * UNIPOS_SIZE; }
static uint8_t *new_ref(void) { return b->uniref + b->n_uniref * UNIREF_SIZE; }

static bool mission_places(void)
{
    const int type = get16(b->mission + M_TYPE);
    return type <= 1 || type == 4;
}

/* a soldier's or a tank's square in the craft (0x67a64) */
static void start_place(uint8_t *p, int index)
{
    if (!mission_places()) {
        p[0] = 0xff;
        return;
    }
    const uint8_t *t = b->t[T_START] + b->geo[G_ENTRY] * 78 + index * 3;
    p[0] = (uint8_t)(t[1] + b->geo[G_ENTRY + 1]);
    p[1] = (uint8_t)(t[0] + b->geo[G_ENTRY + 2]);
    p[2] = (uint8_t)(t[2] + H() - 3);
}

static uint8_t ob_ammo(int item)
{
    const uint8_t *o = b->obdata + item * OBDATA_SIZE;
    return o[0x31] ? o[0x26] : 0;
}

static void ob_record(uint8_t *r, int item)
{
    r[8] = ob_ammo(item);
    r[9] = 0;
    r[10] = 0;
    if (r[0] == 0x18)
        r[8] = r[9] = r[10] = 10;
}

static void name_of_item(uint8_t *dst, int item)
{
    const int s = gs_org_item_name(item);
    snprintf((char *)dst, 25, "%s", s >= 0 ? gs_str(&gs_text, s) : "");
}

static void tank(int i, const uint8_t *s0)
{
    const uint8_t *t = b->t[i < 3 ? T_HWP_A : T_HWP_B];
    uint8_t *u = new_ref();
    u[0x18] = 0;
    u[0x2a] = i >= 3;
    u[0x2e] = (uint8_t)i;
    u[0x78] = (uint8_t)((u[0x78] & 0xfd) | (t[3] & 1) << 1);
    if (i == 3 || i == 4)
        u[0x78] |= 2;
    u[0x78] &= 0x7f;
    u[0x00] = t[0];
    u[0x0a] = 0;
    u[0x0b] = t[2];
    u[0x0c] = t[4];
    u[0x0d] = t[5];
    u[0x0e] = 0;
    u[0x0f] = t[6];
    u[0x10] = t[7];
    u[0x11] = t[8];
    memcpy(u + 0x12, t + 0x0c, 5);
    u[0x17] = t[9];
    u[0x19] = u[0x0c];
    u[0x1a] = u[0x0d];
    u[0x1b] = u[0x0f];
    u[0x1c] = u[0x10];
    memcpy(u + 0x1d, t + 0x0c, 7);
    u[0x2d] = 1;
    u[0x2f] = 0;
    u[0x24] = t[0x13];
    u[0x30] = t[0x16];
    u[0x31] = t[0x18];
    u[0x32] = t[0x19];
    u[0x33] = t[0x1a];
    u[0x35] = 0xff;
    u[0x36] = 0xff;
    u[0x34] = t[0x17];
    u[0x37] = t[0x1b];
    u[0x38] = t[0x0b];
    u[0x25] = t[0x1c];
    u[0x3a] = 0x64;
    u[0x39] = t[0x1d];
    u[0x3c] = 0;
    u[0x3b] = t[0x1e];
    u[0x3e] = 0;
    u[0x3d] = t[0x1f];
    u[0x26] = t[0x22];
    memset(u + 0x3f, 0, 6);
    u[0x27] = s0[0x0e]; /* as the original: the first soldier record's */
    u[0x48] = 0;
    u[0x2b] = 0;
    u[0x47] = t[0x20];
    name_of_item(u + 0x56, i);
    u[0x6f] = 0;
    u[0x71] = 1;
    u[0x29] = 0;
    u[0x72] = 0;
    u[0x73] = 0;
    u[0x74] = 0;
    u[0x78] &= 0x3a;
    u[0x75] = (uint8_t)i;
    u[0x76] = i == 2 || i == 3 ? 0xff : i == 0 ? 0x1e : 8;
    for (int k = 0; k < 4; ++k) {
        uint8_t *p = new_pos();
        start_place(p, b->start++);
        p[9] = 0;
        p[8] = 0xff;
        p[10] = (uint8_t)(((p[10] | 6) & 0xa7) | (k & 3) << 3);
        b->n_unipos++;
    }
    b->n_uniref++;
}

static void trooper(int index, const uint8_t *s)
{
    uint8_t *u = new_ref();
    const int armour = s[0x3e];
    const uint8_t *a = b->t[T_ARMOR] + armour * 10;
    u[0x37] = 0;
    if (armour == 1)
        u[0x37] = 1;
    if (armour >= 1)
        u[0x37] = 2;
    u[0x78] &= 0x7d;
    if (armour > 1)
        u[0x78] |= 0x80;
    u[0] = (uint8_t)armour;
    u[1] = (uint8_t)armour;
    if (armour == 3) {
        u[0] = 2;
        u[0x78] |= 2;
    }
    u[0x26] = (uint8_t)(armour == 3 ? 0x21 : armour + 0x1f);
    u[0x0a] = 0;
    u[0x0b] = 0;
    u[0x0c] = (uint8_t)(s[0x2a] + s[0x35]);
    u[0x0e] = 0;
    u[0x0d] = (uint8_t)(s[0x2b] + s[0x36]);
    u[0x0f] = (uint8_t)(s[0x2c] + s[0x37]);
    u[0x10] = (uint8_t)(s[0x2d] + s[0x38]);
    u[0x11] = (uint8_t)(s[0x2e] + s[0x39]);
    for (int i = 0; i < 5; ++i)
        u[0x12 + i] = a[i * 2];
    u[0x17] = (uint8_t)(s[0x2f] + s[0x3a]);
    u[0x22] = 0;
    u[0x19] = u[0x0c];
    u[0x1a] = u[0x0d];
    u[0x1b] = u[0x0f];
    u[0x1c] = u[0x10];
    memcpy(u + 0x1d, u + 0x12, 5);
    u[0x18] = (uint8_t)(s[0x30] + s[0x3b]);
    u[0x23] = (uint8_t)(s[0x2a] / 3);
    u[0x24] = 0;
    u[0x25] = s[0x33];
    u[0x2d] = 1;
    u[0x2e] = 0;
    u[0x2f] = 0;
    u[0x30] = 3;
    u[0x31] = 0x16;
    u[0x32] = 0x0c;
    u[0x33] = 0;
    u[0x34] = 6;
    u[0x35] = 0xff;
    u[0x36] = 0xff;
    u[0x2a] = s[0];
    u[0x37] = 0;
    u[0x38] = (uint8_t)(s[0x31] + s[0x3c]);
    u[0x39] = s[0x32];
    u[0x3a] = 0x64;
    u[0x3c] = 0;
    u[0x3d] = 4;
    u[0x3e] = 0;
    u[0x2b] = 0;
    u[0x3b] = (uint8_t)(s[0x34] - s[0x3d]);
    memset(u + 0x3f, 0, 6);
    u[0x28] = (uint8_t)index;
    u[0x47] = 0x10;
    u[0x48] = 0;
    u[0x4e] = s[0x0a];
    u[0x4f] = s[0x0b];
    memset(u + 0x50, 0, 6);
    u[0x4c] = s[0x08];
    u[0x4d] = s[0x09];
    u[0x27] = s[0x0e];
    for (int i = 0; i < 25 && s[0x10 + i]; ++i)
        u[0x56 + i] = s[0x10 + i];
    u[0x6f] = 0;
    u[0x71] = 0;
    u[0x78] &= 0xba;
    u[0x72] = 0;
    u[0x73] = s[0x42];
    u[0x75] = 0xff;
    u[0x76] = 0;
    u[0x74] = s[0x43];
    uint8_t *p = new_pos();
    start_place(p, b->start++);
    p[9] = 0;
    p[8] = 0xff;
    p[10] = (uint8_t)((p[10] | 2) & 0xbb);
    b->n_uniref++;
    b->n_unipos++;
}

/* the craft's soldiers, tanks and equipment (0x369d0) */
static void xcom_units(int craft_loc)
{
    const uint8_t *c = craft(loc(craft_loc)[1]);
    const uint8_t *s0 = soldier(0);
    const int type = get16(b->mission + M_TYPE);
    uint8_t *bs = NULL;
    int placed = 0;
    for (int i = 0; i < UNIREF_MAX; ++i)
        b->uniref[i * UNIREF_SIZE + 0x28] = 0xff;
    if (type == 2) { /* a base's defence: its crafts' items back in its stores */
        bs = base(loc(craft_loc)[1]);
        for (int l = 0; l < 50; ++l) {
            const uint8_t *e = loc(l);
            if (e[0] != 2)
                continue;
            const uint8_t *k = craft(e[1]);
            const int st = get16(k + 0x2a);
            if (get16(k + 0x1a) != craft_loc || st == 1 || st == -1)
                continue;
            for (int i = 0; i < 55; ++i)
                gs_put16(bs + 0x74 + i * 2, (unsigned)(get16(bs + 0x74 + i * 2) + k[0x2c + i]));
        }
    }
    for (int i = 0; i < 5; ++i) {
        int n;
        if (type == 2) {
            n = get16(bs + 0x74 + i * 2);
            gs_put16(bs + 0x74 + i * 2, 0);
        } else {
            n = c[0x2c + i];
        }
        for (int k = 0; k < n; ++k) {
            if (placed >= MAX_PLACED)
                continue;
            placed += 4;
            tank(i, s0);
        }
    }
    for (int i = 0; i < SOLDIERS; ++i) {
        const uint8_t *s = soldier(i);
        if (get16(s) == -1)
            continue;
        bool in = false;
        if (type == 2) {
            if (get16(s + 2) == craft_loc && get16(s + 0x0c) == 0) {
                const int at = get16(s + 4);
                in = at == -1 || (craft(loc(at)[1])[0x64] & 1);
            }
            if (placed > 0x27)
                continue;
        } else {
            in = get16(s + 4) == craft_loc;
        }
        if (!in)
            continue;
        placed++;
        trooper(i, s);
    }
    /* where a base's or an alien base's items are left (0x373b9) */
    uint8_t spots[64][2];
    int n_spots = 0;
    if (type == 2) {
        const uint8_t *k = base(loc(craft_loc)[1]);
        for (int x = 0; x < 6; ++x)
            for (int y = 0; y < 6; ++y) {
                const uint8_t *f = k + x * 6 + y;
                if (n_spots < 5 && f[0x16] == 7 && f[0x3a] == 0) {
                    spots[n_spots][0] = (uint8_t)(x * 10);
                    spots[n_spots++][1] = (uint8_t)(y * 10);
                }
            }
    }
    if (type == 3)
        for (int x = 0; x < 6; ++x)
            for (int y = 0; y < 6; ++y)
                if (n_spots < 64 && *cell(x * L() + y) == 4) {
                    spots[n_spots][0] = (uint8_t)(x * 10);
                    spots[n_spots++][1] = (uint8_t)(y * 10);
                }
    for (int i = 0; i < 0x2f; ++i) {
        const int n = type == 2 ? get16(bs + 0x7e + i * 2) : c[0x31 + i];
        for (int k = 0; k < n; ++k) {
            if (b->n_obpos >= 0x6e)
                continue;
            if (type == 2)
                gs_put16(bs + 0x7e + i * 2, (unsigned)(get16(bs + 0x7e + i * 2) - 1));
            uint8_t *r = b->obpos + b->n_obpos * OBPOS_SIZE;
            r[0] = (uint8_t)i;
            if (!mission_places()) {
                const int s = n_spots > 0 ? gs_rand(n_spots - 1) : 0;
                const int d = gs_rand(15);
                r[1] = (uint8_t)(spots[s][0] + b->t[T_SCATTER][d * 2]);
                r[2] = (uint8_t)(spots[s][1] + b->t[T_SCATTER][d * 2 + 1]);
                r[3] = 0;
            } else {
                const uint8_t *t = b->t[T_START] + b->geo[G_ENTRY] * 78;
                r[1] = (uint8_t)(t[1] + b->geo[G_ENTRY + 1]);
                r[2] = (uint8_t)(t[0] + b->geo[G_ENTRY + 2]);
                r[3] = (uint8_t)(t[2] + H() - 3);
            }
            r[4] = 0xff;
            r[6] = r[7] = 0xff;
            ob_record(r, i);
            r[12] = (uint8_t)((r[12] | 1) & 0xf1);
            b->n_obpos++;
        }
    }
}

static uint8_t scaled(int add, int v) { return (uint8_t)(add * v / 100 + v); }

/* the next free equipment record, -1 when all are taken */
static uint8_t *free_obpos(void)
{
    while (b->n_obpos < OBPOS_MAX && b->obpos[b->n_obpos * OBPOS_SIZE] != 0xff)
        b->n_obpos++;
    return b->n_obpos < OBPOS_MAX ? b->obpos + b->n_obpos * OBPOS_SIZE : NULL;
}

static void item_at(uint8_t *r, int item, int x, int y, int z)
{
    r[0] = (uint8_t)item;
    r[1] = (uint8_t)x;
    r[2] = (uint8_t)y;
    r[3] = (uint8_t)z;
    r[4] = 0xff;
    r[5] = 0;
    r[6] = r[7] = 0xff;
    ob_record(r, item);
    r[12] = (uint8_t)((r[12] | 2) & 0xf2);
    b->n_obpos++;
}

static void alien(const uint8_t *e, int race, int months)
{
    const int d = gs_difficulty();
    const int div = d == 0 ? 2 : 1;
    gs_rand(2); /* drawn and not used, as in the original */
    const int tier = get16(b->t[T_TIER] + (months > 9 ? 9 : months) * 20 + gs_rand(9) * 2);
    const int kind = get16(b->t[T_RACE] + race * 16 + e[1] * 2);
    const uint8_t *st = b->t[T_UNITS] + kind * 39;
    uint8_t *u = new_ref();
    u[0x2a] = st[1];
    u[0x78] = (uint8_t)((u[0x78] & 0xfd) | (st[3] & 1) << 1);
    u[0x78] &= 0x7f;
    u[0x01] = 0;
    u[0x0a] = 0;
    u[0x00] = st[0];
    u[0x0b] = st[2];
    u[0x0c] = scaled(d * 4, st[4]);
    u[0x0d] = st[5];
    u[0x0e] = 0;
    u[0x0f] = scaled(d * 4, st[6]);
    u[0x10] = scaled(d * 6, st[7]);
    u[0x11] = scaled(d * 2, st[8]);
    for (int i = 0; i < 5; ++i)
        u[0x12 + i] = (uint8_t)(st[0x0c + i] / div);
    u[0x17] = (uint8_t)(scaled(d * 6, st[9]) / div);
    u[0x18] = st[0x0a];
    u[0x19] = u[0x0c];
    u[0x1a] = u[0x0d];
    u[0x1b] = u[0x0f];
    u[0x1c] = u[0x10];
    for (int i = 0; i < 5; ++i)
        u[0x1d + i] = (uint8_t)(st[0x0c + i] / div);
    u[0x22] = st[0x11];
    u[0x23] = st[0x12];
    u[0x24] = st[0x13];
    u[0x2f] = 0;
    u[0x2e] = st[0x15];
    u[0x30] = st[0x16];
    u[0x31] = st[0x18];
    u[0x32] = st[0x19];
    u[0x33] = st[0x1a];
    u[0x35] = 0xff;
    u[0x34] = st[0x17];
    u[0x36] = 0xff;
    u[0x37] = st[0x1b];
    u[0x38] = scaled(d * 4, st[0x0b]);
    u[0x25] = scaled(d * 4, st[0x1c]);
    u[0x39] = scaled(d * 4, st[0x1d]);
    u[0x3a] = 0x64;
    u[0x3b] = st[0x1e];
    u[0x3c] = 0;
    u[0x3e] = 0;
    u[0x3d] = st[0x1f];
    u[0x29] = 0;
    u[0x26] = st[0x22];
    memset(u + 0x3f, 0, 6);
    u[0x47] = st[0x20];
    u[0x48] = 0;
    u[0x27] = st[0x24];
    u[0x49] = st[0x26];
    u[0x4a] = 0;
    u[0x2b] = 0;
    u[0x2c] = st[0x25];
    const int type = get16(b->mission + M_TYPE);
    if ((type == 0 || type == 4) && gs_rand(99) < e[4])
        u[0x2b] = 1;
    /* the original's strings by number: 0 and 1 both its first one, which
     * is longer than the 25 bytes and runs on (only the 25 copied here) */
    char name[96];
    const int ts = get16(b->t[T_TYPE_STR] + (int8_t)u[0] * 2);
    snprintf(name, sizeof(name), "%s", gs_str(&gs_text, ts > 0 ? ts - 1 : 0));
    if (e[1] < 7) {
        const size_t n = strlen(name);
        snprintf(name + n, sizeof(name) - n, " %s",
                 gs_str(&gs_text, get16(b->t[T_RANK_STR] + u[0x2a] * 2) - 1));
    }
    const size_t len = strlen(name) + 1;
    memcpy(u + 0x56, name, len < 25 ? len : 25);
    u[0x6f] = 0;
    u[0x71] = 0;
    u[0x72] = 0;
    u[0x73] = 0;
    u[0x74] = 0;
    u[0x75] = 0xff;
    u[0x76] = 0;
    u[0x78] &= 0x3a;
    if (u[0] == 9 || u[0] == 0x0d || u[0] == 0x0e) {
        u[0x75] = u[0] == 9 ? 5 : u[0] == 0x0e ? 6 : 7;
        u[0x76] = 0xff;
    }
    uint8_t *p = new_pos();
    p[0] = 0xff;
    p[1] = 0;
    p[2] = 0;
    p[9] = 1;
    p[10] = (uint8_t)((((p[10] | 2) & 0xbf) & 0xfb) | (st[0x23] & 1) << 2);
    if (st[0x23]) {
        p[10] &= 0xe7;
        for (int i = 1; i < 4; ++i) {
            p += UNIPOS_SIZE;
            p[9] = 1;
            p[0] = p[1] = p[2] = 0;
            p[10] = (uint8_t)(((p[10] | 6) & 0xa7) | (i & 3) << 3);
            b->n_unipos++;
        }
    }
    for (int k = 0; k < 5; ++k) {
        const int item = e[5 + tier * 5 + k];
        if (!item)
            continue;
        uint8_t *r = free_obpos();
        if (!r)
            continue;
        r[0] = (uint8_t)item;
        r[4] = (uint8_t)b->n_unipos;
        r[1] = r[2] = r[3] = 0;
        r[5] = 2;
        r[6] = r[7] = 0xff;
        ob_record(r, item);
        r[12] = (uint8_t)((r[12] | 2) & 0xf2);
        b->n_obpos++;
    }
    b->n_uniref++;
    b->n_unipos++;
}

/* the UFO's crew, their weapons and what lies in the UFO (0x37710) */
static void alien_units(int ufo_type, int race, int months)
{
    const int d = gs_difficulty();
    b->n_obpos = 0;
    for (int i = 0; i < 55; ++i) {
        const uint8_t *e = b->t[T_CREW] + i * 20;
        if (e[0] != ufo_type)
            continue;
        const int n = d < 2 ? e[2] : d < 4 ? (e[2] + e[3]) / 2 : e[3];
        for (int j = 0; j < n; ++j) {
            /* as the original: the size looked up with the rank as a unit */
            const bool big = b->t[T_UNITS][e[1] * 39 + 0x23] != 0;
            if (big ? b->n_unipos + 4 >= UNIPOS_MAX : b->n_unipos >= UNIPOS_MAX)
                continue;
            alien(e, race, months);
        }
    }
    const int type = get16(b->mission + M_TYPE);
    if (type == 0) {
        for (int i = 0; i < 17; ++i) {
            const uint8_t *e = b->t[T_LOOSE] + i * 6;
            if (e[0] != ufo_type || gs_rand(99) >= e[2])
                continue;
            uint8_t *r = free_obpos();
            if (!r)
                continue;
            item_at(r, e[1], b->geo[G_ENTRY + 4] + e[3], b->geo[G_ENTRY + 5] + e[4],
                    H() - b->t[T_BLOCKS][ufo_type * 59 + 2] + e[5]);
        }
    }
    if (type == 3) {
        for (int x = 0; x < W(); ++x)
            for (int y = 0; y < W(); ++y) {
                if (*cell(x * W() + y) != 3)
                    continue;
                uint8_t *r = free_obpos();
                if (!r)
                    continue;
                item_at(r, 0x2d, x * 10 + 0x0e, y * 10 + 2, 0);
                if (b->n_obpos < OBPOS_MAX)
                    item_at(b->obpos + b->n_obpos * OBPOS_SIZE, 0x2d, x * 10 + 0x10, y * 10 + 2, 0);
            }
    }
}

/* a terror site's civilians (0x38260): 8..16, men or women all */
static void civilians(void)
{
    const uint8_t *t = b->t[T_UNITS] + (gs_rand(1) == 1 ? 25 : 26) * 39;
    const uint8_t *crew = b->t[T_CREW];
    const int n = gs_rand(8) + 8;
    for (int k = 0; k < n; ++k) {
        if (b->n_unipos >= UNIPOS_MAX)
            continue;
        uint8_t *u = new_ref();
        u[0x2a] = t[1];
        u[0x78] = (uint8_t)((u[0x78] & 0xfd) | (t[3] & 1) << 1);
        u[0x78] &= 0x7f;
        u[0x00] = t[0];
        u[0x0a] = 0;
        u[0x0b] = t[2];
        u[0x0c] = t[4];
        u[0x0e] = 0;
        u[0x0d] = t[5];
        u[0x0f] = t[6];
        u[0x10] = t[7];
        u[0x11] = t[8];
        memcpy(u + 0x12, t + 0x0c, 5);
        u[0x17] = t[9];
        u[0x18] = t[0x0a];
        u[0x19] = u[0x0c];
        u[0x1a] = u[0x0d];
        u[0x1b] = u[0x0f];
        u[0x1c] = u[0x10];
        memcpy(u + 0x1d, t + 0x0c, 8);
        u[0x2f] = 0;
        u[0x2e] = t[0x15];
        u[0x30] = t[0x16];
        u[0x31] = t[0x18];
        u[0x32] = t[0x19];
        u[0x33] = t[0x1a];
        u[0x35] = 0xff;
        u[0x36] = 0xff;
        u[0x34] = t[0x17];
        u[0x37] = t[0x1b];
        u[0x38] = t[0x0b];
        u[0x25] = t[0x1c];
        u[0x3a] = 0x64;
        u[0x39] = t[0x1d];
        u[0x3c] = 0;
        u[0x3b] = t[0x1e];
        u[0x3e] = 0;
        u[0x3d] = t[0x1f];
        u[0x26] = t[0x22];
        memset(u + 0x3f, 0, 6);
        u[0x48] = 0;
        u[0x47] = t[0x20];
        u[0x4a] = 0;
        u[0x2b] = 1;
        u[0x49] = t[0x26];
        if (get16(b->mission + M_TYPE) < 2 && gs_rand(99) < crew[4])
            u[0x2b] = 1; /* as the original: 1 either way */
        snprintf((char *)u + 0x56, 25, "%s", gs_str(&gs_text, STR_CIVILIAN));
        u[0x6f] = 0;
        u[0x71] = 0;
        u[0x72] = 0;
        u[0x73] = 0;
        u[0x74] = 0;
        u[0x75] = 0xff;
        u[0x76] = 0;
        u[0x78] &= 0x3a;
        uint8_t *p = new_pos();
        p[0] = 0xff;
        p[1] = 0;
        p[2] = 0;
        p[9] = 2;
        p[10] = (uint8_t)((((p[10] | 2) & 0xbf) & 0xfb) | (t[0x23] & 1) << 2);
        b->n_uniref++;
        b->n_unipos++;
    }
}

/* ---- MISSION.DAT (0x385d0) ---- */

static void alien_items_known(void)
{
    const uint8_t *r = gs_state[GS_F_RESEARCH].data;
    for (int i = 0; i < 96; ++i, r += 22)
        if (r[6] == 3 && r[7] > 0x21 && r[7] < 0x32 && (r[0x0a] & 1))
            b->mission[M_KNOWN + r[7]] = 1;
}

/* the light at the site: 24 under the sun, 0 opposite (0x2c5c0) */
static int light_at(int lon, const gs_time *t)
{
    int sun = 1440 - t->hour * 120 - t->minute * 2 - (t->second > 30);
    if (sun < 0)
        sun += 2880;
    int d = lon >= sun ? lon - sun : sun - lon;
    if (d > 1440)
        d = 2880 - d;
    int light = 24 - d / 60;
    if (d % 60 > 30)
        --light;
    return light;
}

static bool write_file(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    const bool ok = fwrite(data, 1, size, f) == size;
    return fclose(f) == 0 && ok;
}

/* 0x35d50 */
static bool write_battle(void)
{
    return write_file("MISSDAT/GEODATA.DAT", b->geo, GEODATA_SIZE) &&
           write_file("MISSDAT/UNIPOS.DAT", b->unipos, (size_t)b->n_unipos * UNIPOS_SIZE) &&
           write_file("MISSDAT/UNIREF.DAT", b->uniref, (size_t)b->n_uniref * UNIREF_SIZE) &&
           write_file("MISSDAT/OBPOSREF.DAT", b->obpos, (size_t)b->n_obpos * OBPOS_SIZE) &&
           write_file("MISSDAT/MISSION.DAT", b->mission, MISSION_SIZE);
}

/* the terrain under a point: its polygon's texture (0x41f00) */
static int terrain_at(int lon, int lat)
{
    const int poly = gs_globe_polygon_at(lon, lat);
    const int tex = poly >= 0 ? gs_globe_texture(poly) : 0;
    int terrain = tex >= 0 && tex < 13 ? get16(b->t[T_TEXTURE] + tex * 2) : 0;
    if (terrain == 2 && lat > -80) /* jungle only from 10 degrees north, as the original */
        terrain = 0;
    return terrain;
}

/* the light, the site, the craft, the items known; the files (0x34420 and
 * 0x35970 alike) */
static bool finish(int craft_loc, int site_loc, const gs_time *t)
{
    const uint8_t *site = loc(site_loc);
    gs_put16(b->mission + M_LIGHT, t ? (unsigned)light_at(get16(site + 2), t) : 0u);
    b->mission[M_SITE] = (uint8_t)site_loc;
    b->mission[M_CRAFT] = (uint8_t)craft_loc;
    b->mission[M_STAGE] = 0;
    b->mission[M_CRASH] = site[0] == 5;
    alien_items_known();
    const bool ok = write_battle();
    free_tables();
    return ok;
}

static void empty_records(void)
{
    for (int i = 0; i < UNIPOS_MAX; ++i)
        b->unipos[i * UNIPOS_SIZE + 0x0a] &= 0xfd;
    for (int i = 0; i < UNIREF_MAX; ++i)
        b->uniref[i * UNIREF_SIZE] = 0xff;
    for (int i = 0; i < OBPOS_MAX; ++i)
        b->obpos[i * OBPOS_SIZE] = 0xff;
}

static void empty_map(int size)
{
    gs_put16(b->geo + G_H, 4);
    gs_put16(b->geo + G_TERRAIN, 0);
    b->geo[G_PLACED] = 0;
    gs_put16(b->geo + G_W, (unsigned)size);
    gs_put16(b->geo + G_L, (unsigned)size);
    for (int i = 0; i < size * size; ++i) {
        *cell(i) = 0xff;
        b->geo[G_FLAG + i] = 1;
    }
}

/* 0x34420: a crash (LOC 5) or landing (LOC 6) site's battle */
bool gs_battle_site(int craft_loc, int site_loc, const gs_time *t)
{
    if (!load_tables()) {
        free_tables();
        return false;
    }
    const int ufo = type_of_loc(site_loc);
    const uint8_t *site = loc(site_loc);
    gs_put16(b->mission + M_TYPE, 0);
    empty_map(4 + (ufo >= 7));
    const int terrain = terrain_at(get16(site + 2), get16(site + 4));
    place(ufo, terrain);
    place(type_of_loc(craft_loc), terrain);
    terrain_blocks(terrain);
    empty_records();
    xcom_units(craft_loc);
    alien_units(ufo, get16(craft(site[1]) + 0x24), get16(gs_state[GS_F_UIGLOB].data + 8));
    return finish(craft_loc, site_loc, t);
}

/* 0x35970: a terror site's battle: a city (terrain 5) of 5x5 blocks, the
 * craft's, the terror ship's crew, the civilians */
bool gs_battle_terror(int craft_loc, int site_loc, const gs_time *t)
{
    if (!load_tables()) {
        free_tables();
        return false;
    }
    const uint8_t *site = loc(site_loc);
    gs_put16(b->mission + M_TYPE, 1);
    empty_map(5);
    place(type_of_loc(craft_loc), 5);
    terrain_blocks(5);
    empty_records();
    xcom_units(craft_loc);
    alien_units(type_of_loc(site_loc), get16(craft(site[1]) + 0x24),
                get16(gs_state[GS_F_UIGLOB].data + 8));
    civilians();
    return finish(craft_loc, site_loc, t);
}

/* an alien base's 5x5 blocks of 2 levels (0x34cc0): its control room (2x2),
 * two supply rooms, up to three 2x2 rooms (10 tries each), the rest */
static void alien_base_blocks(void)
{
    const int w = 5;
    for (int i = 0; i < w * w; ++i) {
        *cell(i) = 0xfc;
        b->geo[G_FLAG + i] = 1;
    }
    int c = gs_rand(w - 2) * w;
    c += gs_rand(w - 2);
    *cell(c) = 0;
    *cell(c + 1) = 0xff;
    *cell(c + w) = 0xfe;
    *cell(c + w + 1) = 0xfd;
    for (int n = 0; n < 2;) {
        const int r = gs_rand(w * w - 1);
        if (*cell(r) == 0xfc) {
            *cell(r) = 4;
            ++n;
        }
    }
    for (int k = 0; k < w - 2; ++k)
        for (int tries = 0; tries < 10; ++tries) {
            int r = gs_rand(w - 2) * w;
            r += gs_rand(w - 2);
            if (*cell(r) != 0xfc || *cell(r + 1) != 0xfc || *cell(r + w) != 0xfc ||
                *cell(r + w + 1) != 0xfc)
                continue;
            *cell(r) = (uint8_t)(gs_rand(2) + 1);
            *cell(r + 1) = 0xff;
            *cell(r + w) = 0xfe;
            *cell(r + w + 1) = 0xfd;
            break;
        }
    for (int i = 0; i < w * w; ++i)
        if (*cell(i) == 0xfc)
            *cell(i) = (uint8_t)(gs_rand(100) > 60 ? 7 : gs_rand(6) + 5);
}

/* 0x34cc0: an alien base's battle: its own blocks (terrain 4), no craft's;
 * the crew of the "UFO" 13, the base's race; no light */
bool gs_battle_alien_base(int craft_loc, int site_loc)
{
    if (!load_tables()) {
        free_tables();
        return false;
    }
    gs_put16(b->geo + G_W, 5);
    gs_put16(b->geo + G_L, 5);
    gs_put16(b->geo + G_H, 2);
    gs_put16(b->geo + G_TERRAIN, 4);
    b->geo[G_PLACED] = 0;
    gs_put16(b->mission + M_TYPE, 3);
    alien_base_blocks();
    empty_records();
    xcom_units(craft_loc);
    alien_units(13, loc(site_loc)[1], get16(gs_state[GS_F_UIGLOB].data + 8));
    return finish(craft_loc, site_loc, NULL);
}

/* 0x34910: a base's defence: its own 6x6 facilities (terrain 3, 2 levels,
 * one under construction as block 20), its soldiers, tanks and stores (the
 * crafts' too), the attacking UFO's crew; no light, no site */
bool gs_battle_base_defence(int base_idx, int ufo_loc)
{
    if (!load_tables()) {
        free_tables();
        return false;
    }
    gs_put16(b->mission + M_TYPE, 2);
    gs_put16(b->geo + G_W, 6);
    gs_put16(b->geo + G_L, 6);
    gs_put16(b->geo + G_H, 2);
    gs_put16(b->geo + G_TERRAIN, 3);
    b->geo[G_PLACED] = 0;
    const uint8_t *k = base(base_idx);
    for (int i = 0; i < 36; ++i) {
        *cell(i) = k[0x3a + i] ? 20 : k[0x16 + i];
        b->geo[G_FLAG + i] = 1;
    }
    empty_records();
    int l = 0;
    while (l < LOCS && !(loc(l)[0] == 3 && loc(l)[1] == base_idx))
        ++l;
    if (l == LOCS) {
        free_tables();
        return false;
    }
    xcom_units(l);
    const uint8_t *u = craft(loc(ufo_loc)[1]);
    alien_units((int8_t)u[0], get16(u + 0x24), get16(gs_state[GS_F_UIGLOB].data + 8));
    gs_put16(b->mission + M_LIGHT, 0);
    b->mission[M_SITE] = 0xff;
    b->mission[M_CRAFT] = (uint8_t)l;
    b->mission[M_STAGE] = 0;
    b->mission[M_CRASH] = 0;
    alien_items_known();
    const bool ok = write_battle();
    free_tables();
    return ok;
}

/* the files done: the items known, written, the tables freed */
static bool done(void)
{
    alien_items_known();
    const bool ok = write_battle();
    free_tables();
    return ok;
}

/* 0x35140: Cydonia's first stage: Mars (terrain 9) of 5x5 blocks of 4
 * levels, the craft's blocks, block 10 (the pyramid's entrance) in the first
 * four rows' first three columns, the rest of blocks 0..8; the craft's
 * soldiers, "UFO" 14's crew of race 0; no light, no site */
bool gs_battle_cydonia(int craft_loc)
{
    if (!load_tables()) {
        free_tables();
        return false;
    }
    gs_put16(b->geo + G_W, 5);
    gs_put16(b->geo + G_L, 5);
    gs_put16(b->geo + G_H, 4);
    gs_put16(b->geo + G_TERRAIN, 9);
    gs_put16(b->mission + M_TYPE, 4);
    b->geo[G_PLACED] = 0;
    for (int i = 0; i < 25; ++i) {
        *cell(i) = 0xfc;
        b->geo[G_FLAG + i] = 1;
    }
    place(type_of_loc(craft_loc), 9);
    for (;;) {
        int r = gs_rand(4) * 5;
        r += gs_rand(3);
        if (*cell(r) == 0xfc) {
            *cell(r) = 10;
            break;
        }
    }
    for (int i = 0; i < 25; ++i)
        if (*cell(i) == 0xfc)
            *cell(i) = (uint8_t)gs_rand(9);
    empty_records();
    xcom_units(craft_loc);
    alien_units(14, 0, get16(gs_state[GS_F_UIGLOB].data + 8));
    gs_put16(b->mission + M_LIGHT, 0);
    b->mission[M_SITE] = 0xff;
    b->mission[M_CRAFT] = (uint8_t)craft_loc;
    b->mission[M_STAGE] = 0;
    b->mission[M_CRASH] = 0;
    return done();
}

/* TACTICAL's survivors of the first stage (0x356d9): as many records as
 * the file holds; the byte at `at` of each record past them set to `mark`
 * (TACTICAL writes all of them: this only keeps a short file harmless) */
static bool survivors(const char *path, uint8_t *dst, size_t size, size_t rec, size_t at,
                      uint8_t mark)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    const size_t n = fread(dst, 1, size, f);
    fclose(f);
    for (size_t r = n - n % rec; r < size; r += rec)
        dst[r + at] = mark;
    return true;
}

/* 0x35490: Cydonia's second stage: the alien base under the pyramids
 * (terrain 4) of 6x6 blocks of 2 levels: its control room (block 15, 2x2),
 * two supply rooms, up to four 2x2 rooms (10 tries each), the rest; the
 * first stage's X-COM units and what they carry (MISSDAT/UNITPOS.DAT,
 * UNIREF2.DAT, OBPOS2.DAT, as TACTICAL leaves them), placed again; "UFO"
 * 15's crew of race 5. MISSION.DAT as the first stage left it (mission) */
bool gs_battle_cydonia2(const uint8_t *mission)
{
    if (!load_tables()) {
        free_tables();
        return false;
    }
    const int w = 6;
    memcpy(b->mission, mission, MISSION_SIZE);
    gs_put16(b->geo + G_W, (unsigned)w);
    gs_put16(b->geo + G_L, (unsigned)w);
    gs_put16(b->geo + G_H, 2);
    gs_put16(b->geo + G_TERRAIN, 4);
    b->geo[G_PLACED] = 0;
    gs_put16(b->mission + M_TYPE, 5);
    for (int i = 0; i < w * w; ++i) {
        *cell(i) = 0xfc;
        b->geo[G_FLAG + i] = 1;
    }
    int c = gs_rand(w - 2) * w;
    c += gs_rand(w - 2);
    *cell(c) = 15;
    *cell(c + 1) = 0xff;
    *cell(c + w) = 0xfe;
    *cell(c + w + 1) = 0xfd;
    int n = 0;
    while (n != 2) {
        const int r = gs_rand(w * w - 1);
        if (*cell(r) == 0xfc) {
            *cell(r) = 4;
            ++n;
        }
    }
    for (int k = 0; k < w - 2; ++k)
        for (int tries = 0; tries < 10; ++tries) {
            int r = gs_rand(w - n) * w;
            r += gs_rand(w - n);
            if (*cell(r) != 0xfc || *cell(r + 1) != 0xfc || *cell(r + w) != 0xfc ||
                *cell(r + w + 1) != 0xfc)
                continue;
            *cell(r) = (uint8_t)(gs_rand(2) + 1);
            *cell(r + 1) = 0xff;
            *cell(r + w) = 0xfe;
            *cell(r + w + 1) = 0xfd;
            break;
        }
    for (int i = 0; i < w * w; ++i)
        if (*cell(i) == 0xfc)
            *cell(i) = (uint8_t)(gs_rand(100) > 60 ? 7 : gs_rand(9) + 5);
    memset(b->unipos, 0, sizeof(b->unipos));
    memset(b->uniref, 0, sizeof(b->uniref));
    memset(b->obpos, 0, sizeof(b->obpos));
    if (!survivors("MISSDAT/UNITPOS.DAT", b->unipos, sizeof(b->unipos), UNIPOS_SIZE, 9, 1) ||
        !survivors("MISSDAT/UNIREF2.DAT", b->uniref, sizeof(b->uniref), UNIREF_SIZE, 0, 0xff) ||
        !survivors("MISSDAT/OBPOS2.DAT", b->obpos, sizeof(b->obpos), OBPOS_SIZE, 0, 0xff)) {
        free_tables();
        return false;
    }
    for (int i = 0; i < OBPOS_MAX; ++i) { /* only what X-COM's units carry stays */
        uint8_t *r = b->obpos + i * OBPOS_SIZE;
        if (r[0] == 0xff)
            continue;
        const int in = get16(r + 6);
        const int u = (int8_t)(in != -1 ? b->obpos[in * OBPOS_SIZE + 4] : r[4]);
        if (u == -1 || b->unipos[u * UNIPOS_SIZE + 9] == 1)
            r[0] = 0xff;
    }
    b->n_unipos = b->n_uniref = 0;
    for (int i = 0; i < UNIPOS_MAX; ++i) { /* X-COM's units first, as TACTICAL left them */
        uint8_t *p = b->unipos + i * UNIPOS_SIZE;
        if (p[9] == 1 && !(p[10] & 0x40))
            break;
        p[8] = 0xff;
        b->uniref[b->n_uniref * UNIREF_SIZE + 0x2f] = 0;
        b->n_unipos++;
        if (!(p[10] & 4) || !(p[10] & 0x18)) /* a big unit's 4 parts: one record */
            b->n_uniref++;
    }
    for (int i = 0; i < UNIPOS_MAX; ++i) {
        uint8_t *p = b->unipos + i * UNIPOS_SIZE;
        if (p[10] & 2) {
            if (p[9] == 1) { /* an alien's (and a big one's 3 more) gone */
                p[10] &= 0xfd;
                if (p[10] & 4)
                    for (int k = 1; k < 4 && i + k < UNIPOS_MAX; ++k)
                        b->unipos[(i + k) * UNIPOS_SIZE + 10] &= 0xfd;
            }
            if (p[9] == 0)
                p[0] = 0xff; /* to be placed again */
        }
    }
    alien_units(15, 5, get16(gs_state[GS_F_UIGLOB].data + 8));
    gs_put16(b->mission + M_LIGHT, 0);
    b->mission[M_STAGE] = 0;
    b->mission[M_CRASH] = 0;
    return done();
}
