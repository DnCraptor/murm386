/*
 * Native TACTICAL: sight, as the original's 0x48230.
 *
 * A unit's sight (0x482b0): its tile seen, the two eighths ahead of its
 * facing swept (0x48a60) on its level, then up and down: a step ahead for
 * each level, while the way is open (0x48bb0 unmarked), the next level
 * swept from there where its floor lets the eye through (MCD 0x20).
 * A sweep (0x48a60, the steps 0x481b0): rays from the tile, each a mix of
 * straight steps (2) and diagonal ones (3) up to 2 range + 1, the mix
 * turning by 2 / (2 range) from ray to ray. A step (0x48bb0) from a tile
 * to the next: shut by a wall that stops sight (MCD 0x1f) between them, on
 * a diagonal by both ways round the corner shut (a wall or a big wall's
 * object, 0x21, in the corner's tile); the walls met marked seen (bits 0,
 * 1), the tile reached seen (7); an object there that stops sight ends
 * the ray.
 *
 * The units seen (0x49300): the other side's in the eighths ahead
 * (0x49950), within 20 (2 the longer + the shorter of the distances,
 * 0x2eda0), in the dark (the lesser light 10 or more) within 9, marked
 * seen (UNIPOS 0x0a bit 0) and listed for the panel's red buttons (10 at
 * most, 0x824dc), when the line from the viewer's eye to its head
 * (0x455f0, through the voxels, thinned by smoke: tc_fire.c) reaches it.
 * The items on the ground on a seen tile (0x49610) are seen.
 */
#include "tc.h"

#include <stdlib.h>
#include <string.h>

int tc_spotted_count;           /* 0x72412 */
int tc_spotted_new;             /* aliens newly seen (0x72414 set) */
int tc_spotted[10];             /* 0x824dc: their places */
static uint8_t *swept;          /* this sight's tiles seen */
static uint8_t sweep_id;

static int8_t ahead[8][2];      /* 0x48150: dy, dx */
static int8_t rays[8][4];       /* 0x481b0: dy, dx straight, dy, dx diagonal */

/* the tables in the original's code: its file offset + 0x14600 (tc_org_read) */
bool tc_sight_load(void)
{
    uint8_t b[96];
    if (!tc_org_read(0x48150L + 0x1b000L, b, 32))
        return false;
    for (int d = 0; d < 8; ++d) {
        ahead[d][0] = (int8_t)b[d * 4];
        ahead[d][1] = (int8_t)b[d * 4 + 2];
    }
    if (!tc_org_read(0x481b0L + 0x1b000L, b, 64))
        return false;
    for (int d = 0; d < 8; ++d)
        for (int k = 0; k < 4; ++k)
            rays[d][k] = (int8_t)b[d * 8 + k * 2];
    swept = calloc((size_t)tc_wl * tc_h, 1);
    return swept != NULL;
}

static inline int tidx(int z, int x, int y) { return (z * tc_w + x) * tc_l + y; }
static inline const uint8_t *tile(int z, int x, int y) { return tc_map + tidx(z, x, y) * 4; }

static inline const uint8_t *mcd(int m)
{
    static const uint8_t none[TC_MCD_SIZE];
    return m < tc_mcd_count ? tc_mcds[m].rec : none;
}
static inline bool stop(int m) { return mcd(m)[0x1f] != 0; }
static inline bool big(int m) { return mcd(m)[0x21] && mcd(m)[0x1f]; }

static void see(int i)
{
    tc_seen[i] |= 7;
    swept[i] = sweep_id;
}

