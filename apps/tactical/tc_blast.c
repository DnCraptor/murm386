/*
 * Native TACTICAL: explosions and grenades, as the original.
 *
 * An explosion (0x20a10: at a tile, its power, its reach, its kind: 0 high
 * explosive, 5 incendiary, 6 stun, others smoke): the view on it; its
 * power over the map (0x20d50) from the tile, along each eighth's rays
 * (0x2de50: 2 x reach + 1 of them, the reach's length, 10 less each 2
 * steps, 0x73030), from tile to tile less the walls passed and a big wall
 * in the way (MCD 0x2b twice, a diagonal step half each way round,
 * 0x21b50), the most kept for each tile, less the tile's object; then
 * X1.PCK's flames (0x20820: up to 45 of 0x71d66, a third of the power,
 * each from its delay through its 8 pictures, the map's colours dimmed
 * first); then the items on the floor stronger than their armour gone
 * (0x22730), the units hit (0x227b0: from below within 4 on its level or
 * below, else from the explosion's side, the power as high explosive or
 * stun), the tiles' parts (0x20e30, 0x21130: the floor above, the walls
 * on the next tiles, the tile's four) destroyed while the power passes
 * twice their armour, their ruins put, those that explode (MCD 0x36,
 * 0x37) queued (0x809fc, 50) and gone off as smoke (0x80cc2 = MCD 0x36),
 * the second and later by the light's way (0x2e250, 0x2e0a0), the items
 * above falling (0x26da0).
 *
 * Fire and smoke (0x86304: 400 of 9 bytes: x, y, z, density, fuel, new
 * this turn, kind 1 fire / 2 smoke / 3 stun gas, seen, picture; and a bit
 * a tile, 0x8de66): left by a part of a tile hit (0x21130: burning when
 * the power passes twice its flammability 0x2d, the density 15 less a
 * tenth of it, the fuel 0x39 + 1; else smoke when destroyed), an
 * incendiary's tiles (0x21810), a smoke grenade's (0x215b0). Each X-COM
 * turn (0x29490): fires burn down their fuel, spread to the next tiles
 * their walls let through (MCD 0x24) by the flammability (0x43bd0), burnt
 * out their object or floor gone into its ruin (0x42c40); smoke thins by
 * 1, spreads round through walls letting it (0x25) and evens out
 * (0x42f60, 0x43f80); fires smoke round and up (0x43550); units on fire
 * burn, in fire hurt and set burning, in smoke stunned (not the aliens),
 * bodies and items in fire burnt (0x437f0). Drawn with the tile:
 * SMOKE.PCK 0..3 a fire, 8 on a smoke by its density. Smoke stops the
 * sight's line (0x455f0) as it thickens.
 *
 * Grenades (0x352a0): primed (OBPOSREF 8: the half turn they go off on,
 * 0x72728) lying on the floor go off at the end of the side's turn, high
 * explosive (OBDATA 0x2c 1) or smoke (3), reach 5; proximity grenades
 * (0x2c 2) go off as a unit steps next to one (0x35450, 0x7268c).
 */
#include "tc.h"

#include <stdlib.h>
#include <string.h>

#define QUEUE 50
#define MINES 20
#define FLAMES 45
#define FLAME_MS 55

int tc_halfturn; /* 0x72728 */
bool tc_blast_start; /* 0x71d64: the crashed UFO's own explosions at the start */

static uint8_t *grid; /* 0x908e4: the power over the map */
static uint8_t *x1_pck, *x1_tab;
static size_t x1_pck_size, x1_tab_size;
static int16_t flames[FLAMES][5]; /* 0x71d66: delay, -, y, x, - */
static int16_t rays[8][4];        /* 0x73030: y, x straight; y, x diagonal */
static int mines[MINES] = {-1};   /* 0x7268c: proximity grenades' items */
static bool smoky;                /* 0x80cc2: smoke, blocked by MCD 0x38 */
static bool relight;              /* 0x93590 */

typedef struct { int8_t x, y, z, density; uint8_t fuel, fresh, kind, seen, pic; } cloud_t;
#define CLOUDS 400
static cloud_t clouds[CLOUDS]; /* 0x86304 */
static uint8_t *cloud_bits;    /* 0x8de66 */

_Static_assert(sizeof(cloud_t) == 9, "SMOKREF.DAT's 9 bytes a cloud");

/* SMOKBIT.DAT (the bits past the map's 0) and SMOKREF.DAT, out or in */
void tc_clouds_io(uint8_t *bits, size_t bits_len, uint8_t *refs, bool set)
{
    const size_t have = (size_t)tc_wl * tc_h / 8 + 1, n = have < bits_len ? have : bits_len;
    if (set) {
        memcpy(cloud_bits, bits, n);
        memcpy(clouds, refs, sizeof(clouds));
    } else {
        memset(bits, 0, bits_len);
        memcpy(bits, cloud_bits, n);
        memcpy(refs, clouds, sizeof(clouds));
    }
}

typedef struct { int x, y, z, power, reach, kind; bool chained; } blast_t;
static blast_t queue[QUEUE];
static int queued;

static inline uint8_t *tile(int z, int x, int y) { return tc_map + ((z * tc_w + x) * tc_l + y) * 4; }
static inline uint8_t *cell(int z, int x, int y) { return grid + (z * tc_w + x) * tc_l + y; }
static inline bool on_map(int x, int y, int z)
{
    return x >= 0 && y >= 0 && z >= 0 && x < tc_w && y < tc_l && z < tc_h;
}
static inline const uint8_t *mcd(int m) { return tc_mcds[m < tc_mcd_count ? m : 0].rec; }

