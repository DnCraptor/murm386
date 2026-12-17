/*
 * Native TACTICAL: a unit's walk, as the original's 0x38820.
 *
 * The way (0x3a610): from the unit's tile towards the one clicked, up to
 * 50 steps, each to the neighbour (the 8 round it, above, below: 0x28230)
 * nearest the target (0x2eda0, its level's difference added, 4 times when
 * the target is on another level: 0x3afb0) that can be stepped to
 * (0x3bea0) and not yet passed (0x3ad00); of the first two such the one
 * whose own best next step is nearer (0x3c270); stuck, from the start
 * again. Then the route (0x3ad60): from its start, straight lines
 * (0x2dd00 / 0x2ddd0) to the furthest point of the way reachable step by
 * step, each step's time units kept.
 * A step (0x3bea0): on the map, to a tile no other unit stands on
 * (0x3b0d0), not shut by the walls and big walls between (0x3b160: each
 * wall's or object's time units for the unit's kind of movement, MCD 0x27
 * on, 0FFh shut; a UFO door's on a diagonal shut; doors kept, 0x72708),
 * up a stair's step (0x3b160 one level up), the tile's floor and object
 * passable (0x3bcc0), not more than 8 higher (0x3bd70); between levels a
 * flying unit through no floor, others by a lift (MCD 0x22) both ends,
 * 8 time units; a diagonal 1.5 times.
 * Falling or climbing a level with a step (0x3a930): onto no floor (MCD
 * 0x20) or a deep object (0x30 16 and more) down, from a high stair
 * (-16) up.
 *
 * The walk (0x38820): at most 20 steps of the route, a kneeling unit
 * first standing (8), turned free to the first step's facing; each step
 * checked again (0x3bea0) and paid (0x280a0, a level's step 8), a door
 * on the way opened (0x39600: a door's wall turned to its other one),
 * the unit moving 8 (16 on a diagonal) steps on the screen (0x3d080), its
 * height on the tile from the stairs (0x3bd70), up a level on a high
 * stair (0x3a4b0), falling where there is no floor (0x39f40); its sight
 * after each step, stopping at an alien newly seen (0x72414).
 */
#include "tc.h"

#include <stdlib.h>
#include <string.h>

static int g_cost;     /* 0x73a9c */
static int g_door;     /* 0x72708: 1 a UFO door, 2 a door */
static bool g_level;   /* 0x8e7e3: the target on the unit's level */
static int g_height;   /* 0x8e7da: the change of the unit's height stepping */
static int g_tlevel;   /* 0x8e7dc: its height on the tile stepped to */
static const uint8_t *g_last; /* the MCD last looked at (0x3b160's esi) */

static inline uint8_t *tile(int z, int x, int y) { return tc_map + ((z * tc_w + x) * tc_l + y) * 4; }
static inline const uint8_t *mcd(int m)
{
    static const uint8_t none[TC_MCD_SIZE];
    return m < tc_mcd_count ? tc_mcds[m].rec : none;
}
static inline bool on_map(int x, int y, int z)
{
    return x >= 0 && y >= 0 && z >= 0 && x < tc_w && y < tc_l && z < tc_h;
}
/* the tile's object, else its floor */
static inline const uint8_t *top(const uint8_t *t) { return mcd(t[3] ? t[3] : t[0]); }

/* ---- 0x3b160: the walls between (cx, cy) and (nx, ny), dir 0..7 ---- */

/* a wall: its time units, 0FFh shut; on a diagonal a UFO door shuts */
static void wall(const uint8_t *t, int part, int mt, bool diag, bool *shut)
{
    const int m = t[part];
    if (!m)
        return;
    const uint8_t *r = mcd(m);
    g_last = r;
    if (r[0x27 + mt] == 0xff)
        *shut = true;
    else
        g_cost += r[0x27 + mt];
    if (diag) {
        if (r[0x1e])
            *shut = true;
    } else {
        if (r[0x1e])
            g_door = 1;
        if (r[0x23])
            g_door = 2;
    }
}

/* a wall with no door looked at */
static void wall_plain(const uint8_t *t, int part, int mt, bool *shut)
{
    const int m = t[part];
    if (!m)
        return;
    const uint8_t *r = mcd(m);
    g_last = r;
    if (r[0x27 + mt] == 0xff)
        *shut = true;
    else
        g_cost += r[0x27 + mt];
}

/* an object, when a big wall */
static void object(const uint8_t *t, int mt, bool *shut)
{
    const int m = t[3];
    if (!m)
        return;
    const uint8_t *r = mcd(m);
    g_last = r;
    if (!r[0x21])
        return;
    if (r[0x27 + mt] == 0xff)
        *shut = true;
    else
        g_cost += r[0x27 + mt];
}

static bool walls(int cx, int cy, int cz, int nx, int ny, int dir, int mt)
{
    bool shut = false;
    g_door = 0;
    g_cost = 0;
    const uint8_t *c = tile(cz, cx, cy), *n = tile(cz, nx, ny);
    switch (dir & 7) {
    case 0: wall(c, 2, mt, false, &shut); break;
    case 1:
        wall(c, 2, mt, true, &shut);
        wall_plain(tile(cz, cx, cy + 1), 1, mt, &shut);
        wall_plain(tile(cz, cx, cy + 1), 2, mt, &shut);
        object(tile(cz, cx, cy + 1), mt, &shut);
        wall(n, 1, mt, true, &shut);
        object(tile(cz, nx, ny - 1), mt, &shut);
        break;
    case 2: wall(n, 1, mt, false, &shut); break;
    case 3:
        wall(tile(cz, cx + 1, cy), 2, mt, true, &shut);
        object(tile(cz, cx + 1, cy), mt, &shut);
        wall_plain(tile(cz, cx, cy + 1), 1, mt, &shut);
        object(tile(cz, cx, cy + 1), mt, &shut);
        wall(n, 1, mt, true, &shut);
        wall(n, 2, mt, true, &shut);
        break;
    case 4: wall(n, 2, mt, false, &shut); break;
    case 5:
        wall(c, 1, mt, true, &shut);
        wall(tile(cz, cx + 1, cy), 1, mt, true, &shut);
        wall_plain(tile(cz, cx + 1, cy), 2, mt, &shut);
        object(tile(cz, cx + 1, cy), mt, &shut);
        object(tile(cz, cx, cy - 1), mt, &shut);
        wall(n, 2, mt, true, &shut);
        break;
    case 6: wall(c, 1, mt, false, &shut); break;
    default:
        wall(c, 1, mt, true, &shut);
        wall(c, 2, mt, true, &shut);
        wall_plain(tile(cz, cx, cy - 1), 2, mt, &shut);
        object(tile(cz, cx, cy - 1), mt, &shut);
        wall(tile(cz, cx - 1, cy), 1, mt, true, &shut);
        object(tile(cz, cx - 1, cy), mt, &shut);
        break;
    }
    /* a door that needs an item (MCD 0x2f): the unit must carry one */
    if (g_door && !shut && g_last && g_last[0x2f]) {
        shut = true;
        for (int i = 0; i < TC_ITEMS; ++i)
            if (tc_obpos[i][0] == g_last[0x2f] && tc_obpos[i][4] == (uint8_t)tc_selected) {
                shut = false;
                break;
            }
    }
    return shut;
}

