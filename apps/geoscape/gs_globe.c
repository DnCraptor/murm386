/*
 * Native GEOSCAPE: the globe.
 *
 * GEODATA/WORLD.DAT: polygons of 10 int16 (4 points of longitude/latitude in
 * 1/8 degree, a triangle when the 4th longitude is -1; the texture; 0).
 * GEOGRAPH/TEXTURE.DAT: 39 textures of 32x32, 13 terrains at 3 zoom levels,
 * tiled in screen space. An orthographic projection on the game's own Q10
 * sine/cosine tables; the day and night as the original's (below).
 */
#include "gs.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define OCEAN_COLOR 192 /* palette block 12: the ocean's 32 shades */
#define TEXTURES_PER_ZOOM 13

typedef struct {
    int16_t lon[4], lat[4];
    uint8_t points, texture;
} polygon;

static polygon *polys;
static int poly_count;
static uint8_t *textures;

bool gs_globe_load(void)
{
    size_t size = 0;
    int16_t *w = gs_load_file("GEODATA/WORLD.DAT", &size);
    textures = gs_load_file("GEOGRAPH/TEXTURE.DAT", NULL);
    if (!w || !textures)
        return false;
    poly_count = (int)(size / 20);
    polys = malloc(sizeof(*polys) * (size_t)poly_count);
    if (!polys)
        return false;
    for (int i = 0; i < poly_count; ++i) {
        const int16_t *v = w + i * 10;
        polygon *p = &polys[i];
        p->points = v[6] == -1 ? 3 : 4;
        for (int j = 0; j < p->points; ++j) {
            p->lon[j] = v[2 * j];
            p->lat[j] = v[2 * j + 1];
        }
        p->texture = (uint8_t)v[8];
    }
    free(w);
    return true;
}

int gs_globe_radius(int zoom)
{
    static const int16_t radii[6] = {90, 120, 180, 270, 450, 720};
    return radii[zoom < 0 ? 0 : zoom > 5 ? 5 : zoom];
}

/*
 * The original's polygons, drawn and hit as its code does them.
 *
 * Its projection (0x2c4b0, 0x2bba0): turned by rot, tilted by tilt, each
 * product shifted down on its own; a point is seen when
 * cos(tilt) cos(lat) cos(lon) >= sin(tilt) sin(lat) 1024.
 *
 * Its edges (0x2bdd0, 0x2bf00): Bresenham's, a straight step along the
 * longer axis while the error stays above 0, else a diagonal one.
 */
typedef struct {
    int rot, tilt, r, cx, cy;
} view;

static bool org_project(const view *v, int lon, int lat, int *x, int *y)
{
    int l = lon + v->rot;
    if (l > 2880)
        l -= 2880;
    int32_t a, b; /* cos and sin of the latitude, as the original takes them */
    if (lat >= 0) {
        a = gs_cos[lat];
        b = gs_sin[lat];
    } else {
        a = gs_sin[720 + lat];
        b = -gs_sin[-lat];
    }
    const int32_t ct = gs_cos[v->tilt], st = gs_sin[v->tilt];
    const int32_t cl = gs_cos[l], sl = gs_sin[l];
    *x = v->cx + (int16_t)((a * sl * v->r) >> 20);
    *y = v->cy + (int16_t)(((ct * b * v->r) >> 20) + ((((cl * st) >> 10) * a * v->r) >> 20));
    return ct * a * cl >= (st * b) << 10;
}

typedef struct {
    int err, minor2, major2, sx, sy, straight_x, straight_y;
} edge;

static void edge_init(edge *e, int x0, int y0, int x1, int y1)
{
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    e->sx = x1 > x0 ? 1 : x1 < x0 ? -1 : 0;
    e->sy = y1 > y0 ? 1 : y1 < y0 ? -1 : 0;
    e->straight_x = e->straight_y = 0;
    int major, minor;
    if (dy <= dx) {
        major = dx, minor = dy;
        e->straight_x = e->sx;
    } else {
        major = dy, minor = dx;
        e->straight_y = e->sy;
    }
    e->err = major;
    e->minor2 = 2 * minor;
    e->major2 = 2 * major;
}

/* one step; true when it went down a row */
static bool edge_move(edge *e, int *x, int *y)
{
    e->err -= e->minor2;
    if (e->err > 0) {
        *x += e->straight_x;
        *y += e->straight_y;
        return e->straight_y == 1;
    }
    e->err += e->major2;
    *x += e->sx;
    *y += e->sy;
    return e->sy == 1;
}

/* the polygon's topmost corner (the first of them), and whether any of it
 * lies within the rectangle 0..w-1 x 0..199 */