bool tc_blast_load(void)
{
    grid = malloc((size_t)tc_wl * tc_h);
    cloud_bits = calloc((size_t)tc_wl * tc_h / 8 + 1, 1);
    if (!cloud_bits)
        return false;
    x1_pck = tc_load("ufograph/x1.pck", &x1_pck_size);
    x1_tab = tc_load("ufograph/x1.tab", &x1_tab_size);
    uint8_t b[FLAMES * 10];
    if (!grid || !x1_pck || !x1_tab || !tc_org_read(0x71d66L, b, sizeof(b)))
        return false;
    for (int i = 0; i < FLAMES; ++i)
        for (int k = 0; k < 5; ++k)
            flames[i][k] = (int16_t)tc_le16(b + i * 10 + k * 2);
    if (!tc_org_read(0x73030L, b, 64))
        return false;
    for (int i = 0; i < 8; ++i)
        for (int k = 0; k < 4; ++k)
            rays[i][k] = (int16_t)tc_le16(b + i * 8 + k * 2);
    for (int i = 0; i < MINES; ++i)
        mines[i] = -1;
    return true;
}

/* 0x26da0: the items and units on a tile with no floor down to one */
void tc_items_fall(int x, int y, int z)
{
    if (!on_map(x, y, z))
        return;
    const uint8_t *m = mcd(tile(z, x, y)[0]);
    int nz = z;
    bool moved = false;
    while (m[0x20] && nz < tc_h - 1 && (int8_t)m[0x30] != -24) {
        const uint8_t *b = tile(nz + 1, x, y);
        const uint8_t *mm = mcd(b[3] ? b[3] : b[0]);
        if ((int8_t)mm[0x30] != -24)
            moved = true, ++nz;
        if (!mm[0x20])
            break;
        if ((int8_t)mm[0x30] == -24)
            break;
        m = mm;
    }
    if (!moved)
        return;
    const uint8_t *t = tile(nz, x, y);
    const uint8_t *top = mcd(t[3] ? t[3] : t[0]);
    for (int u = 0; u < TC_UNITS; ++u) {
        uint8_t *p = tc_unipos[u];
        uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        if (!(p[0xa] & 2) || (int8_t)p[0] != x || (int8_t)p[1] != y || (int8_t)p[2] != z ||
            (ref[0x78] & 2) || (p[0xa] & 4))
            continue;
        p[2] = (uint8_t)nz;
        ref[0x2f] = top[0x30];
    }
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != 0xff || (int8_t)o[1] != x || (int8_t)o[2] != y ||
            (int8_t)o[3] != z)
            continue;
        o[3] = (uint8_t)nz;
        o[0xb] = top[0x30];
    }
}

/* ---- the power over the map ---- */

static int block(int m)
{
    if (!m)
        return 0;
    const uint8_t *r = mcd(m);
    return smoky ? r[0x38] : r[0x2b] * 2;
}

static int less(int p, int b)
{
    return p > b ? p - b : 0;
}

/* the wall passed stepping from (x, y) by (dx, dy), one of them 0 */
static int wall(int z, int x, int y, int dx, int dy)
{
    if (dx < 0)
        return block(tile(z, x, y)[2]);
    if (dx > 0)
        return on_map(x + 1, y, z) ? block(tile(z, x + 1, y)[2]) : 0;
    if (dy < 0)
        return block(tile(z, x, y)[1]);
    return on_map(x, y + 1, z) ? block(tile(z, x, y + 1)[1]) : 0;
}

static int big_wall(int z, int x, int y)
{
    if (!on_map(x, y, z))
        return 0;
    const int o = tile(z, x, y)[3];
    return o && mcd(o)[0x21] ? block(o) : 0;
}

/* 0x21b50: the power reaching (x, y) from (px, py) */
static int pass(int x, int y, int z, int p, int px, int py)
{
    if (!p)
        return 0;
    const int dx = x - px, dy = y - py;
    if (dx && dy) {
        int a = p / 2, b = p - p / 2;
        a = less(a, wall(z, px, py, dx, 0));
        a = less(a, big_wall(z, px + dx, py));
        a = less(a, on_map(px + dx, py, z) ? wall(z, px + dx, py, 0, dy) : 0);
        b = less(b, wall(z, px, py, 0, dy));
        b = less(b, on_map(px, py + dy, z) ? wall(z, px, py + dy, dx, 0) : 0);
        b = less(b, big_wall(z, px, py + dy));
        p = a + b;
    } else {
        p = less(p, wall(z, px, py, dx, dy));
    }
    uint8_t *c = cell(z, x, y);
    if (p > *c)
        *c = (uint8_t)(p > 255 ? 255 : p);
    return less(p, block(tile(z, x, y)[3]));
}

/* 0x72f74: the light's table, 11 a row by the light a part blocks (MCD
 * 0x33), 17 rows; the second and later chained explosions read it with
 * their power (40 ... 70 in the MCDs), past its rows into the data after
 * it, which the original does not change: read from the original's file
 * round it while they last */
#define LT_LOW 128
#define LT_ROWS (LT_LOW + 256)
static int8_t *lt;