/* 0x3b0d0: another unit (not a part of this one) at (x, y, z) */
static bool occupied(int x, int y, int z, int unit)
{
    const int ref = tc_unit_ref[unit];
    const bool big = (tc_unipos[unit][0xa] & 4) != 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || (int8_t)p[0] != x || (int8_t)p[1] != y || (int8_t)p[2] != z)
            continue;
        if (big && tc_unit_ref[u] == ref)
            continue;
        return true;
    }
    return false;
}

/* 0x3bcc0: the floor's and the object's time units */
static bool floor_cost(int x, int y, int z, int mt)
{
    const uint8_t *t = tile(z, x, y);
    bool shut = false;
    const uint8_t *f = mcd(t[0]);
    if (f[0x27 + mt] == 0xff)
        shut = true;
    else
        g_cost += f[0x27 + mt];
    if (t[3]) {
        const uint8_t *o = mcd(t[3]);
        if (o[0x27 + mt] == 0xff)
            shut = true;
        else
            g_cost += o[0x27 + mt];
    }
    return shut;
}

/* 0x3bd70: the height stepped to, too high a step */
static bool too_high(int x, int y, int z, int from)
{
    const uint8_t *t = tile(z, x, y);
    if (mcd(t[0])[0x20] && z + 1 < tc_h) {
        const int lt = (int8_t)top(tile(z + 1, x, y))[0x30];
        g_tlevel = lt;
        if (from + 24 - lt < 10) {
            g_height = lt - from + 24;
        } else {
            g_tlevel = 0;
            g_height = -from;
        }
        return false;
    }
    const int lt = (int8_t)(t[3] ? mcd(t[3]) : mcd(t[0]))[0x30];
    g_tlevel = lt;
    g_height = lt - from;
    return g_height < -8;
}

/* 0x3bea0: 0 the step can be made (its time units g_cost), 1 not, 2 walls */
static int can_step(int cx, int cy, int cz, int dir, int nx, int ny, int nz, int unit)
{
    if (!on_map(nx, ny, nz))
        return 1;
    const uint8_t *ref = tc_uniref[tc_unit_ref[unit]];
    const int mt = ref[0xb] < 3 ? ref[0xb] : 0;
    bool walled = false, shut = false;
    g_door = 0;
    if (cz == nz)
        walled = walls(cx, cy, cz, nx, ny, dir, mt);
    if (!g_door)
        shut = occupied(nx, ny, nz, unit);
    if (!shut) {
        if (walled && cz > 0 && (int8_t)top(tile(cz, cx, cy))[0x30] <= -16)
            walled = walls(cx, cy, cz - 1, nx, ny, dir, mt);
        if (!walled) {
            shut = floor_cost(nx, ny, nz, mt);
            const uint8_t f = tc_unipos[unit][0xa];
            if (!shut && !((f & 4) && (f & 0x18)))
                shut = too_high(nx, ny, nz, (int8_t)top(tile(cz, cx, cy))[0x30]);
        }
        if (!shut && nz != cz) {
            g_cost = 8;
            if (ref[0x78] & 2) {
                if (nz > cz) {
                    if (!mcd(tile(cz, cx, cy)[0])[0x20])
                        shut = true;
                    if (!shut && cz + 1 < tc_h &&
                        (int8_t)top(tile(cz + 1, cx, cy))[0x30] < -2)
                        shut = true;
                } else if (!mcd(tile(nz, cx, cy)[0])[0x20]) {
                    shut = true;
                }
            }
            if (!(ref[0x78] & 2) || shut) {
                shut = !mcd(tile(cz, cx, cy)[0])[0x22] || !mcd(tile(nz, cx, cy)[0])[0x22];
            }
        }
    }
    if (dir & 1)
        g_cost += g_cost / 2;
    if (walled)
        return 2;
    return shut ? 1 : 0;
}

/* 0x3a930: the levels down (+) or up (-1) a step onto (nx, ny, nz) gives */
static int fall(int cx, int cy, int cz, int nx, int ny, int nz, int unit)
{
    if (!on_map(nx, ny, nz) || !on_map(cx, cy, cz))
        return 0;
    int r = 0;
    const uint8_t *c = tile(cz, cx, cy);
    if (c[3] && (int8_t)mcd(c[3])[0x30] <= -16 && nz > 0) {
        const uint8_t *a = tile(nz - 1, nx, ny);
        const uint8_t *m = (a[0] && a[3]) ? mcd(a[3]) : mcd(a[0]);
        if (!m[0x20])
            r = -1;
    }
    const uint8_t *m = top(tile(nz, nx, ny));
    if ((int8_t)m[0x30] >= 16 || m[0x20]) {
        if (tc_uniref[tc_unit_ref[unit]][0x78] & 2)
            return r;
        r = 1;
        if (!m[0x20])
            return r;
        int z = nz + 1;
        while (z < tc_h) {
            const uint8_t *b = top(tile(z, nx, ny));
            if (!b[0x20])
                break;
            ++z;
            ++r;
        }
    }
    return r;
}