static int top_corner(const int *px, const int *py, int n, int w, bool *inside)
{
    int top = 0, xmin = px[0], xmax = px[0], ymin = py[0], ymax = py[0];
    for (int i = 1; i < n; ++i) {
        if (py[i] < py[top])
            top = i;
        if (px[i] < xmin) xmin = px[i];
        if (px[i] > xmax) xmax = px[i];
        if (py[i] < ymin) ymin = py[i];
        if (py[i] > ymax) ymax = py[i];
    }
    *inside = ymax >= 0 && ymin < GS_H && xmax >= 0 && xmin < w;
    return top;
}

/* a step down the side; on a side that never goes down, which the
 * original would follow for ever, none */
static bool edge_step(edge *e, int *x, int *y)
{
    return e->sy != 1 || edge_move(e, x, y);
}

/*
 * 0x3bac0: from the top corner down both sides, the left one backwards
 * through the corners; each row from the furthest x either side reached
 * in it, clipped to 0..255; the texture tiled by the screen's x and y,
 * the shade added.
 */
static void fill_poly(uint8_t *fb, const int *px, const int *py, int n, const uint8_t *tex,
                      int shade)
{
    bool inside;
    const int top = top_corner(px, py, n, GS_GLOBE_W, &inside);
    if (!inside)
        return;
    int prev = (top ? top : n) - 1, next = top == n - 1 ? 0 : top + 1;
    int xl = px[top], yl = py[top], xr = px[top], yr = py[top];
    edge le, re;
    edge_init(&le, xr, yl, px[prev], py[prev]);
    edge_init(&re, xr, yr, px[next], py[next]);
    int count = n;
    if (py[prev] == py[top]) {
        xl = px[prev];
        yl = py[prev];
        prev = prev ? prev - 1 : n - 1;
        --count;
        edge_init(&le, xl, yl, px[prev], py[prev]);
    } else if (py[next] == py[top]) {
        yr = py[next];
        xr = px[next];
        next = next == n - 1 ? 0 : next + 1;
        --count;
        edge_init(&re, xr, yr, px[next], py[next]);
    }
    /* which side is the left one (0x3bdae) */
    const bool left_min = (xl - px[prev]) * (yr - py[next]) < (xr - px[next]) * (yl - py[prev]);
    while (count) {
        const int row = yl;
        int lo, hi;
        if (left_min)
            hi = xr, lo = xl;
        else
            lo = xr, hi = xl;
        while (yl >= py[prev] && --count > 0) {
            xl = px[prev];
            prev = prev ? prev - 1 : n - 1;
            edge_init(&le, xl, yl, px[prev], py[prev]);
        }
        while (py[next] <= yr && count > 0 && --count > 0) {
            xr = px[next];
            next = next == n - 1 ? 0 : next + 1;
            edge_init(&re, xr, yr, px[next], py[next]);
        }
        if (count > 0) {
            do {
                if (left_min) {
                    if (xl < lo) lo = xl;
                } else if (xl > hi) {
                    hi = xl;
                }
            } while (!edge_step(&le, &xl, &yl));
            do {
                if (!left_min) {
                    if (xr < lo) lo = xr;
                } else if (xr > hi) {
                    hi = xr;
                }
            } while (!edge_step(&re, &xr, &yr));
        }
        if (row >= 0 && ((lo >= 0 && lo < GS_GLOBE_W) || (hi >= 0 && hi < GS_GLOBE_W))) {
            int a = lo, b = hi;
            if (a > b) {
                a = hi;
                b = lo;
            }
            if (a < 0)
                a = 0;
            if (b > GS_GLOBE_W - 1)
                b = GS_GLOBE_W - 1;
            const uint8_t *trow = tex + (row & 31) * 32;
            uint8_t *dst = fb + row * GS_W;
            for (int x = a; x <= b; ++x)
                dst[x] = (uint8_t)(trow[x & 31] + shade);
        }
        if (yl > GS_H - 1 || count <= 0)
            break;
    }
}

/*
 * 0x42010: whether the original's hit test finds (tx, ty) in the polygon:
 * the rows walked as the drawing walks them, the point within a row's
 * ends (clipped to 0..319, a row with neither end within 1..319 passed
 * over), then every edge walked, the point hit on an edge's row when its
 * x is the edge's last corner's (as the original compares it).
 */