/* 0x48bb0: from (py, px) to (y, x) on level z */
static bool pass(int y, int x, int z, bool ok, int py, int px, bool mark)
{
    if (!ok)
        return false;
    const int i = tidx(z, x, y), dx = x - px, dy = y - py;
    const uint8_t *t = tc_map + i * 4, *p = tile(z, px, py);
    bool p1 = ok;
    if (dx == -1 && dy == 0) {
        if (stop(p[2]))
            ok = false;
    } else if (dx == -1 && dy == 1) {
        const uint8_t *n1 = tile(z, px, py + 1), *n2 = tile(z, px - 1, py);
        if (stop(p[2]) || big(n2[3]))
            p1 = false;
        if (stop(n1[1]) || stop(n1[2]) || big(n1[3]))
            ok = false;
        if (mark && p1)
            tc_seen[i] |= 1;
        if (stop(t[1]))
            p1 = false;
        ok = p1 || ok;
    } else if (dx == 0 && dy == 1) {
        if (mark)
            tc_seen[i] |= 1;
        if (stop(t[1]))
            ok = false;
    } else if (dx == 1 && dy == 1) {
        const uint8_t *n1 = tile(z, px, py + 1), *n2 = tile(z, px + 1, py);
        if (stop(n1[1]) || big(n1[3]))
            p1 = false;
        if (mark && p1)
            tc_seen[i] |= 2;
        if (stop(n2[2]) || big(n2[3]))
            ok = false;
        if (mark && ok)
            tc_seen[i] |= 1;
        if (stop(t[2]))
            p1 = false;
        if (stop(t[1]))
            ok = false;
        ok = p1 || ok;
    } else if (dx == 1 && dy == 0) {
        if (mark)
            tc_seen[i] |= 2;
        if (stop(t[2]))
            ok = false;
    } else if (dx == 1 && dy == -1) {
        const uint8_t *nx = tile(z, px + 1, py), *ny = tile(z, px, py - 1);
        if (stop(p[1]) || big(ny[3]))
            p1 = false;
        if (mark && p1)
            tc_seen[i] |= 2;
        if (stop(nx[2]) || stop(nx[1]) || big(nx[3]))
            ok = false;
        if (stop(t[2]))
            p1 = false;
        ok = p1 || ok;
    } else if (dx == 0 && dy == -1) {
        if (stop(p[1]))
            ok = false;
    } else {
        const uint8_t *ny = tile(z, px, py - 1), *nx = tile(z, px - 1, py);
        if (stop(p[2]) || stop(nx[1]) || big(nx[3]))
            p1 = false;
        if (stop(p[1]) || stop(ny[2]) || big(ny[3]))
            ok = false;
        ok = p1 || ok;
    }
    if (mark && ok) {
        see(i);
        if (stop(t[3]))
            ok = false;
    }
    return ok;
}

/* 0x49710 (its line set up by its callers: 0x2dd00 on the level, 0x49b90
 * between the levels): the sight from tile to tile, a 3D line of steps:
 * the level's change first (0x49aa0, through a floor that lets the eye
 * through, MCD 0x20), then the step on the level (0x2ddd0) unless the
 * levels are the longer way and it is not its turn; the smoke passed
 * (kind 2, 2/3 of its density each tile) more than 40 stops it, so does a
 * wall between (0x48bb0) or an object that stops sight (MCD 0x1f) on a
 * tile before the last. Not the units. */
bool tc_los(int x0, int y0, int z0, int x1, int y1, int z1)
{
    if (x0 < 0 || y0 < 0 || z0 < 0 || x0 >= tc_w || y0 >= tc_l || z0 >= tc_h)
        return false;
    /* 0x2dd00 */
    int sy = 0, sx = 0, dy = 0, dx = 0, ly = abs(y1 - y0), lx = abs(x1 - x0);
    const int dsy = y1 > y0 ? 1 : y1 < y0 ? -1 : 0, dsx = x1 > x0 ? 1 : x1 < x0 ? -1 : 0;
    int hlong, hshort;
    if (ly >= lx)
        hlong = ly, hshort = lx, sy = dsy;
    else
        hlong = lx, hshort = ly, sx = dsx;
    dy = dsy, dx = dsx;
    int herr = hlong;
    const int hlong2 = hlong * 2, hshort2 = hshort * 2;
    /* 0x49b90 */
    const int zs = z1 > z0 ? 1 : z1 < z0 ? -1 : 0, dz = abs(z1 - z0);
    int zstraight, zlong, zshort;
    bool flat;
    if (hlong <= dz)
        zlong = dz, zshort = hlong, zstraight = zs, flat = false;
    else
        zlong = hlong, zshort = dz, zstraight = 0, flat = true;
    int zerr = zlong;
    const int zlong2 = zlong * 2, zshort2 = zshort * 2;
    int x = x0, y = y0, z = z0, smoke = 0;
    for (int n = 0; n < 512; ++n) {
        /* 0x49aa0 */
        int e = zerr - zshort2, step;
        bool straight = e > 0;
        if (straight) {
            step = zstraight;
        } else {
            e += zlong2;
            step = zs;
        }
        zerr = e;
        if (step) {
            z += step;
            if (z < 0 || z >= tc_h || !mcd(tile(step < 0 ? z : z - 1, x, y)[0])[0x20])
                return false;
        }
        const int py = y, px = x;
        if (!straight || flat) { /* 0x2ddd0 */
            e = herr - hshort2;
            if (e > 0) {
                y += sy, x += sx;
            } else {
                e += hlong2;
                y += dy, x += dx;
            }
            herr = e;
            if (y < 0 || x < 0 || y >= tc_l || x >= tc_w)
                return false;
        }
        if (smoke > 40)
            return false;
        smoke += tc_smoke_at(x, y, z) / 3 * 2;
        bool ok = true;
        if (x != px || y != py)
            ok = pass(y, x, z, true, py, px, false);
        if (!ok)
            return false;
        const uint8_t *t = tile(z, x, y);
        if (t[3] && stop(t[3]))
            ok = false;
        if (x == x1 && y == y1 && z == z1)
            return true;
        if (!ok)
            return false;
    }
    return false;
}