static bool lt_load(void)
{
    if (lt)
        return true;
    lt = malloc(LT_ROWS * 11);
    if (lt && !tc_org_read(0x72f74L - LT_LOW * 11, lt, LT_ROWS * 11)) {
        free(lt);
        lt = NULL;
    }
    return lt != NULL;
}

static int lt_at(int row, int col)
{
    const long i = (long)(row + LT_LOW) * 11 + col;
    return i >= 0 && i < LT_ROWS * 11 ? lt[i] : 0;
}
static int dim(int p, int m) { return m ? lt_at(p, mcd(m)[0x33]) : p; }
static int dim_big(int p, int m) { return m && mcd(m)[0x21] ? lt_at(p, mcd(m)[0x33]) : p; }

/* the tile's value as the light's darkness: 16 none */
static void cell_lit(int x, int y, int z, int v)
{
    uint8_t *c = cell(z, x, y);
    const int old = (int8_t)*c;
    int d = old - v;
    if (d < 0)
        d = 0;
    *c = (uint8_t)(old == 16 ? d : (16 - v + old) / 2);
}

/* 0x2e250: the light's way from (px, py) to (x, y): halves round a corner,
 * each part passed dims it by the table; the tile's object after (before
 * for the eighths 3 ... 6) the tile is marked */
static int lit_pass(int x, int y, int z, int p, int oct, int px, int py)
{
    if (!p)
        return 0;
    const int dx = x - px, dy = y - py;
    const uint8_t *t = tile(z, x, y), *o = tile(z, px, py);
    int a = p / 2, b = p - p / 2;
    if (dx == -1 && dy == 0) {
        p = dim(p, o[2]);
    } else if (dx == -1 && dy == 1) {
        const uint8_t *n = tile(z, px, py + 1);
        a = dim_big(dim(dim(a, o[2]), t[1]), tile(z, px - 1, py)[3]);
        b = dim_big(dim(dim(b, n[1]), n[2]), n[3]);
        p = a + b;
    } else if (dx == 0 && dy == 1) {
        p = dim(p, t[1]);
    } else if (dx == 1 && dy == 1) {
        const uint8_t *ny = tile(z, px, py + 1), *nx = tile(z, px + 1, py);
        a = dim_big(dim(dim(a, ny[1]), t[2]), ny[3]);
        b = dim_big(dim(dim(b, nx[2]), t[1]), nx[3]);
        p = a + b;
    } else if (dx == 1 && dy == 0) {
        p = dim(p, t[2]);
    } else if (dx == 1 && dy == -1) {
        const uint8_t *nx = tile(z, px + 1, py);
        a = dim_big(dim(dim(a, o[1]), t[2]), tile(z, px, py - 1)[3]);
        b = dim_big(dim(dim(b, nx[2]), nx[1]), nx[3]);
        p = a + b;
    } else if (dx == 0 && dy == -1) {
        p = dim(p, o[1]);
    } else {
        const uint8_t *ny = tile(z, px, py - 1), *nx = tile(z, px - 1, py);
        a = dim_big(dim(dim(a, o[2]), nx[1]), nx[3]);
        b = dim_big(dim(dim(b, o[1]), ny[2]), ny[3]);
        p = a + b;
    }
    const int lb = mcd(t[3])[0x33];
    if (oct < 3 || oct == 7) {
        cell_lit(x, y, z, p);
        p = lt_at(p, lb);
    } else {
        p = lt_at(p, lb);
        if (p > 0)
            cell_lit(x, y, z, p);
    }
    return p;
}

/* 0x2e0a0: the light up and down through the floors that let it */
static void lit_updown(int x, int y, int z)
{
    const uint8_t v = *cell(z, x, y);
    if (v == 16)
        return;
    uint8_t cur = v;
    for (int c = z - 1; c >= 0 && cur < 16 && mcd(tile(c, x, y)[0])[0x20]; --c) {
        uint8_t *q = cell(c, x, y);
        ++cur;
        *q = (uint8_t)(*q == 16 ? cur : ((int8_t)*q + cur) / 2);
    }
    cur = v;
    for (int c = z + 1; c < tc_h && cur < 16 && mcd(tile(c - 1, x, y)[0])[0x20]; ++c) {
        uint8_t *q = cell(c, x, y);
        ++cur;
        *q = (uint8_t)(*q == 16 ? cur : ((int8_t)*q + cur) / 2);
    }
}

/* 0x2de50: an eighth's rays; lit (0x73a69 clear, the second and later
 * chained explosions): the power less 1 each 2 steps, the light's way
 * (0x2e250, 0x2e0a0) */
static void eighth(int x, int y, int z, int oct, int power, int reach, bool lit)
{
    const int sy = rays[oct][0], sx = rays[oct][1], dy = rays[oct][2], dx = rays[oct][3];
    const int r2 = reach * 2;
    for (int k = 0; k < r2 + 1; k += 2) {
        int cx = x, cy = y, p = power & 0xff, dist = 0, count = 0, err = reach;
        while (count < r2 + 1) {
            const int px = cx, py = cy, before = count;
            err -= k;
            if (err > 0) {
                cy += sy, cx += sx, count += 2;
            } else {
                err += r2;
                cy += dy, cx += dx, count += 3;
            }
            if (cy < 0 || cx < 0 || cy >= tc_l || cx >= tc_w)
                break;
            dist += count - before;
            if (lit) {
                while (dist >= 2) {
                    dist -= 2;
                    if (--p == 0)
                        break;
                }
                p = (uint8_t)lit_pass(cx, cy, z, p, oct, px, py);
                lit_updown(cx, cy, z);
            } else {
                while (dist >= 2) {
                    dist -= 2;
                    p = p >= 10 ? p - 10 : 0;
                }
                p = pass(cx, cy, z, p, px, py);
            }
            if (!p)
                break;
        }
    }
}