static bool poly_hit(const int *px, const int *py, int n, int tx, int ty)
{
    bool hit = false, inside;
    const int top = top_corner(px, py, n, GS_W, &inside);
    if (inside) {
        int prev = (top ? top : n) - 1, next = top == n - 1 ? 0 : top + 1;
        int xl = px[top], yl = py[top], xr = px[top], yr = py[top];
        edge le, re;
        edge_init(&le, xl, yl, px[prev], py[prev]);
        edge_init(&re, xl, yr, px[next], py[next]);
        int count = n;
        if (py[prev] == py[top]) {
            xl = px[prev];
            yl = py[prev];
            prev = prev ? prev - 1 : n - 1;
            edge_init(&le, xl, yl, px[prev], py[prev]);
            --count;
        } else if (py[next] == py[top]) {
            yr = py[next];
            xr = px[next];
            next = next == n - 1 ? 0 : next + 1;
            edge_init(&re, xr, yr, px[next], py[next]);
            --count;
        }
        while (count && yl <= GS_H - 1) {
            if (yl == ty && ((xr > 0 && xr < GS_W) || (xl > 0 && xl < GS_W))) {
                int a = xl < xr ? xl : xr, b = xl < xr ? xr : xl;
                if (a < 0)
                    a = 0;
                if (b > GS_W - 1)
                    b = GS_W - 1;
                if (a <= tx && tx <= b)
                    hit = true;
            }
            while (yl >= py[prev] && --count > 0) {
                xl = px[prev];
                prev = prev ? prev - 1 : n - 1;
                edge_init(&le, xl, yl, px[prev], py[prev]);
            }
            while (count > 0 && yr >= py[next] && --count > 0) {
                xr = px[next];
                next = next == n - 1 ? 0 : next + 1;
                edge_init(&re, xr, yr, px[next], py[next]);
            }
            if (count <= 0)
                break;
            while (!edge_step(&le, &xl, &yl))
                ;
            while (!edge_step(&re, &xr, &yr))
                ;
        }
    }
    for (int i = 0; i < n; ++i) {
        const int j = i + 1 == n ? 0 : i + 1;
        int x = px[i], y = py[i];
        edge e;
        edge_init(&e, x, y, px[j], py[j]);
        while (x != px[j] || y != py[j]) {
            if (y == ty && px[j] == tx)
                hit = true;
            edge_move(&e, &x, &y);
        }
    }
    return hit;
}

/* 0x2c0d0's corners: projected; all hidden, or some hidden at a radius of
 * 180 and more, none; else the hidden ones out to the rim, diagonally */
static int corners(const view *v, const polygon *p, int *px, int *py)
{
    bool hidden[4], all_seen = true, all_hidden = true;
    for (int j = 0; j < p->points; ++j) {
        hidden[j] = !org_project(v, p->lon[j], p->lat[j], &px[j], &py[j]);
        all_seen &= !hidden[j];
        all_hidden &= hidden[j];
    }
    if (all_seen)
        return p->points;
    if (all_hidden || v->r >= 180)
        return 0;
    const int r2 = (int16_t)(v->r * v->r);
    for (int j = 0; j < p->points; ++j) {
        if (!hidden[j])
            continue;
        const int sx = px[j] < v->cx ? -1 : 1, sy = py[j] < v->cy ? -1 : 1;
        int dx = px[j] - v->cx, dy = py[j] - v->cy;
        while (dx * dx + dy * dy < r2)
            dx += sx, dy += sy;
        px[j] = v->cx + dx;
        py[j] = v->cy + dy;
    }
    return p->points;
}

/*
 * Day and night as the original's globe has them (0x29800):
 * - the sea first (0x2c990, 0x3c300), line by line across the disk: 32
 *   colours from C0h (day) to DFh (night), a step every radius/90 pixels
 *   from where the line crosses the terminator, 15 steps to each side
 *   (towards the night from CFh up when the line goes from night into the
 *   day, from D0h when from the day into the night; towards the day down
 *   from them), then all day or all night. The lines (0x2cd50): rows when
 *   the terminator's 20 points (its meridian 90 degrees either side of
 *   the sun, 18 degrees apart) seen on the globe stand taller than wide,
 *   else columns; with the sun right before or behind the globe's centre
 *   rows with the rim as the terminator (D0h at both ends of a row, the
 *   day's or the night's colour 15 steps in);
 * - then each polygon (0x2c0d0) flat, its texture plus a shade 0..8
 *   (0x3d330) by how far its middle is from the sun's longitude (under
 *   62.5 degrees 0, then 75, 82.5, 88.75, 91.25, 97.5, 105, 117.5, beyond
 *   8), drawn 1 nearer to 4 for each of 60, 75 and 85 degrees of
 *   latitude passed; a polygon partly behind the globe drawn with its
 *   hidden corners pushed out to the rim below radius 180, left out from
 *   there.
 * The sun over the equator at the longitude where it is noon (0x2c5c0).
 * The original draws the terminator as the line through its 20 points;
 * here each pixel's side of the great circle itself.
 */
static int sun_longitude(const gs_time *t)
{
    int sun = 0x5a0 - t->hour * 120 - t->minute * 2 - (t->second > 30);
    while (sun < 0)
        sun += 2880;
    return sun;
}

/* a pixel's colour at k pixels from the terminator: night_first, the line
 * goes from the night into the day there */
static uint8_t sea_shade(bool lit, bool night_first, int k, int step)
{
    if (k >= 15 * step)
        return lit ? 0xc0 : 0xdf;
    const int base = night_first ? 0xcf : 0xd0;
    return (uint8_t)(lit ? base - k / step : base + k / step);
}