/* 0x26f70: the height of an item put on the tile */
int tc_floor_height(int x, int y, int z)
{
    if (!on_map(x, y, z))
        return 0;
    return (int8_t)top(tile(z, x, y))[0x30];
}

/* ---- the way (0x3a610) ---- */

typedef struct { int x, y, z, dir; } step_t;
static step_t cand[10];
static int score[10];
static uint8_t way[50][4]; /* 0x92ff4 */

/* 0x28230 */
static void neighbours(int x, int y, int z)
{
    static const int8_t d[8][2] = {{-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}};
    for (int i = 0; i < 8; ++i) {
        cand[i].x = x + d[i][0] == tc_w ? -1 : x + d[i][0];
        cand[i].y = y + d[i][1] == tc_l ? -1 : y + d[i][1];
        cand[i].z = z;
        cand[i].dir = i;
    }
    cand[8] = (step_t){x, y, z ? z - 1 : -1, 0};
    cand[9] = (step_t){x, y, z + 1 == tc_h ? -1 : z + 1, 0};
}

/* 0x3afb0: the neighbours by their nearness to the target */
static void nearest(int tx, int ty, int tz, int cx, int cy, int cz, int unit)
{
    neighbours(cx, cy, cz);
    int f = 0;
    for (int i = 0; i < 10; ++i) {
        const step_t *s = &cand[i];
        if (s->x == -1 || s->y == -1 || s->z == -1) {
            score[i] = 1000;
            continue;
        }
        if (!g_level)
            f = fall(cx, cy, cz, s->x, s->y, s->z, unit);
        score[i] = tc_distance(s->x, s->y, tx, ty);
        if (g_level) {
            const int dz = tz - s->z; /* (the original's own odd index) */
            score[i] += dz < 0 ? -dz : dz;
        } else {
            const int dz = tz - (s->z + f);
            score[i] += (dz < 0 ? -dz : dz) * 4;
        }
    }
    for (int p = 0; p < 9; ++p) /* 0x28340 */
        for (int i = 8; i >= 0; --i)
            if (score[i + 1] < score[i]) {
                const step_t t = cand[i];
                cand[i] = cand[i + 1];
                cand[i + 1] = t;
                const int s = score[i];
                score[i] = score[i + 1];
                score[i + 1] = s;
            }
}

/* 0x3ad00 */
static bool passed(int x, int y, int z)
{
    for (int i = 1; i < 50; ++i) {
        if (way[i][0] == 0xff)
            continue;
        if (way[i][0] == x && way[i][1] == y && way[i][2] == z)
            return true;
    }
    return false;
}

/* 0x3c270: the score of the best next step from (cx, cy, cz) */
static int ahead(int tx, int ty, int tz, int cx, int cy, int cz, int unit)
{
    nearest(tx, ty, tz, cx, cy, cz, unit);
    int i = 0;
    for (; i < 10; ++i)
        if (!can_step(cx, cy, cz, cand[i].dir, cand[i].x, cand[i].y, cand[i].z, unit))
            break;
    return score[i < 10 ? i : 9];
}

/* 0x3aa90: the next step into cand[0]; 0, 1 none, 2 only steps passed */
static int next_step(int tx, int ty, int tz, int cx, int cy, int cz, int unit)
{
    nearest(tx, ty, tz, cx, cy, cz, unit);
    step_t list[10];
    int sc[10];
    memcpy(list, cand, sizeof(list));
    memcpy(sc, score, sizeof(sc));
    bool seen_passed = false;
    int r = 1;
    step_t best = list[0];
    for (int i = 0; i < 10; ++i) {
        const step_t *s = &list[i];
        if (s->x == -1 || s->y == -1 || s->z == -1)
            r = 1;
        else
            r = can_step(cx, cy, cz, s->dir, s->x, s->y, s->z, unit);
        if (r)
            continue;
        if (passed(s->x, s->y, s->z)) {
            r = 1;
            seen_passed = true;
            continue;
        }
        best = *s;
        if (i < 9 && sc[i] != 0) {
            const step_t *o = &list[i + 1];
            if (!(o->x == -1 || o->y == -1 || o->z == -1) &&
                !can_step(cx, cy, cz, o->dir, o->x, o->y, o->z, unit)) {
                const int a = ahead(tx, ty, tz, s->x, s->y, s->z, unit);
                const int b = ahead(tx, ty, tz, o->x, o->y, o->z, unit);
                if (a > b)
                    best = *o;
            }
        }
        break;
    }
    cand[0] = best;
    if (r == 1 && seen_passed)
        r = 2;
    return r;
}

/* the route: 0x9314c, 6 bytes a step (x, y, z, dir, time units, door) */
#define ROUTE_MAX 50
static uint8_t route[ROUTE_MAX + 1][6];
static int route_len; /* 0x8e7e2 */

static int dda_long, dda_short2, dda_long2, dda_err, dda_dist;
static int dda_s[2], dda_d[2]; /* straight and diagonal steps of (y, x) */

/* 0x2dd00: a line from (y0, x0) to (y1, x1) */
static void dda_init(int y0, int x0, int y1, int x1)
{
    int a = 0, b = 0, sa = 0, sb = 0;
    if (y0 < y1)
        a = y1 - y0, sa = 1;
    if (y0 > y1)
        a = y0 - y1, sa = -1;
    if (x1 > x0)
        b = x1 - x0, sb = 1;
    if (x0 > x1)
        b = x0 - x1, sb = -1;
    dda_s[0] = dda_s[1] = 0;
    dda_d[0] = sa;
    dda_d[1] = sb;
    int lo;
    if (a >= b) {
        dda_long = a;
        lo = b;
        dda_s[0] = sa;
    } else {
        dda_long = b;
        lo = a;
        dda_s[1] = sb;
    }
    dda_err = dda_long;
    dda_short2 = lo * 2;
    dda_dist = 0;
    dda_long2 = dda_long * 2;
}