/* 0x20d50 */
static void spread(int x, int y, int z, int power, int reach, bool lit)
{
    memset(grid, 0, (size_t)tc_wl * tc_h);
    if (!on_map(x, y, z))
        return;
    *cell(z, x, y) = (uint8_t)power;
    if (lit && !lt_load())
        lit = false;
    for (int oct = 0; oct < 8; ++oct)
        eighth(x, y, z, oct, power, reach, lit);
}

/* ---- the flames (0x20820) ---- */

static void present_wait(uint32_t ms)
{
    gs_input in = {0};
    const uint32_t t0 = plat_ms();
    do {
        plat_poll(&in);
        gs_ui_present(&in);
    } while (plat_running() && (uint32_t)(plat_ms() - t0) < ms);
}

static const uint8_t *x1(int f)
{
    if (f < 0 || (size_t)f * 2 + 2 > x1_tab_size)
        return NULL;
    const unsigned at = tc_le16u(x1_tab + f * 2);
    return at < x1_pck_size ? x1_pck + at : NULL;
}

static void flames_show(int power)
{
    int n = power / 3;
    if (n > FLAMES)
        n = FLAMES;
    tc_draw_screen();
    for (size_t i = 0; i < GS_W * 144; ++i)
        gs_fb[i] &= 0xf0;
    present_wait(2 * FLAME_MS);
    int delay[FLAMES], pic[FLAMES];
    for (int i = 0; i < n; ++i)
        delay[i] = flames[i][0], pic[i] = 0;
    for (int f = 0; f < 18; ++f) {
        tc_draw_screen(); /* the original keeps a copy of the map's picture */
        for (int i = 0; i < n; ++i) {
            if (delay[i]) {
                --delay[i];
                continue;
            }
            if (pic[i] < 8)
                tc_sprite(x1(pic[i]++), 0x60 + flames[i][3], 0x10 + flames[i][2], 128);
        }
        present_wait(FLAME_MS);
    }
}

/* ---- the harm ---- */

/* 0x22730 */
static void items_hit(void)
{
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != 0xff || tc_le16(o + 6) != -1 ||
            !on_map((int8_t)o[1], (int8_t)o[2], (int8_t)o[3]))
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        const int p = *cell((int8_t)o[3], (int8_t)o[1], (int8_t)o[2]);
        if (d && p > d[0x2a])
            o[0] = 0xff;
    }
}

/* 0x227b0 */
static void units_hit(bool stun, int x, int y, int z)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2))
            continue;
        const int ux = (int8_t)p[0], uy = (int8_t)p[1], uz = (int8_t)p[2];
        if (!on_map(ux, uy, uz))
            continue;
        const int power = *cell(uz, ux, uy);
        if (!power)
            continue;
        int side;
        if (tc_distance(x, y, ux, uy) < 4 && uz >= z) {
            side = 4;
        } else {
            int d = ((tc_facing(x, y, ux, uy) + 4) & 7) - (tc_uniref[tc_unit_ref[u]][0xa] & 7);
            if (d < 0)
                d += 8;
            static const int8_t sides[4] = {0, 2, 3, 1};
            side = sides[(d / 2) & 3];
        }
        tc_hurt_quiet = true; /* 0x228ea */
        tc_hurt(u, side, 2, power, stun ? 5 : 2, tc_selected);
        tc_hurt_quiet = false;
    }
}

/* ---- fire and smoke ---- */

static int bit_of(int x, int y, int z) { return (z * tc_w + x) * tc_l + y; }
static void bit_set(int x, int y, int z)
{
    const int i = bit_of(x, y, z);
    cloud_bits[i >> 3] |= (uint8_t)(1 << (i & 7));
}
static void bit_clear(int x, int y, int z)
{
    const int i = bit_of(x, y, z);
    cloud_bits[i >> 3] &= (uint8_t)~(1 << (i & 7));
}
static bool bit_on(int x, int y, int z)
{
    const int i = bit_of(x, y, z);
    return cloud_bits[i >> 3] & (1 << (i & 7));
}

/* 0x44170: what lies on the tile, NULL */
static cloud_t *cloud_at(int x, int y, int z)
{
    if (!on_map(x, y, z) || !bit_on(x, y, z))
        return NULL;
    for (int i = 0; i < CLOUDS; ++i) {
        cloud_t *c = &clouds[i];
        if (c->kind && c->x == x && c->y == y && c->z == z)
            return c;
    }
    return NULL;
}

/* 0x44170's smoke (kind 2) on the tile: its density, else 0 */
int tc_smoke_at(int x, int y, int z)
{
    const cloud_t *c = cloud_at(x, y, z);
    return c && c->kind == 2 ? c->density : 0;
}

/* 0x21540: the tile's, else a free one, NULL */
static cloud_t *cloud_here(int x, int y, int z)
{
    cloud_t *c = cloud_at(x, y, z);
    if (c)
        return c;
    for (int i = 0; i < CLOUDS; ++i)
        if (!clouds[i].kind)
            return &clouds[i];
    return NULL;
}