static void sea(const gs_globe *g, const gs_time *t, uint8_t *fb)
{
    const int sun = sun_longitude(t);
    const int d = gs_wrap(sun - g->cen_lon);
    const int clat = gs_wrap(g->cen_lat);
    const int32_t sx = gs_sin[d];
    const int32_t sy = -(gs_sin[clat] * gs_cos[d] >> 10);
    const int32_t sz = gs_cos[clat] * gs_cos[d] >> 10;
    const int r = g->radius, step = r / 90 > 0 ? r / 90 : 1;

    /* the lines' way (0x2cd50) */
    int mode;
    bool rim_night = false;
    if ((gs_cos[clat] == 1024 || gs_cos[clat] == -1024) &&
        (gs_cos[d] == 1024 || gs_cos[d] == -1024)) {
        mode = 2;
        rim_night = gs_cos[clat] * gs_cos[d] < 0; /* the sun behind */
    } else {
        const view v = {gs_wrap(-g->cen_lon), gs_wrap(-g->cen_lat), r, 0, 0};
        int xmin = r, xmax = -r, ymin = r, ymax = -r;
        int lon = sun + 720;
        for (int half = 0; half < 2; ++half) {
            if (lon > 2880)
                lon -= 2880;
            for (int i = 0; i < (half ? 9 : 11); ++i) {
                const int lat = half ? 576 - i * 144 : -720 + i * 144;
                int x, y;
                if (!org_project(&v, lon, lat, &x, &y))
                    continue;
                if (x > xmax) xmax = x;
                if (x < xmin) xmin = x;
                if (y > ymax) ymax = y;
                if (y < ymin) ymin = y;
            }
            lon += 1440;
        }
        mode = ymax - ymin > xmax - xmin ? 1 : 0;
    }

    static int8_t lit[GS_W];
    for (int a = -r; a <= r; ++a) {
        /* the line: a row (modes 1, 2) or a column (mode 0) a off the centre */
        const int pa = (mode ? g->cen_y : g->cen_x) + a;
        if (pa < 0 || pa >= (mode ? GS_H : GS_GLOBE_W))
            continue;
        const int half_len = gs_isqrt((uint32_t)(r * r - a * a));
        const int start = (mode ? g->cen_x : g->cen_y) - half_len;
        const int end = (mode ? g->cen_x : g->cen_y) + half_len + 1;
        const int limit = mode ? GS_GLOBE_W : GS_H;
        const int b0 = start < 0 ? 0 : start, b1 = end > limit ? limit : end;
        if (b0 >= b1)
            continue;
        int cross[4], n = 0;
        if (mode != 2) {
            for (int b = b0; b < b1; ++b) {
                const int px = mode ? b : pa, py = mode ? pa : b;
                const int32_t ex = (int32_t)(px - g->cen_x) * 1024 / r;
                const int32_t ey = (int32_t)(py - g->cen_y) * 1024 / r;
                const int32_t q = 1024 * 1024 - ex * ex - ey * ey;
                const int32_t ez = q > 0 ? gs_isqrt((uint32_t)q) : 0;
                lit[b] = ex * sx + ey * sy + ez * sz >= 0;
                if (b > b0 && lit[b] != lit[b - 1] && n < 4)
                    cross[n++] = b;
            }
        }
        for (int b = b0; b < b1; ++b) {
            uint8_t c;
            if (mode == 2) {
                const int k = b - start < end - b ? b - start : end - b;
                c = sea_shade(!rim_night, false, k, step);
            } else if (!n) {
                c = lit[b] ? 0xc0 : 0xdf;
            } else {
                int best = 0x7fff, at = 0;
                for (int i = 0; i < n; ++i) {
                    const int k = b >= cross[i] ? b - cross[i] : cross[i] - b;
                    if (k < best) {
                        best = k;
                        at = cross[i];
                    }
                }
                c = sea_shade(lit[b], lit[at], best, step);
            }
            fb[mode ? pa * GS_W + b : b * GS_W + pa] = c;
        }
    }
}

/* the two longitudes' middle, as the original takes it (0x2c334) */
static int mid_lon(int a, int b)
{
    int d = a - b;
    if (d < 0)
        d = -d;
    if (d > 1440) {
        int m = (a + b + 2880) / 2;
        return m >= 2880 ? m - 2880 : m;
    }
    return (a + b) / 2;
}

/* a polygon's shade 0..8 (0x3d330) */
static int polygon_shade(int lon, int lat, int sun)
{
    int d;
    if (sun > lon)
        d = sun - lon > 1440 ? lon + 2880 - sun : sun - lon;
    else
        d = lon - sun > 1440 ? sun + 2880 - lon : lon - sun;
    static const int16_t steps[8] = {500, 600, 660, 710, 730, 780, 840, 940};
    int s = 0;
    while (s < 8 && d >= steps[s])
        ++s;
    if (lat < 0)
        lat = -lat;
    static const int16_t lats[3] = {480, 600, 680};
    for (int i = 0; i < 3; ++i)
        if (lat > lats[i]) {
            if (s < 4)
                ++s;
            else if (s > 4)
                --s;
        }
    return s;
}

