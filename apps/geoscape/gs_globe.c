/*
 * Native GEOSCAPE: the globe.
 *
 * GEODATA/WORLD.DAT: polygons of 10 int16 (4 points of longitude/latitude in
 * 1/8 degree, a triangle when the 4th longitude is -1; the texture; 0).
 * GEOGRAPH/TEXTURE.DAT: 39 textures of 32x32, 13 terrains at 3 zoom levels,
 * tiled in screen space. An orthographic projection on the game's own Q10
 * sine/cosine tables, then the day and night shading pixel by pixel.
 */
#include "gs.h"

#include <stdlib.h>

#define OCEAN_COLOR 192 /* palette block 12: the ocean's 32 shades */
#define TEXTURES_PER_ZOOM 13
#define NOISE_SIZE 64

typedef struct {
    int16_t lon[4], lat[4];
    uint8_t points, texture;
} polygon;

static polygon *polys;
static int poly_count;
static uint8_t *textures;
static uint8_t noise[NOISE_SIZE * NOISE_SIZE];
static int8_t shade_gradient[240];

static void init_shading(void)
{
    /* the terminator's gradient, a shade for (|earth - sun|^2 - 2) * 125 */
    for (int i = 0; i < 240; ++i) {
        int j = i - 120;
        if (j < -66) j = -16;
        else if (j < -48) j = -15;
        else if (j < -33) j = -14;
        else if (j < -22) j = -13;
        else if (j < -15) j = -12;
        else if (j < -11) j = -11;
        else if (j < -9) j = -10;
        if (j > 120) j = 19;
        else if (j > 98) j = 18;
        else if (j > 86) j = 17;
        else if (j > 74) j = 16;
        else if (j > 54) j = 15;
        else if (j > 38) j = 14;
        else if (j > 26) j = 13;
        else if (j > 18) j = 12;
        else if (j > 13) j = 11;
        else if (j > 10) j = 10;
        else if (j > 8) j = 9;
        shade_gradient[i] = (int8_t)(j + 16);
    }
    /* a fixed dither for the terminator */
    uint32_t seed = 0x1234567u;
    for (int i = 0; i < NOISE_SIZE * NOISE_SIZE; ++i) {
        seed = seed * 1103515245u + 12345u;
        noise[i] = (uint8_t)((seed >> 16) & 3u);
    }
}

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
    init_shading();
    return true;
}

int gs_globe_radius(int zoom)
{
    static const int16_t radii[6] = {90, 120, 180, 270, 450, 720};
    return radii[zoom < 0 ? 0 : zoom > 5 ? 5 : zoom];
}

static void fill_circle(uint8_t *fb, int cx, int cy, int r, uint8_t color)
{
    for (int y = -r; y <= r; ++y) {
        const int py = cy + y;
        if ((unsigned)py >= GS_H)
            continue;
        const int dx = gs_isqrt((uint32_t)(r * r - y * y));
        int x0 = cx - dx, x1 = cx + dx;
        if (x0 < 0) x0 = 0;
        if (x1 >= GS_GLOBE_W) x1 = GS_GLOBE_W - 1;
        uint8_t *row = fb + py * GS_W;
        for (int x = x0; x <= x1; ++x)
            row[x] = color;
    }
}

/* A convex polygon, its texture tiled in screen space as the original has it. */
static void fill_poly(uint8_t *fb, const int *px, const int *py, int n, const uint8_t *tex)
{
    int ymin = py[0], ymax = py[0];
    for (int i = 1; i < n; ++i) {
        if (py[i] < ymin) ymin = py[i];
        if (py[i] > ymax) ymax = py[i];
    }
    if (ymin < 0) ymin = 0;
    if (ymax >= GS_H) ymax = GS_H - 1;
    for (int y = ymin; y <= ymax; ++y) {
        int xl = 0x7fff, xr = -0x7fff;
        for (int i = 0; i < n; ++i) {
            const int j = i + 1 == n ? 0 : i + 1;
            const int y0 = py[i], y1 = py[j];
            if (y0 == y1) {
                if (y == y0) {
                    const int a = px[i] < px[j] ? px[i] : px[j];
                    const int b = px[i] < px[j] ? px[j] : px[i];
                    if (a < xl) xl = a;
                    if (b > xr) xr = b;
                }
                continue;
            }
            if ((y < y0 && y < y1) || (y > y0 && y > y1))
                continue;
            /* the same x for an edge whichever polygon has it, either way
             * round: no seams between neighbours */
            const int a = y0 < y1 ? i : j, b = y0 < y1 ? j : i;
            const int num = (px[b] - px[a]) * (y - py[a]), den = py[b] - py[a];
            const int x = px[a] + (num >= 0 ? num / den : -((-num + den - 1) / den));
            if (x < xl) xl = x;
            if (x > xr) xr = x;
        }
        if (xl < 0) xl = 0;
        if (xr >= GS_GLOBE_W) xr = GS_GLOBE_W - 1;
        const uint8_t *trow = tex + (y & 31) * 32;
        uint8_t *dst = fb + y * GS_W;
        for (int x = xl; x <= xr; ++x)
            dst[x] = trow[x & 31];
    }
}