/* 0x2ddd0 */
static void dda_step(int *y, int *x)
{
    int e = dda_err - dda_short2;
    if (e > 0) {
        *y += dda_s[0];
        *x += dda_s[1];
        dda_dist += 2;
    } else {
        e += dda_long2;
        *y += dda_d[0];
        *x += dda_d[1];
        dda_dist += 3;
    }
    dda_err = e;
}

/* 0x3ad60: the route on from (x, y, z) in a line to (ex, ey, ez); its time
 * units, 0 when it cannot be walked (nothing kept then) */
static int segment(int x, int y, int z, int ex, int ey, int ez, int unit)
{
    int n = route_len, sum = 0, f = 0;
    dda_init(y, x, ey, ex);
    if (y == ey && x == ex && z == ez)
        return 0;
    for (;;) {
        const int px = x, py = y, pz = z;
        f = 0;
        if (x == ex && y == ey && z != ez) {
            z += z < ez ? 1 : -1;
            if (z < 0 || z >= tc_h)
                return 0;
        } else {
            dda_step(&y, &x);
        }
        const int dir = tc_facing(px, py, x, y);
        if (can_step(px, py, pz, dir, x, y, z, unit))
            return 0;
        if (++n >= ROUTE_MAX)
            return 0;
        uint8_t *r = route[n];
        r[0] = (uint8_t)x;
        r[1] = (uint8_t)y;
        r[2] = (uint8_t)z;
        r[3] = (uint8_t)dir;
        r[4] = (uint8_t)g_cost;
        r[5] = (uint8_t)g_door;
        sum += g_cost;
        if (!g_level) {
            f = fall(px, py, pz, x, y, z, unit);
            z += f;
        }
        if (x == ex && y == ey && (z == ez || z - f == ez))
            break;
    }
    route_len = n;
    return sum;
}

/* 0x3a610: the route to (tx, ty, tz), its time units (0: none) */
static int find_route(int tx, int ty, int tz, int unit)
{
    const uint8_t *p = tc_unipos[unit];
    memset(way, 0xff, sizeof(way));
    way[0][0] = p[0];
    way[0][1] = p[1];
    way[0][2] = p[2];
    int last = 0, bz = 0, r = 0, i;
    for (i = 0; i < 50; ++i) {
        const uint8_t *w = way[last];
        r = next_step(tx, ty, tz, w[0], w[1], w[2] + bz, unit);
        if (r == 2) {
            if (last + 1 >= 50) {
                r = 1;
                break;
            }
            ++last;
            way[last][0] = p[0];
            way[last][1] = p[1];
            way[last][2] = p[2];
            bz = 0;
            continue;
        }
        if (r)
            break;
        if (last + 1 >= 50) {
            r = 1;
            break;
        }
        ++last;
        way[last][0] = (uint8_t)cand[0].x;
        way[last][1] = (uint8_t)cand[0].y;
        way[last][2] = (uint8_t)cand[0].z;
        way[last][3] = (uint8_t)cand[0].dir;
        if (!g_level)
            bz = fall(way[last - 1][0], way[last - 1][1], way[last - 1][2], cand[0].x, cand[0].y,
                      cand[0].z, unit);
        if (tx == cand[0].x && ty == cand[0].y && tz == cand[0].z + bz)
            break;
    }
    if (i >= 50 || r)
        return 0;
    /* the route from the way */
    route_len = 0;
    route[0][0] = p[0];
    route[0][1] = p[1];
    route[0][2] = p[2];
    int total = 0;
    bz = 0;
    for (;;) {
        const uint8_t *c = route[route_len];
        if (c[0] == tx && c[1] == ty && c[2] + bz == tz)
            break;
        int got = 0;
        for (int k = last; k >= 0 && !got; --k)
            got = segment(c[0], c[1], c[2] + bz, way[k][0], way[k][1], way[k][2], unit);
        if (!got)
            return 0;
        if (route_len >= ROUTE_MAX - 1)
            break;
        if (!g_level && route_len > 0) {
            const uint8_t *a = route[route_len - 1], *b = route[route_len];
            bz = fall(a[0], a[1], a[2], b[0], b[1], b[2], unit);
        }
        total += got;
    }
    return total;
}

/* ---- the walk ---- */

typedef struct {
    bool on;
    int unit, at, steps, sub, subs, mul;
    int tx, ty, tz;
    int fx, fx_count; /* the walk's effect (0x3d080), the pictures till a footstep */
    int8_t trail[20][4]; /* 0x8e734, 0x8e75c: X-COM's tiles walked and facings */
    int trail_n;         /* 0x8e7de */
} walk_t;
static walk_t wk;

bool tc_walking(void) { return wk.on; }

int tc_walk_why, tc_walk_keep;
bool (*tc_walk_ahead)(int x, int y, int z);
bool (*tc_walk_stop)(void);

static void move_unit(int unit, int x, int y, int z)
{
    const int n = (tc_unipos[unit][0xa] & 4) ? 4 : 1;
    static const int8_t ox[4] = {0, 0, 1, 1}, oy[4] = {0, 1, 0, 1};
    for (int q = 0; q < n && unit + q < TC_UNITS; ++q) {
        tc_unipos[unit + q][0] = (uint8_t)(x + ox[q]);
        tc_unipos[unit + q][1] = (uint8_t)(y + oy[q]);
        tc_unipos[unit + q][2] = (uint8_t)z;
    }
}

/* 0x39600's door (2): the crossed wall turned to its other one */
static void open_door(int ux, int uy, int uz, int nx, int ny)
{
    tc_sound(0xe); /* 0x39600: 0Ch + the door's kind */
    int x = ux, y = uy;
    if (ux < nx || uy < ny) /* the wall is the tile's further on */
        x = nx, y = ny;
    uint8_t *t = tile(uz, x, y);
    const int part = nx != ux ? 2 : 1;
    const uint8_t alt = mcd(t[part])[MCD_ALT];
    if (part == 1) {
        t[1] = 0;
        t[2] = alt;
    } else {
        t[2] = 0;
        t[1] = alt;
    }
}