/* ------------------------------------------------------------ details */

/*
 * The globe's details as the original draws them after its polygons
 * (0x29830), while its 0x6739e is set (at the start; each key read by the
 * geoscape but Esc turns it over, 0x28fe4):
 * - the countries' borders above radius 90 (0x3d460): GEOSCAPE.ORG's
 *   0x6810c, lines of (lon, lat) points (-1 begins one, -2 ends them),
 *   each segment whose first point faces us drawn in colour A2h, its last
 *   pixel left out, unless both points are off the globe's square on one
 *   side;
 * - the 16 countries' names above radius 120 (0x3d600): 0x68430 (lon, lat,
 *   name), small, centred on the point in F0h when it is within -40..300,
 *   -40..240;
 * - the cities above radius 180 (0x3d6c0): the first places of the zones
 *   but 1 and 2 (0x63ad0, up to 10 each, to a longitude of -1), each a
 *   3x3 square of 0Eh with a 0Bh middle and its name (the strings from 728
 *   in turn) small in 8Bh centred 2 below it.
 * The text and the squares are clipped to the globe's 256x200.
 */
enum { BORDERS_AT = 0x6810c, BORDERS_MAX = 420, COUNTRY_NAMES_AT = 0x68430, ZONES_AT = 0x63ad0 };

static int16_t borders[BORDERS_MAX];
static int16_t country_names[16 * 3];
static int16_t cities[11][10][2];
static bool details_read, details_ok;
static bool details_on = true; /* 0x6739e: 1 at the start */

void gs_globe_toggle_details(void) { details_on = !details_on; }

static bool read_details(void)
{
    if (details_read)
        return details_ok;
    details_read = true;
    uint8_t b[BORDERS_MAX * 2];
    if (!gs_org_read(BORDERS_AT, b, sizeof(b)))
        return false;
    for (int i = 0; i < BORDERS_MAX; ++i)
        borders[i] = (int16_t)gs_le16(b + i * 2);
    borders[BORDERS_MAX - 1] = -2;
    uint8_t c[sizeof(country_names)];
    if (!gs_org_read(COUNTRY_NAMES_AT, c, sizeof(c)))
        return false;
    for (int i = 0; i < 16 * 3; ++i)
        country_names[i] = (int16_t)gs_le16(c + i * 2);
    for (int z = 0; z < 11; ++z) {
        uint8_t p[10 * 8];
        if (!gs_org_read(ZONES_AT + z * 480, p, sizeof(p)))
            return false;
        for (int i = 0; i < 10; ++i) {
            cities[z][i][0] = (int16_t)gs_le16(p + i * 8);
            cities[z][i][1] = (int16_t)gs_le16(p + i * 8 + 2);
        }
    }
    return details_ok = true;
}

/* the original's 0x2c4b0: the point in the view, truncated; true when it
 * faces us */
static bool project_raw(const gs_globe *g, int lon, int lat, int *sx, int *sy)
{
    const view v = {gs_wrap(-g->cen_lon), gs_wrap(-g->cen_lat), g->radius, g->cen_x, g->cen_y};
    return org_project(&v, lon, lat, sx, sy);
}

static void globe_px(uint8_t *fb, int x, int y, uint8_t c)
{
    if ((unsigned)x < GS_GLOBE_W && (unsigned)y < GS_H)
        fb[y * GS_W + x] = c;
}

/* a segment, its last pixel left out (0x2bdd0, 0x2bea0) */
static void segment(uint8_t *fb, int x0, int y0, int x1, int y1, uint8_t c)
{
    edge e;
    edge_init(&e, x0, y0, x1, y1);
    while (x0 != x1 || y0 != y1) {
        globe_px(fb, x0, y0, c);
        edge_move(&e, &x0, &y0);
    }
}

/* small text centred on cx (0x38ca0), within the globe's columns: what
 * it would draw right of them put back */
static void label(uint8_t *fb, int cx, int y, uint8_t color, const char *s)
{
    enum { KEEP_W = 128, KEEP_H = 16 };
    uint8_t keep[KEEP_H][KEEP_W];
    const int w = gs_text_width(&gs_small, s), x = cx - w / 2;
    int from = x > GS_GLOBE_W ? x : GS_GLOBE_W, to = x + w + 8;
    if (to > GS_W)
        to = GS_W;
    if (to - from > KEEP_W)
        to = from + KEEP_W;
    for (int j = 0; j < KEEP_H; ++j)
        for (int i = from; i < to; ++i)
            if ((unsigned)(y + j) < GS_H)
                keep[j][i - from] = fb[(y + j) * GS_W + i];
    gs_draw_text(&gs_small, x, y, color, s);
    for (int j = 0; j < KEEP_H; ++j)
        for (int i = from; i < to; ++i)
            if ((unsigned)(y + j) < GS_H)
                fb[(y + j) * GS_W + i] = keep[j][i - from];
}