/* 0x43db0: a free one, else the thinnest smoke, else the fire with the
 * least fuel */
static cloud_t *cloud_new(void)
{
    for (int i = 0; i < CLOUDS; ++i)
        if (!clouds[i].kind)
            return &clouds[i];
    cloud_t *best = &clouds[0];
    bool fires = true;
    int least = 0xff;
    for (int i = 0; i < CLOUDS; ++i) {
        cloud_t *c = &clouds[i];
        if (c->kind == 1) {
            if (fires && c->fuel < least)
                least = c->fuel, best = c;
        } else if (fires) {
            best = c, least = c->density, fires = false;
        } else if (c->density < least) {
            least = c->density, best = c;
        }
    }
    if (best->kind && on_map(best->x, best->y, best->z))
        bit_clear(best->x, best->y, best->z);
    return best;
}

static int mods_fire(int kind) /* 0x7475c: the incendiary's row of 0x74740 */
{
    return tc_damage_mod(1, kind);
}

static void cloud_put(cloud_t *c, int x, int y, int z)
{
    c->x = (int8_t)x, c->y = (int8_t)y, c->z = (int8_t)z;
    c->seen = 0;
    c->pic = (uint8_t)gs_rand(3);
    bit_set(x, y, z);
}

static void fire_set(cloud_t *c, int x, int y, int z, const uint8_t *m)
{
    c->kind = 1;
    c->fuel = (uint8_t)(m[0x39] + 1);
    int d = 15 - m[0x2d] / 10;
    c->density = (int8_t)(d < 1 ? 1 : d > 12 ? 12 : d);
    c->fresh = 0;
    relight = true;
    cloud_put(c, x, y, z);
}

static int clamp15(int d) { return d < 0 ? 0 : d > 15 ? 15 : d; }

/* 0x21130: a part of a tile at (x, y, z) taking the power */
static void part_hit(int x, int y, int z, int part, int p)
{
    uint8_t *t = tile(z, x, y);
    const uint8_t *m = mcd(t[part]);
    bool gone = false;
    int lofts = 0;
    for (int k = 0; k < 12; ++k)
        lofts += m[MCD_LOFT + k] != 0;
    for (;;) {
        if (m[0x2a] * 2 > p || m[0x2a] == 0xff)
            break;
        t[part] = 0;
        p -= m[0x2a] * 2;
        if (m[0x3b] == 0xe) /* 0x211c2: the alien base's control */
            tc_control_gone = true;
        if (m[MCD_LIGHT])
            relight = true;
        gone = true;
        if (m[0x36] && queued < QUEUE)
            queue[queued++] = (blast_t){x, y, z, m[0x37], m[0x37] / 10, m[0x36], true};
        const int die = m[MCD_DIE];
        if (die && die < tc_mcd_count)
            t[mcd(die)[0x35] & 3] = (uint8_t)die;
        if (part == 0 && z == tc_h - 1 && !t[0]) {
            t[0] = 1;
            break;
        }
        if (!die || die >= tc_mcd_count)
            break;
        m = mcd(die);
        part = m[0x35] & 3;
    }
    if (gone)
        tc_items_fall(x, y, z);
    if (m[0x2d] * 2 < p) { /* it burns */
        cloud_t *c = cloud_here(x, y, z);
        if (c)
            fire_set(c, x, y, z, m);
    } else if (gone) { /* it smokes */
        relight = true;
        cloud_t *c = cloud_here(x, y, z);
        if (c && (c->kind == 0 || c->kind == 2)) {
            if (!c->kind)
                c->density = 0;
            c->kind = 2;
            c->fuel = 0;
            const int d = gs_rand(lofts / 2 + 2) + lofts / 2 + 1;
            if (d > c->density)
                c->density = (int8_t)d;
            c->density = (int8_t)clamp15(c->density);
            c->fresh = 0;
            cloud_put(c, x, y, z);
        }
    }
}

/* 0x215b0: a smoke grenade's tiles */
static void smoke_grid(void)
{
    for (int z = 0; z < tc_h; ++z)
        for (int x = 0; x < tc_w; ++x)
            for (int y = 0; y < tc_l; ++y) {
                if (!*cell(z, x, y))
                    continue;
                cloud_t *c = cloud_here(x, y, z);
                if (!c)
                    continue;
                c->kind = 2;
                c->fuel = 0;
                c->density = (int8_t)(gs_rand(8) + 7);
                c->fresh = 0;
                cloud_put(c, x, y, z);
            }
}

/* 0x21810: an incendiary's tiles */
static void fire_grid(void)
{
    for (int z = 0; z < tc_h; ++z)
        for (int x = 0; x < tc_w; ++x)
            for (int y = 0; y < tc_l; ++y) {
                const int p = *cell(z, x, y);
                if (!p)
                    continue;
                const uint8_t *t = tile(z, x, y);
                for (int k = 0; k < 4; ++k) {
                    if (!t[k] || p <= gs_rand(20) + 10)
                        continue;
                    cloud_t *c = cloud_here(x, y, z);
                    if (c)
                        fire_set(c, x, y, z, mcd(t[k]));
                }
            }
}