static inline uint8_t land_shade(uint8_t c, int shadow)
{
    if (!shadow)
        return c;
    const int group = c & 0xf0;
    const int e = c + shadow / 3;
    return (uint8_t)(e > group + 15 ? group + 15 : e);
}

/*
 * Day and night: the sun over the equator at the longitude where it is noon,
 * in the view's coordinates (x right, y down, z to the viewer), Q10.
 */
static void shade(const gs_globe *g, const gs_time *t, uint8_t *fb)
{
    const int seconds = (t->hour * 60 + t->minute) * 60 + t->second;
    const int sun_lon = gs_wrap((43200 - seconds) / 30); /* 15 degrees an hour */
    const int d = gs_wrap(sun_lon - g->cen_lon);
    const int clat = gs_wrap(g->cen_lat);
    const int32_t sx = gs_sin[d];
    const int32_t sy = -(gs_sin[clat] * gs_cos[d] >> 10);
    const int32_t sz = gs_cos[clat] * gs_cos[d] >> 10;
    const int r = g->radius;

    for (int y = -r; y <= r; ++y) {
        const int py = g->cen_y + y;
        if ((unsigned)py >= GS_H)
            continue;
        const int dx = gs_isqrt((uint32_t)(r * r - y * y));
        int x0 = -dx, x1 = dx;
        if (g->cen_x + x0 < 0) x0 = -g->cen_x;
        if (g->cen_x + x1 >= GS_GLOBE_W) x1 = GS_GLOBE_W - 1 - g->cen_x;
        uint8_t *row = fb + py * GS_W + g->cen_x;
        const uint8_t *nrow = noise + (py & (NOISE_SIZE - 1)) * NOISE_SIZE;
        const int32_t ey = (int32_t)y * 1024 / r;
        for (int x = x0; x <= x1; ++x) {
            const int32_t ex = (int32_t)x * 1024 / r;
            const int32_t q = 1024 * 1024 - ex * ex - ey * ey;
            const int32_t ez = q > 0 ? gs_isqrt((uint32_t)q) : 0;
            const int32_t dot = ex * sx + ey * sy + ez * sz; /* Q20 */
            const int v = (int)((-250 * (int64_t)dot) >> 20);
            int s = v < -110 ? -31 : v >= 120 ? 50 : shade_gradient[v + 120];
            s -= nrow[(g->cen_x + x) & (NOISE_SIZE - 1)];
            s = s < 0 ? 0 : s > 31 ? 31 : s;
            uint8_t *p = row + x;
            if (*p >= OCEAN_COLOR && *p < OCEAN_COLOR + 32)
                *p = (uint8_t)(OCEAN_COLOR + s);
            else
                *p = land_shade(*p, s);
        }
    }
}

/* Over whatever fb has there already (the geoscape's starfield). */
void gs_globe_draw(const gs_globe *g, const gs_time *t, uint8_t *fb)
{
    const int clat = gs_wrap(g->cen_lat);
    const int32_t sin_clat = gs_sin[clat], cos_clat = gs_cos[clat];
    const int zoom_tex = (2 - g->zoom / 2) * TEXTURES_PER_ZOOM;

    fill_circle(fb, g->cen_x, g->cen_y, g->radius, OCEAN_COLOR);

    for (int i = 0; i < poly_count; ++i) {
        const polygon *p = &polys[i];
        int px[4], py[4];
        int32_t closest = 0, furthest = 0;
        for (int j = 0; j < p->points; ++j) {
            const int lat = gs_wrap(p->lat[j]);
            const int32_t sl = gs_sin[lat], cl = gs_cos[lat];
            const int d = gs_wrap(p->lon[j] - g->cen_lon);
            const int32_t sd = gs_sin[d], cd = gs_cos[d];
            const int32_t z = (cos_clat * cl >> 10) * cd + sin_clat * sl; /* Q20 */
            if (z > closest)
                closest = z;
            else if (z < furthest)
                furthest = z;
            const int64_t x = (int64_t)g->radius * cl * sd;
            const int64_t y = (int64_t)g->radius *
                              ((int64_t)cos_clat * sl - (((int64_t)sin_clat * cl * cd) >> 10));
            px[j] = g->cen_x + (int)(x >> 20);
            py[j] = g->cen_y + (int)(y >> 20);
        }
        if (-furthest > closest)
            continue;
        fill_poly(fb, px, py, p->points, textures + (size_t)(p->texture + zoom_tex) * 1024);
    }
    shade(g, t, fb);
}