/* 0x39600's UFO door (1): the door's pieces along its wall (up to 3)
 * slide open over 4 pictures (0x3f873), then turned to their open ones
 * (MCD 0x2e, marked open: 0x2f) */
tc_door_t tc_doors[3];
int tc_door_pic = -1;

static bool ufo_door(int x, int y, int z, int part)
{
    return on_map(x, y, z) && tile(z, x, y)[part] && mcd(tile(z, x, y)[part])[MCD_DOOR_UFO];
}

static void open_ufo_door(int ux, int uy, int uz, int nx, int ny)
{
    tc_sound(0xd);
    const int part = ny == uy ? 2 : 1;
    int x = ux, y = uy;
    if (ux < nx || uy < ny)
        x = nx, y = ny;
    if (tc_unipos[wk.unit][0xa] & 4) { /* a big unit: the piece beside */
        if (!ufo_door(x, y, uz, part)) {
            if (part == 1)
                ++y;
            else
                ++x;
        }
    }
    const int ax = part == 1 ? 1 : 0, ay = part == 1 ? 0 : 1; /* along the wall */
    int n = 0;
    tc_doors[n++] = (tc_door_t){x, y, uz, part};
    int dir = 0;
    if (ufo_door(x + ax, y + ay, uz, part))
        dir = 1;
    else if (ufo_door(x - ax, y - ay, uz, part))
        dir = -1;
    if (dir) {
        tc_doors[n++] = (tc_door_t){x + dir * ax, y + dir * ay, uz, part};
        int tx = x + 2 * dir * ax, ty = y + 2 * dir * ay;
        if (!ufo_door(tx, ty, uz, part))
            tx = x - dir * ax, ty = y - dir * ay;
        if (ufo_door(tx, ty, uz, part))
            tc_doors[n++] = (tc_door_t){tx, ty, uz, part};
    }
    for (int i = n; i < 3; ++i)
        tc_doors[i].part = 0;
    tc_uniref[tc_unit_ref[wk.unit]][0x78] &= ~1;
    gs_input in = {0};
    for (tc_door_pic = 0; tc_door_pic < 4 && plat_running(); ++tc_door_pic) {
        const uint32_t t0 = plat_ms();
        tc_draw_screen();
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 40);
    }
    tc_door_pic = -1;
    for (int i = 0; i < 3; ++i) {
        const tc_door_t *d = &tc_doors[i];
        if (!d->part)
            continue;
        uint8_t *t = tile(d->z, d->x, d->y);
        const int alt = tc_mcds[t[d->part]].rec[MCD_ALT];
        t[d->part] = (uint8_t)alt;
        if (alt && alt < tc_mcd_count)
            tc_mcds[alt].rec[0x2f] = 1;
        tc_doors[i].part = 0;
    }
}

/* 0x2bb80: the open UFO doors shut but where a big unit stands in them */
static bool big_in(int x, int y, int z)
{
    int n = 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || !(p[0xa] & 4) || (int8_t)p[2] != z || (int8_t)p[0] != x)
            continue;
        n += (int8_t)p[1] == y;
        n += (int8_t)p[1] == y - 1;
    }
    return n >= 2;
}

void tc_doors_close(void)
{
    for (int z = 0; z < tc_h; ++z)
        for (int x = 0; x < tc_w; ++x)
            for (int y = 0; y < tc_l; ++y) {
                uint8_t *t = tile(z, x, y);
                for (int part = 1; part <= 2; ++part) {
                    const int m = t[part];
                    if (m && m < tc_mcd_count && tc_mcds[m].rec[0x2f] == 1 && !big_in(x, y, z))
                        t[part] = tc_mcds[m].rec[MCD_ALT];
                }
            }
}

/* X-COM's walk on its turn: only the units seen at each step (0x49300),
 * the tiles from each tile walked at its end (0x392f0) */
static bool level_move(int u, bool down);

static bool xcom_walk(int u) { return tc_side == 0 && tc_unipos[u][9] == 0; }

static void walk_end(void)
{
    if (wk.unit >= 0)
        tc_uniref[tc_unit_ref[wk.unit]][0x78] &= ~1;
    wk.on = false;
    tc_light_units();
    if (wk.unit >= 0) {
        for (int i = 0; xcom_walk(wk.unit) && i < wk.trail_n; ++i) /* 0x489e0 */
            tc_sight_trail(wk.trail[i][0], wk.trail[i][1], wk.trail[i][2], wk.trail[i][3]);
        if (tc_unipos[wk.unit][0xa] & 2)
            tc_sight(wk.unit);
    }
}

/* 0x283d0 */
static bool in_view(int x, int y)
{
    const int s = x + y, c = tc_cam_x + tc_cam_y, d = tc_cam_y - tc_cam_x;
    return s >= c && s < c + 0x16 && y - x <= d + 2 && y - x > d - 0x15;
}