/* 0x48a60 */
static void sweep(int y0, int x0, int z, int dir, int range)
{
    const int sdy = rays[dir][0], sdx = rays[dir][1], ddy = rays[dir][2], ddx = rays[dir][3];
    const int two = range * 2;
    for (int di = 0; di < two + 1; di += 2) {
        int y = y0, x = x0, dist = 0, err = range;
        bool ok = true;
        while (dist < two + 1 && ok) {
            const int py = y, px = x;
            int e = err - di;
            if (e > 0) {
                y += sdy;
                x += sdx;
                dist += 2;
            } else {
                e += two;
                y += ddy;
                x += ddx;
                dist += 3;
            }
            err = e;
            if (y < 0 || x < 0 || y >= tc_l || x >= tc_w)
                break;
            ok = pass(y, x, z, true, py, px, true);
        }
    }
}

/* 0x482b0: (x, y, z) a unit's tile, dir its facing */
static void unit_sight(int x, int y, int z, int dir, int range)
{
    see(tidx(z, x, y));
    sweep(y, x, z, dir, range);
    sweep(y, x, z, (dir + 1) & 7, range);
    const int dy = ahead[dir][0], dx = ahead[dir][1];
    int cy = y, cx = x, lz = z;
    for (int k = z - 1; k >= 0; --k) {
        cy += dy;
        cx += dx;
        if (cy < 0 || cy >= tc_l || cx < 0 || cx >= tc_w)
            continue;
        if (!pass(cy, cx, lz, true, cy - dy, cx - dx, false))
            break;
        --lz;
        if (!mcd(tile(lz, cx, cy)[0])[0x20])
            continue;
        see(tidx(lz, cx, cy));
        sweep(cy, cx, lz, dir, range);
        sweep(cy, cx, lz, (dir + 1) & 7, range);
    }
    cy = y;
    cx = x;
    lz = z;
    for (int k = z + 1; k < tc_h; ++k) {
        cy += dy;
        cx += dx;
        if (cy < 0 || cy >= tc_l || cx < 0 || cx >= tc_w)
            continue;
        if (!pass(cy, cx, lz, true, cy - dy, cx - dx, false))
            break;
        if (!mcd(tile(lz, cx, cy)[0])[0x20])
            continue;
        ++lz;
        see(tidx(lz, cx, cy));
        sweep(cy, cx, lz, dir, range);
        sweep(cy, cx, lz, (dir + 1) & 7, range);
    }
}

/* 0x49950: (tx, ty) in the two eighths ahead of dir from (vx, vy) */
bool tc_ahead_of(int vx, int vy, int tx, int ty, int dir)
{
    const int s = vx - tx, d = ty - vy;
    switch (dir & 7) {
    case 0: return s + d >= 0 && s - d >= 0;
    case 1: return s >= 0 && d >= 0;
    case 2: return s + d >= 0 && s - d <= 0;
    case 3: return s <= 0 && d >= 0;
    case 4: return s + d <= 0 && s - d <= 0;
    case 5: return s <= 0 && d <= 0;
    case 6: return s + d <= 0 && s - d >= 0;
    default: return s >= 0 && d <= 0;
    }
}