static void details(const gs_globe *g, uint8_t *fb)
{
    if (!details_on || g->radius <= 90 || !read_details())
        return;
    /* the borders */
    int px = 0, py = 0;
    bool started = false;
    for (int i = 0; i + 1 < BORDERS_MAX && borders[i] != -2;) {
        if (borders[i] == -1) {
            ++i;
            started = false;
            continue;
        }
        const int lon = borders[i], lat = borders[i + 1];
        i += 2;
        int x, y;
        project_raw(g, lon, lat, &x, &y);
        if (started) {
            int fx, fy;
            const bool faces = project_raw(g, px, py, &fx, &fy);
            const bool off = (fx < 0 && x < 0) || (fx > 255 && x > 255) || (fy < 0 && y < 0) ||
                             (fy > 199 && y > 199);
            if (faces && !off)
                segment(fb, fx, fy, x, y, 0xa2);
        }
        px = lon;
        py = lat;
        started = true;
    }
    /* the countries' names */
    if (g->radius > 120)
        for (int k = 0; k < 16; ++k) {
            int x, y;
            if (!project_raw(g, country_names[k * 3], country_names[k * 3 + 1], &x, &y))
                continue;
            if (x < -40 || x > 300 || y < -40 || y > 240)
                continue;
            label(fb, x, y, 0xf0 - 1, gs_str(&gs_text, country_names[k * 3 + 2] - 1));
        }
    /* the cities */
    if (g->radius > 180) {
        int name = 728;
        for (int z = 0; z < 11; ++z) {
            if (z == 1 || z == 2)
                continue;
            for (int i = 0; i < 10 && cities[z][i][0] != -1; ++i, ++name) {
                int x, y;
                if (!gs_globe_project(g, cities[z][i][0], cities[z][i][1], &x, &y))
                    continue;
                if (x < -40 || x > 300 || y < -40 || y > 240)
                    continue;
                for (int j = -1; j <= 1; ++j)
                    for (int k = -1; k <= 1; ++k)
                        globe_px(fb, x + k, y + j, (j || k) ? 0x0e : 0x0b);
                label(fb, x, y + 2, 0x8b - 1, gs_str(&gs_text, name));
            }
        }
    }
}

/* Over whatever fb has there already (the geoscape's starfield). */
void gs_globe_draw(const gs_globe *g, const gs_time *t, uint8_t *fb)
{
    const view v = {gs_wrap(-g->cen_lon), gs_wrap(-g->cen_lat), g->radius, g->cen_x, g->cen_y};
    const int zoom_tex = (2 - g->zoom / 2) * TEXTURES_PER_ZOOM;
    const int sun = sun_longitude(t);

    sea(g, t, fb);

    for (int i = 0; i < poly_count; ++i) {
        const polygon *p = &polys[i];
        int px[4], py[4];
        if (!corners(&v, p, px, py))
            continue;
        int lon = mid_lon(p->lon[0], p->lon[1]);
        lon = mid_lon(lon, p->lon[2]);
        if (p->points == 4)
            lon = mid_lon(lon, p->lon[3]);
        int lat_sum = 0;
        for (int j = 0; j < p->points; ++j)
            lat_sum += p->lat[j];
        fill_poly(fb, px, py, p->points, textures + (size_t)(p->texture + zoom_tex) * 1024,
                  polygon_shade(lon, lat_sum / p->points, sun));
    }
    details(g, fb);
}

/* The polygon under the point, -1 at sea, as the original finds it. */
int gs_globe_polygon_at(int lon, int lat)
{
    /* 0x41f00: the globe at radius 720 about the point, the point itself
     * projected as the test's place, each polygon hit-tested as drawn */
    const view v = {lon ? 2880 - lon : 0, lat < 0 ? -lat : 2880 - lat, 720, 128, 100};
    int tx, ty;
    if (!org_project(&v, lon, lat, &tx, &ty))
        tx = 128 - 10000;
    int found = -1;
    for (int i = 0; i < poly_count; ++i) {
        int px[4], py[4];
        const int n = corners(&v, &polys[i], px, py);
        if (n && poly_hit(px, py, n, tx, ty))
            found = i;
    }
    return found;
}

bool gs_globe_on_land(int lon, int lat)
{
    return gs_globe_polygon_at(lon, lat) >= 0;
}

int gs_globe_texture(int polygon_index)
{
    return polygon_index >= 0 && polygon_index < poly_count ? polys[polygon_index].texture : -1;
}

/*
 * The screen point's longitude and latitude, false off the globe, as the
 * original's 0x416d0 finds them, in floats (its x87's, each stored value
 * a float): the latitude by asin(sin(turn) cos(x)), turn the angle about
 * the view's axis less the tilt; the longitude's two candidates from
 * asin(x / cos(lat)), each put after the view's turn, the one facing us
 * (or nearer in y) taken; both rounded to 1/8 degree, halves towards 0.
 */