/* 0x20e30 */
static void tiles_hit(void)
{
    for (int z = 0; z < tc_h; ++z)
        for (int x = 0; x < tc_w; ++x)
            for (int y = 0; y < tc_l; ++y) {
                const int p = *cell(z, x, y);
                if (!p)
                    continue;
                if (z - 1 >= 0 && tile(z - 1, x, y)[0])
                    part_hit(x, y, z - 1, 0, p);
                if (y + 1 < tc_l && tile(z, x, y + 1)[1])
                    part_hit(x, y + 1, z, 1, p);
                if (x + 1 < tc_w && tile(z, x + 1, y)[2])
                    part_hit(x + 1, y, z, 2, p);
                for (int k = 0; k < 4; ++k)
                    if (tile(z, x, y)[k])
                        part_hit(x, y, z, k, p);
            }
}

/* lit: 0x73a69 clear (0x20d09), the second and later of the chain; a
 * chained one's kind (MCD 0x36) is its smoke (0x80cc2, 0x20c49) */
static void one(const blast_t *b, int flame_power, bool lit)
{
    smoky = b->chained ? b->kind != 0 : b->kind != 0 && b->kind != 5 && b->kind != 6;
    tc_view_on(b->x, b->y, b->z);
    spread(b->x, b->y, b->z, b->power, b->reach, lit);
    if (!tc_blast_start) { /* 0x20ad1, 0x20b30, 0x20c0a */
        tc_sound(flame_power > 80 ? 0x19 : 0x18); /* 0x20b48 */
        flames_show(flame_power);
        if (relight)
            tc_light_ambient();
    }
    relight = false;
    if (b->kind == 5 && !b->chained) {
        fire_grid();
        return;
    }
    if (smoky) {
        smoke_grid();
        return;
    }
    if (b->kind == 0)
        items_hit();
    units_hit(b->kind == 6, b->x, b->y, b->z);
    if (b->kind == 0)
        tiles_hit();
}

/* 0x20a10 */
void tc_explode(int x, int y, int z, int power, int reach, int kind)
{
    queued = 0;
    const blast_t main = {x, y, z, power, reach, kind, false};
    one(&main, power, false);
    for (int i = 0; i < queued && i < QUEUE; ++i)
        one(&queue[i], power, i > 0);
    queued = 0;
    free(lt);
    lt = NULL;
    if (relight)
        tc_light_ambient();
    relight = false;
    tc_light_units();
    if (tc_selected >= 0)
        tc_sight(tc_selected);
}

/* ---- grenades ---- */

/* 0x351c0's proximity grenade */
void tc_mine_set(int item)
{
    for (int i = 0; i < MINES; ++i)
        if (mines[i] < 0) {
            mines[i] = item;
            return;
        }
}

/* 0x352a0: the primed grenades on the floor whose time has come */
void tc_grenades_turn(void)
{
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || !o[8])
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        if (!d || (d[0x2c] != 1 && d[0x2c] != 3) || (int8_t)o[8] > tc_halfturn || o[4] != 0xff)
            continue;
        const int x = (int8_t)o[1], y = (int8_t)o[2], z = (int8_t)o[3];
        o[0] = 0xff;
        tc_explode(x, y, z, d[0x16], 5, d[0x2c] == 3 ? 1 : 0);
    }
}

/* 0x35450: a unit stepping next to a proximity grenade */
void tc_mines(int x, int y, int z)
{
    for (int i = 0; i < MINES; ++i) {
        if (mines[i] < 0)
            continue;
        uint8_t *o = tc_obpos[mines[i]];
        if ((int8_t)o[3] != z || o[4] != 0xff || x < (int8_t)o[1] - 1 || x > (int8_t)o[1] + 1 ||
            y < (int8_t)o[2] - 1 || y > (int8_t)o[2] + 1)
            continue;
        mines[i] = -1;
        if (o[0] == 0xff)
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        o[0] = 0xff;
        if (d)
            tc_explode((int8_t)o[1], (int8_t)o[2], z, d[0x16], 5, 0);
    }
}

/* ---- each X-COM turn ---- */

static bool lets_fire(int m) { return !m || !mcd(m)[0x24]; }
static bool lets_smoke(int m) { return !m || !mcd(m)[0x25]; }

/* the walls between (x, y) and its next tiles let it through: x+1, x-1,
 * y+1, y-1 */
static bool way_out(int x, int y, int z, int k, bool smoke)
{
    static const int8_t dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    const int nx = x + dx[k], ny = y + dy[k];
    if (!on_map(nx, ny, z))
        return false;
    int m;
    if (k == 0)
        m = tile(z, nx, ny)[2];
    else if (k == 1)
        m = tile(z, x, y)[2];
    else if (k == 2)
        m = tile(z, nx, ny)[1];
    else
        m = tile(z, x, y)[1];
    return smoke ? lets_smoke(m) : lets_fire(m);
}

/* 0x43bd0: the next tile caught by a fire of density d */
static void ignite(int x, int y, int z, int d)
{
    if (!on_map(x, y, z))
        return;
    const uint8_t *t = tile(z, x, y);
    const uint8_t *m = mcd(t[3] ? t[3] : t[0]);
    if (m[0x2d] == 0xff)
        return;
    int c = 15 - m[0x2d] / 10 + d;
    if (c < 0)
        c = 0;
    if (c <= gs_rand(100))
        return;
    cloud_t *e = cloud_at(x, y, z);
    if (e && e->kind == 1)
        return;
    if (e) /* 0x43eb0: its smoke gone */
        e->kind = 0;
    e = cloud_new();
    fire_set(e, x, y, z, m);
    e->fresh = 1;
}