int tc_distance(int x0, int y0, int x1, int y1) /* 0x2eda0 */
{
    int a = x1 - x0, b = y1 - y0;
    if (a < 0)
        a = -a;
    if (b < 0)
        b = -b;
    return a > b ? 2 * a + b : 2 * b + a;
}

/* 0x49300: the units u sees */
static void spot(int viewer, int range)
{
    const uint8_t *v = tc_unipos[viewer];
    const int vx = (int8_t)v[0], vy = (int8_t)v[1], side = v[9];
    const int dir = tc_uniref[tc_unit_ref[viewer]][0xa] & 7;
    tc_spotted_count = 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[9] == side)
            continue;
        const int tx = (int8_t)p[0], ty = (int8_t)p[1], tz = (int8_t)p[2];
        if (tx < 0 || ty < 0 || tx >= tc_w || ty >= tc_l || tz < 0 || tz >= tc_h)
            continue;
        const int d = tc_distance(vx, vy, tx, ty);
        if (d > range * 2 || !tc_ahead_of(vx, vy, tx, ty, dir))
            continue;
        const int i = tidx(tz, tx, ty);
        if (!tc_sees(viewer, u)) /* 0x455f0 */
            continue;
        if (d >= 0x13) {
            const int l = tc_light[i] < tc_light2[i] ? tc_light[i] : tc_light2[i];
            if (l >= 10)
                continue;
        }
        int first = u;
        if (p[0xa] & 4)
            first = u - ((p[0xa] >> 3) & 3);
        const int parts = (tc_unipos[first][0xa] & 4) ? 4 : 1;
        if (!(tc_unipos[first][0xa] & 1)) {
            for (int q = 0; q < parts && first + q < TC_UNITS; ++q)
                tc_unipos[first + q][0xa] |= 1;
            if (!(side == 0 && tc_unipos[first][9] == 2)) /* civilians don't stop X-COM */
                tc_spotted_new++;
        }
        if (tc_spotted_count < 10)
            tc_spotted[tc_spotted_count] = first;
        tc_spotted_count++;
        tc_unipos[first][8] = 0;
        if (parts == 4)
            u = first + 3;
    }
}

/* 0x49610 */
static void items_seen(void)
{
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != 0xff || ((o[0xc] & 1) && (o[0xc] & 2)))
            continue;
        const int x = (int8_t)o[1], y = (int8_t)o[2], z = (int8_t)o[3];
        if (x < 0 || y < 0 || z < 0 || x >= tc_w || y >= tc_l || z >= tc_h)
            continue;
        if (tc_seen[tidx(z, x, y)] & 4)
            o[0xc] |= 3;
    }
}

/* 0x48230: the unit's sight and what it sees */
void tc_sight(int u)
{
    if (u < 0 || !swept)
        return;
    const uint8_t *p = tc_unipos[u];
    const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
    if (x < 0 || y < 0 || z < 0 || x >= tc_w || y >= tc_l || z >= tc_h)
        return;
    if (++sweep_id == 0) {
        memset(swept, 0, (size_t)tc_wl * tc_h);
        sweep_id = 1;
    }
    const int dir = tc_uniref[tc_unit_ref[u]][0xa] & 7;
    if (tc_side == 0) /* 0x4823d: the tiles seen on X-COM's turn */
        unit_sight(x, y, z, dir, 20);
    spot(u, 20);
    items_seen();
}

/* 0x49300 alone: the units u sees (a step of X-COM's walk) */
void tc_sight_units(int u)
{
    if (u >= 0 && swept)
        spot(u, 20);
}

/* 0x489e0: the tile walked seen and the two eighths ahead of its facing
 * swept on its level (at the walk's end, 0x392f0) */
void tc_sight_trail(int x, int y, int z, int dir)
{
    if (!swept || x < 0 || y < 0 || z < 0 || x >= tc_w || y >= tc_l || z >= tc_h)
        return;
    if (++sweep_id == 0) {
        memset(swept, 0, (size_t)tc_wl * tc_h);
        sweep_id = 1;
    }
    see(tidx(z, x, y));
    sweep(y, x, z, dir & 7, 20);
    sweep(y, x, z, (dir + 1) & 7, 20);
}