/* the next step of the route begun, false at the walk's end */
static bool step_begin(void)
{
    const int u = wk.unit;
    uint8_t *p = tc_unipos[u], *ref = tc_uniref[tc_unit_ref[u]];
    const int ux = (int8_t)p[0], uy = (int8_t)p[1], uz = (int8_t)p[2];
    if ((p[9] == 0 && wk.steps >= 20) || wk.at > route_len)
        return false;
    if (ux == wk.tx && uy == wk.ty && uz == wk.tz)
        return false;
    const uint8_t *e = route[wk.at];
    const int nx = e[0], ny = e[1], nz = e[2], dir = e[3];
    if (abs(nx - ux) > 1 || abs(ny - uy) > 1) {
        tc_walk_why = 5;
        return false;
    }
    if (tc_walk_ahead && !tc_walk_ahead(nx, ny, nz)) { /* 0x16aa3 */
        tc_walk_why = 3;
        return false;
    }
    if (ref[0x78] & 0x40) { /* standing first */
        if (ref[0xc] < 8) {
            tc_message(1);
            return false;
        }
        ref[0x78] &= ~0x40;
        ref[0xc] = (uint8_t)(ref[0xc] - 8);
    }
    /* 0x38a25: onto no floor (but flying lower than 16): a unit on the tile
     * below it (a big unit's four, as the original's at the level the route
     * holds) stops the walk */
    if ((!(ref[0x78] & 2) || (int8_t)ref[0x2f] >= 16) && uz + 1 < tc_h &&
        mcd(tile(uz, nx, ny)[0])[0x20]) {
        static const int8_t part[4][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
        const int n = (p[0xa] & 4) ? 4 : 1;
        for (int k = 0; k < n; ++k)
            if (occupied(nx + part[k][0], ny + part[k][1], (k ? nz : uz) + 1, u)) {
                tc_walk_why = 5;
                return false;
            }
    }
    if (can_step(ux, uy, uz, dir, nx, ny, nz, u)) {
        tc_walk_why = 5;
        return false;
    }
    const int door = g_door;
    if (ref[0xc] < g_cost + tc_walk_keep) { /* 0x16aea */
        tc_walk_why = 1;
        if (tc_walk_keep || tc_walk_ahead)
            return false;
    }
    if (nx != ux || ny != uy) {
        if (!tc_spend(ref, g_cost)) {
            tc_walk_why = 1;
            return false;
        }
    } else if (ref[0xc] < 8) {
        tc_message(1);
        return false;
    }
    if (wk.steps == 0) { /* turned free to the first step's facing */
        const int before = tc_spotted_new;
        tc_turn_free(u, dir);
        if (tc_spotted_new != before) {
            tc_walk_why = 4;
            return false;
        }
    }
    if (door == 2)
        open_door(ux, uy, uz, nx, ny);
    if (door == 1)
        open_ufo_door(ux, uy, uz, nx, ny);
    too_high(nx, ny, nz, (int8_t)ref[0x2f]);
    if (wk.trail_n < 20) {
        int8_t *t = wk.trail[wk.trail_n++];
        t[0] = (int8_t)nx, t[1] = (int8_t)ny, t[2] = (int8_t)nz;
        t[3] = (int8_t)((nx == ux && ny == uy) ? ref[0xa] & 7 : dir);
    }
    if (nx == ux && ny == uy) { /* a level up or down: 0x2a230, 0x29c90 (0x3917c) */
        if (!level_move(u, nz > uz)) {
            tc_walk_why = 5;
            return false;
        }
        tc_view_on(nx, ny, nz);
        wk.subs = 0;
        return true;
    }
    ref[0xa] = (uint8_t)dir;
    wk.sub = 0;
    /* 0x3d080: animated only when it is in view, from and to (0x283d0), an
     * alien seen by X-COM */
    if (in_view(ux, uy) && in_view(nx, ny) && (p[9] == 0 || (p[0xa] & 1))) {
        ref[0x78] |= 1;
        wk.subs = (dir & 1) ? 16 : 8;
        wk.mul = 1;
        /* 0x3d347: its own effect at the step's start, else footsteps */
        wk.fx = tc_walk_sound(u);
        wk.fx_count = 1;
        if (wk.fx)
            tc_sound(wk.fx);
        if ((p[0xa] & 4) && ref[0] != 3) { /* a big unit but a tank: twice the strides */
            wk.subs /= 2;
            wk.mul = 2;
        }
        tc_cam_z = uz;
    } else {
        wk.subs = 1;
        wk.sub = 1;
    }
    return true;
}

/* the step's end (0x391cb): seen moving by the scanner, the proximity
 * grenades, what the unit sees, the other side's reactions */
static bool after_step(int u, int x, int y, int z)
{
    uint8_t *p = tc_unipos[u], *ref = tc_uniref[tc_unit_ref[u]];
    ref[0x3e] = (uint8_t)(ref[0x3e] + ref[0x3d]); /* 0x391d0: seen moving by the scanner */
    tc_mines(x, y, z); /* 0x35450 */
    if (!(p[0xa] & 2))
        return false;
    const int before = tc_spotted_new;
    if (xcom_walk(u))
        tc_sight_units(u); /* 0x39246 */
    else
        tc_sight(u);
    if (p[9] == 0 || (p[0xa] & 1))
        tc_cam_z = z;
    if (tc_spotted_new != before) {
        tc_walk_why = 4;
        return false;
    }
    /* 0x171d6: the other side's reaction, the unit shown while one sees it */
    tc_react_seen = false;
    const bool reacted = tc_react(u);
    if (tc_side && p[9] == tc_side && !tc_react_seen)
        p[0xa] &= ~1;
    if (!tc_uniref[tc_unit_ref[u]][0xd] || !(p[0xa] & 2)) {
        tc_walk_why = 6;
        return false;
    }
    if (reacted)
        tc_walk_why = 4;
    if (!reacted && tc_walk_stop && tc_walk_stop()) { /* 0x1728c: 0x1e290 */
        tc_walk_why = 4;
        return false;
    }
    return !reacted; /* 0x39255 */
}

/* the step done: the unit on its new tile */
static bool step_end(void)
{
    const int u = wk.unit;
    uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    const uint8_t *e = route[wk.at];
    int z = e[2];
    ref[0x78] &= ~1;
    move_unit(u, e[0], e[1], z);
    ref[0x2f] = (uint8_t)g_tlevel;
    /* 0x3a4b0: up a level from a high stair */
    if ((int8_t)ref[0x2f] <= -16 && z > 0) {
        const uint8_t *a = tile(z - 1, e[0], e[1]);
        const uint8_t *m = (a[0] && a[3]) ? mcd(a[3]) : mcd(a[0]);
        if (!m[0x20] || (int8_t)ref[0x2f] == -24) {
            ref[0x2f] = (uint8_t)((int8_t)ref[0x2f] + 24);
            --z;
            move_unit(u, e[0], e[1], z);
        }
    }
    /* 0x39f40: falling where there is no floor */
    if (!(ref[0x78] & 2)) {
        while (z + 1 < tc_h && mcd(tile(z, e[0], e[1])[0])[0x20] &&
               (int8_t)top(tile(z, e[0], e[1]))[0x30] != -24) {
            ++z;
            ref[0x2f] = 0;
        }
        move_unit(u, e[0], e[1], z);
    }
    wk.at++;
    wk.steps++;
    return after_step(u, e[0], e[1], z);
}

/* ---- a level up or down (the panel's buttons, 0x2a230, 0x29c90) ---- */

/* 0x3cf70: a wall the unit's kind of movement cannot pass on the east and
 * south sides of (x, y, z) or the walls of the tile south-east of it */
static bool walls_shut(int x, int y, int z, int mt)
{
    static const int8_t at[4][3] = {{1, 0, 2}, {0, 1, 1}, {1, 1, 1}, {1, 1, 2}};
    for (int k = 0; k < 4; ++k) {
        const int ax = x + at[k][0], ay = y + at[k][1];
        if (!on_map(ax, ay, z))
            continue;
        const int m = tile(z, ax, ay)[at[k][2]];
        if (m && mcd(m)[0x27 + mt] == 0xff)
            return true;
    }
    return false;
}

/* 0x3a1f0: the unit's height on its tile turned a pixel at a time to h,
 * the view on its level, while it is on the screen */
static void height_to(int u, int h)
{
    uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    const uint8_t *p = tc_unipos[u];
    int cur = (int8_t)ref[0x2f];
    if (cur == h || !in_view((int8_t)p[0], (int8_t)p[1]) || (p[9] != 0 && !(p[0xa] & 1)))
        return;
    ref[0x78] &= ~1;
    tc_cam_z = (int8_t)p[2];
    const int step = cur > h ? -1 : 1;
    while (cur != h && plat_running()) {
        cur += step;
        ref[0x2f] = (uint8_t)cur;
        tc_draw_screen();
        gs_input in = {0};
        const uint32_t t0 = plat_ms();
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 14);
    }
    ref[0x2f] = (uint8_t)h;
}