void tc_ignite(int x, int y, int z, int d) { ignite(x, y, z, d); }

/* 0x31f7e: a crashed UFO (MISSION 0x4F): each tile's part of the UFO's power
 * source (MCD 0x3b 2) blows up 3 times in 4, 180 + a random 70, reach 10,
 * as the start's (no flames, sounds, scores; the dead dead at once) */
void tc_start_blasts(void)
{
    if (!tc_mission[0x4f])
        return;
    const int cx = tc_cam_x, cy = tc_cam_y, cz = tc_cam_z;
    for (int z = 0; z < tc_h; ++z)
        for (int x = 0; x < tc_w; ++x)
            for (int y = 0; y < tc_l; ++y)
                for (int part = 0; part < 4; ++part) {
                    const int m = tile(z, x, y)[part];
                    if (!m || m >= tc_mcd_count || tc_mcds[m].rec[0x3b] != 2)
                        continue;
                    if (gs_rand(100) >= 75)
                        continue;
                    const int power = gs_rand(70) + 180;
                    tc_blast_start = true;
                    tc_explode(x, y, z, power, 10, 0);
                    tc_blast_start = false;
                }
    tc_cam_x = cx, tc_cam_y = cy, tc_cam_z = cz;
}

/* 0x43fe0: smoke of kind added */
static void smoke_add(int x, int y, int z, int d, int kind)
{
    if (!on_map(x, y, z))
        return;
    cloud_t *e = cloud_at(x, y, z);
    if (e && e->kind == 1)
        return;
    if (e && e->kind == kind) {
        e->density = (int8_t)(e->density + d > 15 ? 15 : e->density + d);
        e->fresh++;
        return;
    }
    if (e)
        e->kind = 0;
    e = cloud_new();
    e->density = (int8_t)clamp15(d);
    e->fresh = 1;
    e->kind = (uint8_t)kind;
    cloud_put(e, x, y, z);
}

static void cloud_gone(cloud_t *c)
{
    c->kind = 0;
    if (on_map(c->x, c->y, c->z) && !cloud_at(c->x, c->y, c->z))
        bit_clear(c->x, c->y, c->z);
}

/* 0x42c40 */
static void fires_burn(void)
{
    for (int i = 0; i < CLOUDS; ++i) {
        cloud_t *c = &clouds[i];
        if (c->kind != 1 || c->fresh)
            continue;
        if (--c->fuel) {
            static const int8_t dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k)
                if (way_out(c->x, c->y, c->z, k, false))
                    ignite(c->x + dx[k], c->y + dy[k], c->z, c->density);
            continue;
        }
        const int x = c->x, y = c->y, z = c->z;
        cloud_gone(c);
        if (!on_map(x, y, z))
            continue;
        uint8_t *t = tile(z, x, y);
        const int part = t[3] ? 3 : 0;
        const uint8_t *m = mcd(t[part]);
        if (m[0x2d] != 0xff && m[0x2a] != 0xff) { /* burnt down */
            t[part] = 0;
            const int die = m[MCD_DIE];
            t[mcd(die)[0x35] & 3] = (uint8_t)die;
        }
        if (z == tc_h - 1 && !t[0])
            t[0] = 1;
    }
}

/* 0x42f60 */
static void smoke_spread(void)
{
    static const int8_t dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int i = 0; i < CLOUDS; ++i) {
        cloud_t *c = &clouds[i];
        if ((c->kind != 2 && c->kind != 3) || c->fresh)
            continue;
        if (--c->density <= 0) {
            cloud_gone(c);
            continue;
        }
        for (int k = 0; k < 4; ++k) {
            if (!way_out(c->x, c->y, c->z, k, true))
                continue;
            const int nx = c->x + dx[k], ny = c->y + dy[k];
            cloud_t *n = cloud_here(nx, ny, c->z);
            if (!n || (n->kind && !(n->kind == 2 && n->fresh)))
                continue;
            if (!n->kind)
                n->density = 0;
            n->kind = 2;
            n->density = (int8_t)clamp15(n->fresh ? n->density + c->density : c->density);
            n->fresh++;
            cloud_put(n, nx, ny, c->z);
        }
    }
}

/* 0x43550: fires smoke round and up */
static void fires_smoke(void)
{
    static const int8_t dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int i = 0; i < CLOUDS; ++i) {
        const cloud_t *c = &clouds[i];
        if (c->kind != 1)
            continue;
        const int x = c->x, y = c->y, z = c->z, d = c->density / 2;
        for (int k = 0; k < 4; ++k)
            if (way_out(x, y, z, k, true))
                smoke_add(x + dx[k], y + dy[k], z, d, 2);
        if (z - 1 >= 0 && mcd(tile(z - 1, x, y)[0])[0x20])
            smoke_add(x, y, z - 1, d, 2);
    }
}

/* 0x43b70: a unit set burning */
void tc_burn(int u)
{
    uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    const int mod = mods_fire(ref[0x37]);
    if (!mod)
        return;
    const int n = gs_rand(mod * 5 / 100);
    if (ref[0x72] < n)
        ref[0x72] = (uint8_t)n;
}

static void die(int u)
{
    tc_uniref[tc_unit_ref[u]][0xd] = 0;
    tc_unit_down(u, true);
}

