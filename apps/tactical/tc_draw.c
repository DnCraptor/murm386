/*
 * Native TACTICAL: the battlescape's picture, as the original draws it.
 *
 * The map (0x3ef00): 29 x 29 tiles from (camera x - 5, camera y - 14), the
 * levels from the lowest (z = h - 1) up to the one viewed (0x723fa), each
 * 24 pixels above the one below; a tile's y + 1 is 16 pixels right and 8
 * down, its x + 1 16 left and 8 down; the first (x, y) at (144, -184) on
 * the screen with the view's level. A tile (0x3f590): outside the map on
 * the lowest level BLANKS' first picture; inside, its four parts in turn
 * (floor, west wall, north wall, object), each its MCD's picture at the
 * animation's frame (a UFO door's always the first) raised by its level
 * (MCD 0x31), with the tile's shade: 16 (black) when not seen, else the
 * lesser of its two lights, a wall seen from its side 3 at most; a north
 * wall cut left of the tile's middle when the tile has a west wall; then
 * its item, its unit and the chosen unit's arrow (tc_units.c).
 * Pictures (0x14b38): 32 pixels wide, the TAB's offset into the PCK: the
 * rows skipped first, then 0xFE n to skip n pixels, 0xFF to end, else a
 * pixel, shaded by adding the shade (the low nibble's carry: 0Fh), 16 and
 * more all 0Fh; clipped to 0x93580..0x93586.
 *
 * The screen: UFOGRAPH/MOC1.LBM's palette (its colour 255 black,
 * 0x441f0), the map in the top 144 rows, ICONS.PCK (an SPK, 0x131a3) over
 * it (its map rows skipped).
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tc_cam_x, tc_cam_y, tc_cam_z;
int tc_scroll_ox, tc_scroll_oy;
int tc_anim;
int tc_clip_r = GS_W, tc_clip_l, tc_clip_b = 144, tc_clip_t;

static uint8_t *icons; /* ICONS.PCK, an SPK */
static size_t icons_size;

static inline void px(int x, int y, uint8_t c)
{
    if (x >= tc_clip_l && x < tc_clip_r && y >= tc_clip_t && y < tc_clip_b)
        gs_fb[y * GS_W + x] = c;
}

/* 0x1483c: w pixels wide, unshaded */
void tc_sprite(const uint8_t *s, int x, int y, int w)
{
    if (!s || w <= 0)
        return;
    int col = 0;
    y += *s++;
    for (;;) {
        const uint8_t b = *s++;
        if (b == 0xff)
            return;
        if (b == 0xfe) {
            col += *s++;
            while (col >= w) {
                col -= w;
                ++y;
            }
            continue;
        }
        px(x + col, y, b);
        if (++col >= w) {
            col = 0;
            ++y;
        }
    }
}

/* 0x14b38: 32 wide, shaded */
void tc_sprite32(const uint8_t *s, int x, int y, int shade)
{
    if (!s)
        return;
    if (y > tc_clip_b || y + 40 < tc_clip_t || x > tc_clip_r || x + 32 < tc_clip_l)
        return;
    int col = 0;
    y += *s++;
    for (;;) {
        const uint8_t b = *s++;
        if (b == 0xff)
            return;
        if (b == 0xfe) {
            col += *s++;
            while (col >= 32) {
                col -= 32;
                ++y;
            }
            continue;
        }
        uint8_t c = b;
        if (shade >= 16)
            c = 0x0f;
        else if (shade > 0)
            c = (uint8_t)((b & 0x0f) + shade > 15 ? 0x0f : b + shade);
        px(x + col, y, c);
        if (++col >= 32) {
            col = 0;
            ++y;
        }
    }
}