/* the unit's tiles (a big one's four) all with the floor's flag f at the
 * level dz on */
static bool all_floors(int u, int dz, int f)
{
    const int n = (tc_unipos[u][0xa] & 4) ? 4 : 1;
    for (int k = 0; k < n; ++k) {
        const uint8_t *q = tc_unipos[u + k];
        const int x = (int8_t)q[0], y = (int8_t)q[1], z = (int8_t)q[2] + dz;
        if (!on_map(x, y, z) || !mcd(tile(z, x, y)[0])[f])
            return false;
    }
    return true;
}

/* the unit a level up (z - 1) or down by a lift (MCD 0x22 on both levels),
 * up flying (armour's UNIREF 0x78 bit 1, not kneeling) through no floor
 * (0x20) above, down from no floor to a tile its kind of movement may
 * enter; 8 time units (message 1 without them); not onto a unit, nor
 * where 0x3cf70 finds a wall shut; its height turned (0x3a1f0) */
static bool level_move(int u, bool down)
{
    uint8_t *p = tc_unipos[u], *ref = tc_uniref[tc_unit_ref[u]];
    const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
    const int dz = down ? 1 : -1, nz = z + dz;
    if (down && nz >= tc_h)
        return false;
    if (ref[0xc] < 8) {
        tc_message(1);
        return false;
    }
    const bool big = (p[0xa] & 4) != 0;
    bool ok;
    if (big)
        ok = all_floors(u, 0, 0x22) && (down || z > 0) && all_floors(u, dz, 0x22);
    else
        ok = mcd(tile(z, x, y)[0])[0x22] && nz >= 0 && mcd(tile(nz, x, y)[0])[0x22];
    if (!ok && !down && (ref[0x78] & 2) && !(ref[0x78] & 0x40) && z > 0)
        ok = all_floors(u, -1, 0x20);
    if (!ok && down) {
        ok = all_floors(u, 0, 0x20);
        const int n = big ? 4 : 1;
        for (int k = 0; k < n && ok; ++k) {
            const uint8_t *q = tc_unipos[u + k];
            const int qx = (int8_t)q[0], qy = (int8_t)q[1], qz = (int8_t)q[2] + 1;
            ok = on_map(qx, qy, qz) && top(tile(qz, qx, qy))[0x27 + ref[0xb]] != 0xff;
        }
    }
    if (!ok)
        return false;
    const int n = big ? 4 : 1;
    for (int k = 0; k < n && ok; ++k) {
        const uint8_t *q = tc_unipos[u + k];
        ok = !occupied((int8_t)q[0], (int8_t)q[1], (int8_t)q[2] + dz, u);
    }
    if (!ok || walls_shut(x, y, nz, ref[0xb]))
        return false;
    if (u == tc_selected && (tc_state == 3 || tc_state == 5 || tc_state == 7)) {
        tc_state = 1;
        tc_cursor_mode = 0;
    }
    if (down) {
        const int h = (int8_t)top(tile(nz, x, y))[0x30];
        height_to(u, h < -8 ? h + 24 : 16);
    } else {
        height_to(u, -16);
    }
    for (int k = 0; k < n; ++k)
        tc_unipos[u + k][2] = (uint8_t)((int8_t)tc_unipos[u + k][2] + dz);
    ref[0x2f] = (uint8_t)(down ? -2 : 2);
    const uint8_t *t = tile(nz, x, y), *m = top(t);
    if (down && (int8_t)m[0x30] <= -2)
        tc_cam_z = nz;
    else
        height_to(u, (int8_t)m[0x30]);
    if (down) {
        if (!mcd(t[0])[0x20])
            ref[0x78] &= ~4;
        ref[0x2f] = m[0x30];
    } else {
        if (mcd(t[0])[0x20])
            ref[0x78] |= 4;
        ref[0x2f] = mcd(t[0])[0x30];
    }
    ref[0xc] = (uint8_t)(ref[0xc] - 8);
    tc_light_units();
    tc_sight(u);
    tc_react(u);
    if (u == tc_selected && (!ref[0xd] || !(p[0xa] & 2))) {
        tc_state = 0;
        tc_cursor_mode = 0;
    }
    return true;
}

void tc_unit_level(bool down)
{
    if (tc_selected < 0 || tc_firing())
        return;
    if (tc_state != 1 && tc_state != 3 && tc_state != 5 && tc_state != 7 && tc_state != 17)
        return;
    level_move(tc_selected, down);
}