/* The polygon under the point, -1 at sea: the polygons projected about the
 * point itself, the point at the projection's centre inside one of them
 * (the last one, as the original's drawing finds it). */
int gs_globe_polygon_at(int lon, int lat)
{
    const int clat = gs_wrap(lat);
    const int64_t sin_clat = gs_sin[clat], cos_clat = gs_cos[clat];
    int found = -1;
    for (int i = 0; i < poly_count; ++i) {
        const polygon *p = &polys[i];
        int64_t px[4], py[4];
        bool front = true;
        for (int j = 0; j < p->points && front; ++j) {
            const int plat = gs_wrap(p->lat[j]), d = gs_wrap(p->lon[j] - lon);
            const int64_t sl = gs_sin[plat], cl = gs_cos[plat], sd = gs_sin[d], cd = gs_cos[d];
            front = (cos_clat * cl >> 10) * cd + sin_clat * sl > 0;
            px[j] = cl * sd;
            py[j] = cos_clat * sl - ((sin_clat * cl * cd) >> 10);
        }
        if (!front)
            continue;
        /* the origin on the same side of every edge */
        int pos = 0, neg = 0;
        for (int j = 0; j < p->points; ++j) {
            const int k = j + 1 == p->points ? 0 : j + 1;
            const int64_t c = px[j] * py[k] - py[j] * px[k];
            if (c > 0)
                ++pos;
            else if (c < 0)
                ++neg;
        }
        if (!pos || !neg)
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

/* The screen point's longitude and latitude; false off the globe. */
bool gs_globe_point(const gs_globe *g, int sx, int sy, int *lon, int *lat)
{
    const int32_t x = (int32_t)(sx - g->cen_x) * 1024 / g->radius;
    const int32_t y = (int32_t)(sy - g->cen_y) * 1024 / g->radius;
    const int32_t q = 1024 * 1024 - x * x - y * y;
    if (q < 0)
        return false;
    const int32_t z = gs_isqrt((uint32_t)q);
    const int clat = gs_wrap(g->cen_lat);
    const int32_t sc = gs_sin[clat], cc = gs_cos[clat];
    *lat = gs_asin((y * cc + z * sc) >> 10);
    *lon = gs_wrap(g->cen_lon + gs_atan2(x << 10, z * cc - y * sc));
    return true;
}

/* The point's place on the screen; false on the far side of the globe. */
bool gs_globe_project(const gs_globe *g, int lon, int lat, int *sx, int *sy)
{
    const int clat = gs_wrap(g->cen_lat), plat = gs_wrap(lat), d = gs_wrap(lon - g->cen_lon);
    const int32_t sin_clat = gs_sin[clat], cos_clat = gs_cos[clat];
    const int32_t sl = gs_sin[plat], cl = gs_cos[plat], sd = gs_sin[d], cd = gs_cos[d];
    const int32_t z = (cos_clat * cl >> 10) * cd + sin_clat * sl;
    if (z < 0)
        return false;
    const int64_t x = (int64_t)g->radius * cl * sd;
    const int64_t y = (int64_t)g->radius *
                      ((int64_t)cos_clat * sl - (((int64_t)sin_clat * cl * cd) >> 10));
    /* rounded, as the original places its markers */
    *sx = g->cen_x + (int)((x + (1 << 19)) >> 20);
    *sy = g->cen_y + (int)((y + (1 << 19)) >> 20);
    return true;
}

/*
 * LOC.DAT: 50 records of 20 bytes: the type, the record's index into its own
 * file (CRAFT.DAT for crafts and UFOs), longitude, latitude (int16), ...;
 * at 0x10 bit 0 set: not detected. CRAFT.DAT: 50 records of 104 bytes, at
 * 0x04 the flight (0: in its base).
 * The markers are 3x3, in a colour and the next one by turns, all of them
 * together (the blink, as OpenXcom's Globe::blink offsets its markers):
 * an X-COM base a ring of 9, a craft a diamond of 11, a UFO a cross of 13,
 * a landed UFO an X of 7, a crash site an X of 5, a waypoint an X of 3,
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
        const bool detected = !(e[0x10] & 1);
        int shape, color;
        switch (e[0]) {
        case 1: /* UFO */
            if (!detected)
                continue;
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
            if (!detected)
                continue;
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
            if (!detected)
                continue;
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