/* 0x437f0: fire and smoke on the units, bodies and items */
void tc_fire_effects(void)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || ((p[0xa] & 4) && (p[0xa] & 0x18)))
            continue;
        uint8_t *ref = tc_uniref[tc_unit_ref[u]];
        if (!ref[0x72])
            continue;
        const int mod = mods_fire(ref[0x37]);
        if (mod) {
            const int dmg = (gs_rand(5) + 5) * mod / 100;
            if (ref[0xd] > dmg) {
                ref[0xd] = (uint8_t)(ref[0xd] - dmg);
                if (ref[0xe] >= ref[0xd])
                    tc_unit_down(u, true);
            } else {
                die(u);
            }
        }
        ref[0x72]--;
    }
    for (int i = 0; i < CLOUDS; ++i) {
        const cloud_t *c = &clouds[i];
        if (!c->kind)
            continue;
        for (int u = 0; u < TC_UNITS; ++u) {
            const uint8_t *p = tc_unipos[u];
            if (!(p[0xa] & 2) || ((p[0xa] & 4) && (p[0xa] & 0x18)) || (int8_t)p[0] != c->x ||
                (int8_t)p[1] != c->y || (int8_t)p[2] != c->z)
                continue;
            uint8_t *ref = tc_uniref[tc_unit_ref[u]];
            if (c->kind == 1) {
                if (ref[0xd] > c->density) {
                    const int mod = mods_fire(ref[0x37]);
                    if (mod) {
                        ref[0xd] = (uint8_t)(ref[0xd] - c->density * mod / 100);
                        if (gs_rand(100) < mod * 40 / 100)
                            tc_burn(u);
                    }
                } else {
                    die(u);
                }
            }
            if (!(p[0xa] & 2))
                continue;
            if (c->kind == 2 && p[9] != 1 && !(ref[0x78] & 0x80) && !ref[0x71]) {
                ref[0xe] = (uint8_t)(ref[0xe] + c->density / 4 + 1);
                if (ref[0xe] > ref[0xd])
                    tc_unit_down(u, false);
            }
            if (c->kind >= 3 && !(ref[0x78] & 0x80) && !ref[0x71]) {
                ref[0xe] = (uint8_t)(ref[0xe] + c->density / 2 + 1);
                if (ref[0xe] > ref[0xd])
                    tc_unit_down(u, false);
            }
        }
        for (int k = 0; k < TC_ITEMS; ++k) {
            uint8_t *o = tc_obpos[k];
            if (o[0] == 0xff || (int8_t)o[1] != c->x || (int8_t)o[2] != c->y ||
                (int8_t)o[3] != c->z)
                continue;
            if (o[0xc] & 8) { /* an unconscious unit's body */
                const int u = o[8] < TC_UNITS ? o[8] : 0;
                uint8_t *ref = tc_uniref[tc_unit_ref[u]];
                if (c->kind == 1)
                    ref[0xd] = (uint8_t)(ref[0xd] > c->density ? ref[0xd] - c->density : 0);
                if (c->kind == 2 && tc_unipos[u][9] != 1 && !(ref[0x78] & 0x80) && !ref[0x71])
                    ref[0xe] = (uint8_t)(ref[0xe] + c->density / 4 + 1);
                if (c->kind >= 3 && !(ref[0x78] & 0x80) && !ref[0x71])
                    ref[0xe] = (uint8_t)(ref[0xe] + c->density / 2 + 1);
                if (!ref[0xd])
                    o[0xc] &= (uint8_t)~8; /* dead: a corpse now */
            } else if (c->kind == 1) {
                const uint8_t *d = tc_obdata(o[0]);
                if (d && c->density >= d[0x2a])
                    o[0] = 0xff;
            }
        }
    }
}

/* 0x43f80 */
static void smoke_even(void)
{
    for (int i = 0; i < CLOUDS; ++i) {
        cloud_t *c = &clouds[i];
        if (!c->fresh)
            continue;
        if (c->kind == 2) {
            c->density = (int8_t)(c->density / c->fresh - 1);
            if (c->density <= 0) /* 0x43eb0 */
                cloud_gone(c);
        }
        c->fresh = 0;
    }
}

/* 0x29490's, X-COM's turn beginning */
void tc_fire_turn(void)
{
    fires_burn();
    smoke_spread();
    fires_smoke();
    tc_fire_effects();
    smoke_even();
    tc_light_ambient();
    tc_light_units();
}

/* the smoke on a tile thinning the sight's line (0x27313), 0 none */
int tc_smoke_on(int x, int y, int z)
{
    const cloud_t *c = cloud_at(x, y, z);
    return c && c->kind == 2 ? c->density : 0;
}

/* 0x3fbfe: a tile's fire or smoke */
void tc_cloud_tile(int sy, int sx, int x, int y, int z, int shade)
{
    cloud_t *c = cloud_at(x, y, z);
    if (!c)
        return;
    if (!c->seen && (tc_seen[(z * tc_w + x) * tc_l + y] & 4)) /* 0x496a0 */
        c->seen = 1;
    if (!c->seen)
        return;
    if (c->kind == 1)
        tc_sprite32(tc_smoke((tc_anim4 + c->pic) & 3), sx, sy, 0);
    else
        tc_sprite32(tc_smoke(((tc_anim4 + c->pic) & 3) + 8 + c->density / 6), sx, sy, shade);
}