/* 0x29a40's: a free tile next to (x, y, z) the unit could step to */
bool tc_free_near(int unit, int x, int y, int z, int *nx, int *ny)
{
    neighbours(x, y, z);
    for (int i = 0; i < 8; ++i)
        if (cand[i].x >= 0 && cand[i].y >= 0 &&
            !can_step(x, y, z, cand[i].dir, cand[i].x, cand[i].y, cand[i].z, unit)) {
            *nx = cand[i].x, *ny = cand[i].y;
            return true;
        }
    return false;
}

/* 0x3a610's for the aliens: the cost of the way to (x, y, z), 0 none; its
 * first step */
int tc_route_cost(int unit, int x, int y, int z)
{
    if (unit < 0 || !on_map(x, y, z))
        return 0;
    g_level = z == (int8_t)tc_unipos[unit][2];
    return find_route(x, y, z, unit);
}

void tc_route_first(int *x, int *y, int *z)
{
    const uint8_t *e = route[route_len > 0 ? 1 : 0];
    *x = e[0], *y = e[1], *z = e[2];
}

/* 0x164e0: after a route not found, of the way it went (0x92ff4) the first
 * place beside the target (0x281a0's eighth round it, 0x28060) not the
 * unit's own, with no wall between it and the target (0x3b160); for a big
 * unit one of whose tiles comes within 4 of it. False when none */
bool tc_way_beside(int unit, int tx, int ty, int tz, int *bx, int *by)
{
    static const int8_t round8[8][2] = {{-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}};
    const uint8_t *p = tc_unipos[unit];
    const bool big = (p[0xa] & 4) != 0;
    const uint8_t *ref = tc_uniref[tc_unit_ref[unit]];
    const int mt = ref[0xb] < 3 ? ref[0xb] : 0;
    for (int i = 0; i < 50 && way[i][0] != 0xff; ++i) {
        const int wx = way[i][0], wy = way[i][1], wz = way[i][2];
        if (wz != tz)
            continue;
        for (int k = 0; k < 8; ++k) {
            const int nx = tx + round8[k][0], ny = ty + round8[k][1];
            if (nx >= tc_w || ny >= tc_l || wx != nx || wy != ny)
                continue;
            if (wx == (int8_t)p[0] && wy == (int8_t)p[1] && wz == (int8_t)p[2])
                continue;
            if (!walls(nx, ny, tz, tx, ty, tc_facing(nx, ny, tx, ty), mt)) {
                *bx = nx, *by = ny;
                return true;
            }
        }
        if (big && (tc_distance(tx, ty, wx + 1, wy) < 4 || tc_distance(tx, ty, wx, wy + 1) < 4 ||
                    tc_distance(tx, ty, wx + 1, wy + 1) < 4)) {
            *bx = wx, *by = wy;
            return true;
        }
    }
    return false;
}

/* the route's place i (0 the unit's own) after tc_route_cost; false past it */
bool tc_route_at(int i, int *x, int *y, int *z)
{
    if (i < 0 || i > route_len)
        return false;
    *x = route[i][0], *y = route[i][1], *z = route[i][2];
    return true;
}

/* the click: the walk begun when there is a way */
bool tc_walk_to(int unit, int tx, int ty, int tz)
{
    if (unit < 0 || !on_map(tx, ty, tz))
        return false;
    const uint8_t *p = tc_unipos[unit];
    g_level = tz == (int8_t)p[2];
    if (!find_route(tx, ty, tz, unit))
        return false;
    wk = (walk_t){.on = true, .unit = unit, .at = 1, .tx = tx, .ty = ty, .tz = tz};
    if (!step_begin()) {
        walk_end();
        return true;
    }
    return true;
}

/* a frame of the walk: the unit drawn on its way (0x3d080) */
void tc_walk_frame(void)
{
    if (!wk.on)
        return;
    if (wk.subs == 0 || wk.sub >= wk.subs) {
        if (wk.subs && !step_end()) {
            walk_end();
            return;
        }
        if (!wk.subs) { /* a level's step */
            const uint8_t *e = route[wk.at];
            wk.at++;
            wk.steps++;
            if (!after_step(wk.unit, e[0], e[1], e[2])) {
                walk_end();
                return;
            }
        }
        if (!step_begin()) {
            walk_end();
            return;
        }
    }
    wk.sub++;
    if (wk.subs > 1 && !wk.fx && --wk.fx_count == 0) { /* 0x3d5fb */
        tc_sound(0);
        wk.fx_count = 3;
    }
}

/* the walking unit over the map, wk.sub of its steps on its way */
void tc_walk_draw(void)
{
    if (!wk.on || !wk.subs || !(tc_uniref[tc_unit_ref[wk.unit]][0x78] & 1))
        return;
    static const int8_t dy8[8] = {-1, 0, 1, 1, 1, 0, -1, -1}; /* 0x739b4 */
    static const int8_t dx8[8] = {2, 2, 2, 0, -2, -2, -2, 0}; /* 0x739c4 */
    const int u = wk.unit;
    uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    const int big = wk.mul == 2;
    const int dir = ref[0xa] & 7, phase = (wk.sub - 1) % (big ? 4 : 8) + 1;
    const int rise = g_height * wk.sub / wk.subs; /* 0x3d561 */
    const int n = (tc_unipos[u][0xa] & 4) ? 4 : 1;
    for (int q = 0; q < n; ++q) {
        const uint8_t *p = tc_unipos[u + q];
        const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
        const int dx = x - tc_cam_x, dy = y - tc_cam_y;
        const int sx = 288 - 16 * dx + 16 * dy + dx8[dir] * wk.sub * wk.mul + tc_scroll_ox;
        const int sy = -32 + 8 * (dx + dy) + (z - tc_cam_z) * 24 + (int8_t)ref[0x2f] + rise + dy8[dir] * wk.sub * wk.mul +
                         tc_scroll_oy;
        const int i = (z * tc_w + x) * tc_l + y;
        const int shade = tc_light[i] < tc_light2[i] ? tc_light[i] : tc_light2[i];
        tc_unit_draw(ref, sy, sx, phase, shade, q);
    }
}