/* 0x3f590: a tile's parts */
static void draw_tile(int sy, int sx, int x, int y, int z)
{
    if (x < 0 || x >= tc_w || y < 0 || y >= tc_l) {
        if (z == tc_h - 1 && tc_set_count > 0)
            tc_sprite(tc_sets[0].pck, sx, sy, 32);
        return;
    }
    const int i = (z * tc_w + x) * tc_l + y;
    const uint8_t *t = tc_map + i * 4;
    const int seen = tc_seen[i];
    int shade = 16;
    if (seen > 3)
        shade = tc_light[i] < tc_light2[i] ? tc_light[i] : tc_light2[i];
    const int clip_l = tc_clip_l;
    bool west = false;
    for (int part = 0; part < 4; ++part) {
        tc_clip_l = clip_l;
        const int mcd = t[part];
        int s = shade;
        if (mcd > 0 && mcd < tc_mcd_count) {
            const uint8_t *r = tc_mcds[mcd].rec;
            if (r[MCD_DOOR_UFO] || r[MCD_DOOR]) {
                if (part == 1 && (seen & 1) && s > 3)
                    s = 3;
                if (part == 2 && (seen & 2) && s > 3)
                    s = 3;
            }
        }
        if (part == 1 && mcd)
            west = true;
        if (part == 2 && west && mcd) {
            tc_clip_l = sx + 16;
            if (clip_l > tc_clip_l)
                tc_clip_l = clip_l;
        }
        if (part == 3)
            tc_cursor_back(sy, sx, x, y, z);
        if (!mcd || mcd >= tc_mcd_count)
            continue;
        const uint8_t *r = tc_mcds[mcd].rec;
        int frame = r[MCD_DOOR_UFO] ? 0 : tc_anim;
        if (tc_door_pic >= 0 && r[MCD_DOOR_UFO]) /* 0x3f873: one opening */
            for (int i = 0; i < 3; ++i)
                if (tc_doors[i].part == part && tc_doors[i].x == x && tc_doors[i].y == y &&
                    tc_doors[i].z == z)
                    frame = tc_door_pic;
        tc_sprite32(tc_mcd_sprite(mcd, frame), sx, sy - r[MCD_LEVEL], s);
    }
    tc_clip_l = clip_l;
    tc_tile_contents(sy, sx, x, y, z, shade);
    tc_fire_tile(sy, sx, x, y, z);
    tc_cloud_tile(sy, sx, x, y, z, shade);
    tc_cursor_front(sy, sx, x, y, z);
    tc_waypoints_tile(sy, sx, x, y, z);
}

void tc_draw_map(void)
{
    tc_clip_r = GS_W;
    tc_clip_l = 0;
    tc_clip_b = 144;
    tc_clip_t = 0;
    const int top = tc_view_top();
    int x0 = tc_cam_x - 5, y0 = tc_cam_y - 14;
    tc_window_build(x0, y0);
    int row_sx = 144 + tc_scroll_ox, row_sy = -184 + tc_scroll_oy;
    for (int r = 0; r < 29; ++r, ++x0, row_sx -= 16, row_sy += 8) {
        int sx = row_sx, sy = row_sy;
        for (int c = 0; c < 29; ++c, sx += 16, sy += 8) {
            if (sx >= tc_clip_r || sx <= tc_clip_l - 32)
                continue;
            int ly = sy + (tc_h - 1 - tc_cam_z) * 24;
            for (int z = tc_h - 1; z >= top; --z, ly -= 24) {
                if (ly < tc_clip_b && ly > tc_clip_t - 40)
                    draw_tile(ly, sx, x0, y0 + c, z);
            }
        }
    }
}

/* MOC1.LBM's CMAP: the battle's palette */
static bool load_palette(void)
{
    size_t size = 0;
    uint8_t *f = tc_load("UFOGRAPH/MOC1.LBM", &size);
    if (!f)
        return false;
    bool ok = false;
    for (size_t at = 12; at + 8 <= size;) {
        const uint32_t len = (uint32_t)f[at + 4] << 24 | (uint32_t)f[at + 5] << 16 |
                             (uint32_t)f[at + 6] << 8 | f[at + 7];
        if (!memcmp(f + at, "CMAP", 4) && at + 8 + 768 <= size) {
            uint8_t pal[768];
            for (int k = 0; k < 768; ++k)
                pal[k] = f[at + 8 + k] >> 2;
            pal[765] = pal[766] = pal[767] = 0;
            plat_set_palette(pal, 0, 256);
            ok = true;
            break;
        }
        at += 8 + len + (len & 1);
    }
    free(f);
    return ok;
}

bool tc_draw_load(void)
{
    icons = tc_load("UFOGRAPH/ICONS.PCK", &icons_size);
    return icons && load_palette();
}

/* an SPK over the screen: FFFFh n skips n words, FFFEh n copies n words */
void tc_spk(const uint8_t *p, size_t size)
{
    size_t at = 0, i = 0;
    while (i + 4 <= size) {
        const unsigned op = tc_le16u(p + i), n = tc_le16u(p + i + 2) * 2u;
        i += 4;
        if (op == 0xffff) {
            at += n;
        } else if (op == 0xfffe && at + n <= GS_W * GS_H && i + n <= size) {
            memcpy(gs_fb + at, p + i, n);
            at += n;
            i += n;
        } else {
            break;
        }
    }
}

void tc_draw_screen(void)
{
    memset(gs_fb, 0, GS_W * 144);
    tc_draw_map();
    tc_walk_draw();
    tc_fire_draw();
    tc_waypoints_draw();
    if (icons)
        tc_spk(icons, icons_size);
    tc_panel_draw();
    if (tc_state == 4)
        tc_fire_menu_draw();
    tc_message_draw();
}