static double org_asin(double x)
{
    if (x >= 1.0)
        return 3.14159265358979 / 2;
    if (x <= -1.0)
        return -3.14159265358979 / 2;
    return atan(x / sqrt(1.0 - x * x));
}

static int eighths(float v)
{
    int i = (int)v; /* truncated (0x4bad0) */
    const float frac = v - (float)i;
    if (v < 0) {
        if (frac < -0.5f)
            --i;
    } else if (frac > 0.5f) {
        ++i;
    }
    return i;
}

bool gs_globe_point(const gs_globe *g, int sx, int sy, int *lon, int *lat)
{
    const float pi = 3.1415927410125732f; /* 0x6851c */
    const int r = g->radius;
    const int rot = g->cen_lon ? 2880 - gs_wrap(g->cen_lon) : 0;
    const int tilt = g->cen_lat < 0 ? -g->cen_lat : 2880 - g->cen_lat;
    const float X = (float)(sx - g->cen_x), Y = (float)(sy - g->cen_y);
    if (abs((int)X) > r || abs((int)Y) > r)
        return false;
    const float inv = (float)(1.0 / r);
    const float xn = X * inv, yn = inv * Y;
    const float xx = xn * xn, yy = yn * yn;
    if (1.0f < xx + yy)
        return false;
    const float a = (float)sqrt(1.0 - xx - yy), b = (float)sqrt(1.0 - xx);
    float q = a / b;
    if (!(1.0f >= q))
        q = 1.0f;
    else if (!(q >= -1.0f))
        q = -1.0f;
    float t = (float)((3.14159265358979 / 2 - org_asin(q)) * 180.0 / pi);
    if (0.0f > yn)
        t = 360.0f - t;
    float u = (float)(360.0 - tilt * 0.125 + t);
    if (u >= 360.0f)
        u = (float)(u + -360.0);
    const float v = (float)org_asin(sin(u * (1.0 / 180) * pi) * b);
    const float lat_deg = (float)(v * 180.0 / pi);
    const float w = (lat_deg == 90.0f || lat_deg == -90.0f) ? 0.0f : (float)(xn / cos(v));
    const float p = (float)(org_asin(w) * 180.0 / pi);
    const float qq = 180.0f - p, q360 = (float)(qq + 360.0);
    float c1 = p, c2, alt1, alt2;
    if (0.0f > p) {
        c2 = (float)(540.0 - qq);
        c1 = qq;
        alt1 = q360;
        alt2 = (float)(900.0 - qq);
    } else {
        c2 = qq;
        alt1 = (float)(p + 360.0);
        alt2 = q360;
    }
    /* the candidates put after the view's turn (0x4196c) */
    const float frot = (float)rot, rot2 = (float)(rot + 2880);
    if (c1 * 8 > frot) {
        if (!(rot2 >= c2 * 8))
            c2 = -1.0f;
    } else if (c2 * 8 > frot) {
        c1 = c2;
        c2 = alt1 * 8 > rot2 ? -1.0f : alt1;
    } else {
        c1 = alt1;
        c2 = alt2 * 8 >= rot2 ? -1.0f : alt2;
    }
    c1 = (float)((c1 * 8 - rot) * 0.125);
    if (0.0f > c1)
        c1 = (float)(c1 + 360.0);
    c2 = (float)((c2 * 8 - rot) * 0.125);
    if (0.0f > c2)
        c2 = (float)(c2 + 360.0);
    float res = c1;
    if (c2 != -1.0f) {
        const double lr = lat_deg * (1.0 / 180) * pi, tr = tilt * 0.125 * (1.0 / 180) * pi;
        const float cl = (float)cos(lr), sl = (float)sin(lr);
        const float ct = (float)cos(tr), st = (float)sin(tr);
        float l1 = (float)((c1 * 8 + rot) * 0.125), l2 = (float)((c2 * 8 + rot) * 0.125);
        if (l1 > 360.0f)
            l1 = (float)(l1 + -360.0);
        if (l2 > 360.0f)
            l2 = (float)(l2 + -360.0);
        const float cos1 = (float)cos(l1 * (1.0 / 180) * pi), cos2 = (float)cos(l2 * (1.0 / 180) * pi);
        const double behind = (double)sl * st;
        if (behind > (double)cl * ct * cos1) {
            res = c2;
        } else if (behind > (double)cl * ct * cos2) {
            res = c1;
        } else {
            float e2 = (float)(yn - ((double)cos2 * st * cl + (double)sl * ct));
            float e1 = (float)(yn - ((double)cos1 * st * cl + (double)sl * ct));
            if (0.0f > e1)
                e1 = -e1;
            if (0.0f > e2)
                e2 = -e2;
            res = e1 >= e2 ? c2 : c1;
        }
    }
    int lo = eighths(res * 8);
    if (lo >= 2880)
        lo -= 2880;
    *lon = lo;
    *lat = eighths(lat_deg * 8);
    return true;
}

/* The point's place on the screen, false on the far side of the globe, as
 * the original's 0x2bca0 places its markers and cities: 0x2c4b0's sums,
 * x up by 1 when its half bit is set, y up by 1 when either of its two
 * products' half bit is (by 2 for both, as the original meant, never: its
 * test for 6 cannot hold) */
bool gs_globe_project(const gs_globe *g, int lon, int lat, int *sx, int *sy)
{
    int l = lon + gs_wrap(-g->cen_lon);
    if (l > 2880)
        l -= 2880;
    int32_t a, b;
    if (lat >= 0) {
        a = gs_cos[lat];
        b = gs_sin[lat];
    } else {
        a = gs_sin[720 + lat];
        b = -gs_sin[-lat];
    }
    const int tilt = gs_wrap(-g->cen_lat);
    const int32_t ct = gs_cos[tilt], st = gs_sin[tilt], cl = gs_cos[l], sl = gs_sin[l];
    if (a * ct * cl < (st * b) << 10)
        return false;
    const int32_t y1 = b * ct * g->radius, y2 = ((st * cl) >> 10) * a * g->radius;
    int y = (y2 >> 20) + (y1 >> 20);
    if (((y1 >> 18) & 2) + ((y2 >> 18) & 2) >= 2)
        ++y;
    const int32_t x1 = a * sl * g->radius;
    int x = x1 >> 20;
    if ((x1 >> 19) & 1)
        ++x;
    *sx = g->cen_x + (int16_t)x;
    *sy = g->cen_y + (int16_t)y;
    return true;
}

/*
 * LOC.DAT: 50 records of 20 bytes: the type, the record's index into its own
 * file (CRAFT.DAT for crafts and UFOs), longitude, latitude (int16), ...;
 * at 0x10 bit 0 set: not detected. CRAFT.DAT: 50 records of 104 bytes, at
 * 0x04 the flight (0: in its base).
 * The markers as the original's 0x40610 draws them (its tables 0x687e4,
 * 0x687f4, 0x68806): 3x3, in a colour and the next one by turns, all of
 * them together (0x6efc8, turned at each drawing of them):
 * an X-COM base a ring of 9, a craft a diamond of 11, a UFO a cross of 13,
 * a landed UFO (a UFO at altitude 0, or LOC kind 6) an X of 7, a crash site an X of 5, a waypoint an X of 3,
 * a terror site a cross of 1, an alien base a ring of 1.
 */
enum { M_RING, M_DIAMOND, M_CROSS, M_X };

static void draw_marker(uint8_t *fb, int x, int y, int shape, uint8_t color)
{
    /* bit j*3+i: row j, column i */
    static const uint16_t shapes[4] = {
        0x1ef, /* ring:    111 101 111 */
        0x0aa, /* diamond: 010 101 010 */
        0x0ba, /* cross:   010 111 010 */
        0x155, /* X:       101 010 101 */
    };
    const uint16_t m = shapes[shape];
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            const int px = x - 1 + i, py = y - 1 + j;
            if ((m >> (j * 3 + i)) & 1 && (unsigned)px < GS_GLOBE_W && (unsigned)py < GS_H)
                fb[py * GS_W + px] = color;
        }
}

void gs_globe_markers(const gs_globe *g, uint8_t *fb, unsigned blink)
{
    if (!gs_state_loaded())
        return;
    const uint8_t *loc = gs_state[GS_F_LOC].data, *craft = gs_state[GS_F_CRAFT].data;
    for (int i = 0; i < 50; ++i) {
        const uint8_t *e = loc + i * 20;
        /* 0x40662: nothing not detected is marked, whatever its kind */
        if (!e[0] || (e[0x10] & 1))
            continue;
        int shape, color;
        switch (e[0]) {
        case 1: /* UFO; landed (its altitude 0) as the original's kind 6 */
            if (e[1] < 50 && !(craft[e[1] * 104 + 0x0c] | craft[e[1] * 104 + 0x0d]))
                shape = M_X, color = 7;
            else
                shape = M_CROSS, color = 13;
            break;
        case 2: /* X-COM craft, out of its base */
            if (e[1] >= 50 || (craft[e[1] * 104 + 0x64] & 1))
                continue;
            shape = M_DIAMOND, color = 11;
            break;
        case 3:
            shape = M_RING, color = 9;
            break;
        case 4: /* alien base */
            shape = M_RING, color = 1;
            break;
        case 5:
            shape = M_X, color = 5;
            break;
        case 6:
            shape = M_X, color = 7;
            break;
        case 7:
            shape = M_X, color = 3;
            break;
        case 8:
        case 0x51:
        case 0x52:
        case 0x53:
        case 0x54:
            shape = M_CROSS, color = 1;
            break;
        default:
            continue;
        }
        int x, y;
        if (gs_globe_project(g, gs_le16(e + 2), gs_le16(e + 4), &x, &y))
            draw_marker(fb, x, y, shape, (uint8_t)(color + (blink & 1)));
    }
}
