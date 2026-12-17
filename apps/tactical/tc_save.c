/*
 * Native TACTICAL: the options, the battle saved and loaded again.
 *
 * The options (0x73e5a ...): the scrolling's speed (1 the fastest: 16
 * pixels >> (n - 1) a step, 0x4230a), the moving unit's delay (0x9357a,
 * retraces a step of a walk, 0x3a446: X-COM's 0x73e5c on its turn, the
 * aliens' 0x73e5e on theirs, 0x29490), the shots' speed (0x73e60), the
 * scrolling's kind (0x73e64: 0 only with a button held at the edge, 0x2a837).
 * MISSDAT/OPTION.DAT the six words (0x2f450), written back with the results.
 *
 * The options' screen (0x2b840, the panel's button 16): its rows of buttons
 * (0x36cf0: the tables 0x72e98, 0x72ec4, 0x72ed8, 0x72f0c, 0x72f40 - their
 * count, the one chosen, then y, height, x, width each; two rings of the
 * colour + 2 a ring and + 8 - 2 a ring, filled, the number in the middle,
 * the chosen one turned over: 2 c + 9 - the pixel), OK and Save Game
 * (0x36810's buttons, 0x36a50). Saving (0x2bd90): the slots GAME_1 ..
 * GAME_10 (0x2c5c0, their SAVEINFO.DAT, 40 bytes: 0 used, 2 the name, 0x1C
 * year, month, day, hour, minute, 0x26 the battle's flag), a slot's button
 * (0x2c080), its record from MISSDAT/SAVEINFO.DAT with its name kept, the
 * name typed (0x2c370), then 0x2c6a0: GEOSCAPE's 26 files copied from
 * MISSDAT, the battle's own written (below), SAVEINFO.DAT last.
 *
 * The battle's files (0x2c6a0, read back by 0x2cfd0): GEODATA.DAT,
 * SMOKBIT.DAT (the smoke's tiles, 0x4E2 bytes), SMOKREF.DAT (its 400
 * clouds, 9 bytes), MISDATA.DAT (MISSION.DAT), MAP.DAT, SOURCEMP.DAT and
 * TERMP.DAT (the light, the tiles + 4), SEEMAP.DAT, ROUTES.DAT (the nodes),
 * UNITPOS.DAT, UNITREF.DAT, OBPOS.DAT, BGLOB.DAT (the sky's light and the
 * one below a roof: made again from MISSION.DAT here), WGLOB.DAT (22 words:
 * the half turns, the turns, the map's size, the nodes, 0x73ac8's scores
 * but the tanks' lost, the options). A saved battle is run again when
 * MISSDAT/SAVEINFO.DAT has its flag (0x26) and MISSDAT/DIRECT.DAT names the
 * directory (0x2f2c8): the map's sets loaded (0x2d610) but not its blocks,
 * the units not placed, no turn begun; the next unit chosen (0x29130).
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tc_opt[6] = {1, 0, 3, 3, 4, 1}; /* the original's own (0x73e5a ...) */

static void put16(uint8_t *p, int v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

void tc_options_load(void)
{
    uint8_t b[12];
    FILE *f = fopen("missdat/option.dat", "rb");
    if (!f)
        return;
    if (fread(b, 1, sizeof(b), f) == sizeof(b))
        for (int i = 0; i < 6; ++i)
            tc_opt[i] = tc_le16(b + i * 2);
    fclose(f);
}

void tc_options_bytes(uint8_t b[12])
{
    for (int i = 0; i < 6; ++i)
        put16(b + i * 2, tc_opt[i]);
}

int tc_walk_ms(void)
{
    const int n = tc_opt[TC_OPT_MOVE];
    return 20 + (n > 0 ? n * 1000 / 70 : 0);
}

int tc_scroll_ms(void)
{
    int n = tc_opt[TC_OPT_SCROLL];
    if (n < 1)
        n = 1;
    if (n > 5)
        n = 5;
    return (1000 << (n - 1)) / 73; /* 0x422e0: 2 ^ (n - 1) steps a tile, a tick each */
}

/* ---- the files ---- */

static bool write_to(const char *dir, const char *name, const void *d, size_t n)
{
    char path[48];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(d, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    return ok;
}

static bool read_from(const char *dir, const char *name, void *d, size_t n)
{
    char path[48];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("TACTICAL: cannot open %s\n", path);
        return false;
    }
    const bool ok = fread(d, 1, n, f) == n;
    fclose(f);
    if (!ok)
        printf("TACTICAL: couldnt read %s\n", path);
    return ok;
}

static bool copy_file(const char *name, const char *dir)
{
    char from[32], to[48];
    snprintf(from, sizeof(from), "missdat/%s", name);
    snprintf(to, sizeof(to), "%s/%s", dir, name);
    FILE *in = fopen(from, "rb");
    if (!in)
        return false;
    FILE *out = fopen(to, "wb");
    uint8_t *buf = malloc(1024);
    bool ok = out != NULL && buf != NULL;
    for (size_t n; ok && (n = fread(buf, 1, 1024, in)) > 0;)
        ok = fwrite(buf, 1, n, out) == n;
    free(buf);
    fclose(in);
    if (out)
        ok = fclose(out) == 0 && ok;
    return ok;
}

/* 0x287e7: GEOSCAPE's files, as they go with a saved game */
static const char *const geo_files[26] = {
    "loc.dat", "craft.dat", "soldier.dat", "base.dat", "project.dat", "research.dat",
    "product.dat", "lease.dat", "bprod.dat", "transfer.dat", "purchase.dat", "missions.dat",
    "diplom.dat", "alien.dat", "xcom.dat", "up.dat", "facil.dat", "astore.dat", "aknow.dat",
    "xbases.dat", "zonal.dat", "acts.dat", "uiglob.dat", "liglob.dat", "iglob.dat", "inter.dat",
};

#define SMOKBIT_SIZE 0x4e2
#define SMOKREF_SIZE 0xe10
#define WGLOB_WORDS 22

/* 0x2c6a0: the battle into dir */
static bool save_battle(const char *dir)
{
    for (int i = 0; i < 26; ++i)
        if (!copy_file(geo_files[i], dir))
            return false;
    const size_t tiles = (size_t)tc_wl * tc_h;
    uint8_t *bits = malloc(SMOKBIT_SIZE + SMOKREF_SIZE), *refs = bits + SMOKBIT_SIZE;
    if (!bits)
        return false;
    tc_clouds_io(bits, SMOKBIT_SIZE, refs, false);
    uint8_t bglob[2], w[WGLOB_WORDS * 2];
    tc_sky_light(bglob);
    int16_t s[7];
    tc_end_scores(s, false);
    const int v[16] = {tc_halfturn, tc_turn, tc_w, tc_l, tc_h, tc_wl, tc_h - 1, tc_node_count, 0,
                       s[0], s[1], s[2], s[3], s[4], s[5], s[6]};
    for (int i = 0; i < 16; ++i)
        put16(w + i * 2, v[i]);
    for (int i = 0; i < 6; ++i)
        put16(w + 32 + i * 2, tc_opt[i]);
    const bool ok =
           write_to(dir, "geodata.dat", tc_geodata, sizeof(tc_geodata)) &&
           write_to(dir, "smokbit.dat", bits, SMOKBIT_SIZE) &&
           write_to(dir, "smokref.dat", refs, SMOKREF_SIZE) &&
           write_to(dir, "misdata.dat", tc_mission, sizeof(tc_mission)) &&
           write_to(dir, "map.dat", tc_map, tiles * 4) &&
           write_to(dir, "sourcemp.dat", tc_light, tiles + 4) &&
           write_to(dir, "termp.dat", tc_light2, tiles + 4) &&
           write_to(dir, "seemap.dat", tc_seen, tiles) &&
           write_to(dir, "routes.dat", tc_nodes, (size_t)tc_node_count * 24) &&
           write_to(dir, "unitpos.dat", tc_unipos, sizeof(tc_unipos)) &&
           write_to(dir, "unitref.dat", tc_uniref, sizeof(tc_uniref)) &&
           write_to(dir, "obpos.dat", tc_obpos, sizeof(tc_obpos)) &&
           write_to(dir, "bglob.dat", bglob, sizeof(bglob)) &&
           write_to(dir, "wglob.dat", w, sizeof(w));
    free(bits);
    return ok;
}

/* 0x2f2c8: MISSDAT/SAVEINFO.DAT's flag, MISSDAT/DIRECT.DAT's directory */
const char *tc_saved_dir(void)
{
    static char dir[16];
    uint8_t si[0x28];
    FILE *f = fopen("missdat/saveinfo.dat", "rb");
    if (!f)
        return NULL;
    const bool flag = fread(si, 1, sizeof(si), f) == sizeof(si) && tc_le16(si + 0x26);
    fclose(f);
    if (!flag)
        return NULL;
    f = fopen("missdat/direct.dat", "rb");
    if (!f)
        return NULL;
    const size_t n = fread(dir, 1, sizeof(dir) - 1, f);
    fclose(f);
    dir[n] = 0;
    return dir[0] ? dir : NULL;
}

static uint8_t wglob[WGLOB_WORDS * 2];

/* 0x2cfd0's map, the light, what is seen, the nodes and WGLOB.DAT */
bool tc_load_map(const char *dir)
{
    const size_t tiles = (size_t)tc_wl * tc_h;
    if (!read_from(dir, "wglob.dat", wglob, sizeof(wglob)))
        return false;
    tc_node_count = tc_le16(wglob + 14);
    if (tc_le16(wglob + 4) != tc_w || tc_le16(wglob + 6) != tc_l || tc_le16(wglob + 8) != tc_h ||
        tc_node_count < 0 || tc_node_count > 250)
        return false;
    tc_halfturn = tc_le16(wglob);
    tc_turn = tc_le16(wglob + 2);
    for (int i = 0; i < 6; ++i)
        tc_opt[i] = tc_le16(wglob + 32 + i * 2);
    return read_from(dir, "map.dat", tc_map, tiles * 4) &&
           read_from(dir, "sourcemp.dat", tc_light, tiles + 4) &&
           read_from(dir, "termp.dat", tc_light2, tiles + 4) &&
           read_from(dir, "seemap.dat", tc_seen, tiles) &&
           (!tc_node_count || read_from(dir, "routes.dat", tc_nodes, (size_t)tc_node_count * 24));
}

bool tc_load_units(const char *dir)
{
    return read_from(dir, "unitpos.dat", tc_unipos, sizeof(tc_unipos)) &&
           read_from(dir, "unitref.dat", tc_uniref, sizeof(tc_uniref)) &&
           read_from(dir, "obpos.dat", tc_obpos, sizeof(tc_obpos));
}

/* the smoke and the scores (the options with the map) */
void tc_load_rest(const char *dir)
{
    uint8_t *bits = malloc(SMOKBIT_SIZE + SMOKREF_SIZE), *refs = bits + SMOKBIT_SIZE;
    if (bits && read_from(dir, "smokbit.dat", bits, SMOKBIT_SIZE) &&
        read_from(dir, "smokref.dat", refs, SMOKREF_SIZE))
        tc_clouds_io(bits, SMOKBIT_SIZE, refs, true);
    free(bits);
    int16_t s[7];
    for (int i = 0; i < 7; ++i)
        s[i] = (int16_t)tc_le16(wglob + 18 + i * 2);
    tc_end_scores(s, true);
}

/* ---- the screens ---- */

typedef struct { int y, x, h, w; } rect_t;
static rect_t buttons[12]; /* 0x36810's, 0x36a50 */
static int button_n;

static void button(int y, int x, int h, int w, int c, const char *s)
{
    tc_button(y, x, h, w, c, s);
    if (button_n < 12)
        buttons[button_n++] = (rect_t){y, x, h, w};
}

/* 0x36a50: 1.. the button clicked, 0 none */
static int button_hit(int mx, int my)
{
    for (int i = 0; i < button_n; ++i)
        if (mx >= buttons[i].x && mx < buttons[i].x + buttons[i].w && my >= buttons[i].y &&
            my < buttons[i].y + buttons[i].h)
            return i + 1;
    return 0;
}

/* 0x36cf0's tables */
typedef struct { int n, sel; int16_t r[6][4]; } choice_t;

static bool choice_read(long at, choice_t *c)
{
    uint8_t b[2 + 2 + 6 * 8];
    if (!tc_org_read(at, b, sizeof(b)))
        return false;
    c->n = tc_le16(b);
    if (c->n < 1 || c->n > 6)
        return false;
    for (int i = 0; i < c->n; ++i)
        for (int k = 0; k < 4; ++k)
            c->r[i][k] = (int16_t)tc_le16(b + 4 + i * 8 + k * 2);
    return true;
}

/* 0x36cf0: a row of buttons, the one held under the mouse chosen */
static void choices(choice_t *c, int dy, int dx, int col, int mx, int my, bool held)
{
    for (int i = 0; i < c->n; ++i) {
        const int y = c->r[i][0] + dy, h = c->r[i][1], x = c->r[i][2] + dx, w = c->r[i][3];
        if (held && mx >= x && mx < x + w && my >= y && my < y + h)
            c->sel = i;
    }
    for (int i = 0; i < c->n; ++i) {
        const int y = c->r[i][0] + dy, h = c->r[i][1], x = c->r[i][2] + dx, w = c->r[i][3];
        int a = col, b = col + 8;
        for (int r = 0; r < 2; ++r) {
            const int x0 = x + r, y0 = y + r, x1 = x + w - 1 - r, y1 = y + h - 1 - r;
            for (int k = x0; k <= x1; ++k) {
                gs_fb[y0 * GS_W + k] = (uint8_t)a;
                gs_fb[y1 * GS_W + k] = (uint8_t)b;
            }
            for (int j = y0; j <= y1; ++j) {
                gs_fb[j * GS_W + x0] = (uint8_t)a;
                gs_fb[j * GS_W + x1] = (uint8_t)b;
            }
            a += 2, b -= 2;
        }
        for (int j = y + 2; j < y + h - 2; ++j)
            memset(gs_fb + j * GS_W + x + 2, a, (size_t)(w - 4));
        const char s[2] = {(char)('1' + i), 0};
        tc_text_center(x + w / 2, y + h / 2 - 4, (uint8_t)col, s, false);
        if (i == c->sel)
            for (int j = y; j < y + h; ++j)
                for (int k = x; k < x + w; ++k)
                    gs_fb[j * GS_W + k] = (uint8_t)(2 * col + 9 - gs_fb[j * GS_W + k]);
    }
}

typedef struct { uint8_t b[0x28]; } slot_t;

/* 0x2c5c0: the slots' SAVEINFO.DAT */
static void slots_read(slot_t *slots)
{
    for (int i = 0; i < 10; ++i) {
        char path[32];
        snprintf(path, sizeof(path), "game_%d/saveinfo.dat", i + 1);
        memset(&slots[i], 0, sizeof(slots[i]));
        FILE *f = fopen(path, "rb");
        if (!f)
            continue;
        if (fread(slots[i].b, 1, sizeof(slots[i].b), f) != sizeof(slots[i].b))
            memset(&slots[i], 0, sizeof(slots[i]));
        fclose(f);
    }
}

/* a text, the x after it */
static int text_at(int x, int y, const char *s)
{
    tc_text(x, y, 1, s, false);
    return x + tc_text_width(s, false);
}

static bool lang_big(void) { return tc_mission[0xa8] == 0; } /* 0x72d9c */

/* 0x2bd90's screen: 0x2c080 the slots */
static void save_draw(const slot_t *slots)
{
    button_n = 0;
    tc_box_back(0, 0, 0xc8, 0x140, 0);
    tc_text_center(0xa0, 8, 0xf0, tc_str(87), lang_big());
    tc_text(0x24, 0x18, 1, tc_str(89), false);
    tc_text(0xc3, 0x18, 1, tc_str(90), false);
    tc_text(0xe1, 0x18, 1, tc_str(91), false);
    for (int i = 0; i < 10; ++i) {
        const int y = 0x20 + 14 * i;
        char s[32];
        snprintf(s, sizeof(s), "%d", i + 1);
        button(y, 0x0a, 0x0c, 0x18, 0x81, s);
        const uint8_t *b = slots[i].b;
        if (!tc_le16(b))
            continue;
        char name[27];
        memcpy(name, b + 2, 26);
        name[26] = 0;
        tc_text(0x24, y + 2, 1, name, false);
        snprintf(s, sizeof(s), "%d", tc_le16(b + 0x22));
        int x = text_at(0xc3, y + 2, s);
        snprintf(s, sizeof(s), ":%02d", tc_le16(b + 0x24));
        text_at(x, y + 2, s);
        const int day = tc_le16(b + 0x20);
        snprintf(s, sizeof(s), "%d", day);
        x = text_at(0xe1, y + 2, s);
        const int suffix = day == 1 || day == 21 || day == 31 ? 92
                         : day == 2 || day == 22             ? 93
                         : day == 3 || day == 23             ? 94
                                                             : 95;
        text_at(x, y + 2, tc_str(suffix));
        const int month = tc_le16(b + 0x1e);
        if (month >= 0 && month < 12)
            text_at(0xff, y + 2, tc_str(96 + month));
        snprintf(s, sizeof(s), "%d", tc_le16(b + 0x1c));
        text_at(0x11d, y + 2, s);
    }
    button(0xac, 0x78, 0x10, 0x50, 0x81, tc_str(88));
}

/* 0x2c370: a name typed in place, Enter ends */
static void name_edit(char *name, int max, int x, int y)
{
    const int w = max * 6 + 6, h = 8;
    size_t len = strlen(name);
    gs_input in = {0};
    const uint32_t start = plat_ms();
    for (bool done = false; !done && plat_running();) {
        plat_poll(&in);
        const bool shift = in.keys[42] || in.keys[54];
        for (int i = 0; i < in.pressed_count && !done; ++i) {
            const int k = in.pressed[i];
            if (k == 28 || k == 96) {
                done = true;
                break;
            }
            if (k == 14 && len)
                name[--len] = 0;
            const char ch = gs_key_char(k, shift);
            if (ch && (int)len < max - 1) {
                name[len++] = ch;
                name[len] = 0;
            }
            if (tc_text_width(name, false) > (max - 1) * 6 && len)
                name[--len] = 0;
        }
        for (int j = y; j < y + h && j < GS_H; ++j)
            memset(gs_fb + j * GS_W + x, 0, (size_t)(x + w <= GS_W ? w : GS_W - x));
        const uint32_t t = (plat_ms() - start) * 70 / 1000;
        const bool cursor = t < 10 || ((t - 10) / 6) % 2 == 1;
        tc_text(x, y, 0x10, name, false);
        if (cursor)
            tc_text(x + tc_text_width(name, false), y, 0x10, "*", false);
        gs_ui_present(&in);
    }
}

/* 0x2bd90: a slot chosen, its name typed, the battle saved there */
static void save_screen(void)
{
    slot_t slots[10]; /* 0x8e3a4 */
    slots_read(slots);
    save_draw(slots);
    gs_input in = {0};
    unsigned held = ~0u;
    int pick = 0;
    while (plat_running() && !pick) {
        plat_poll(&in);
        gs_ui_present(&in);
        const unsigned clicked = in.buttons & ~held;
        held = in.buttons;
        if (clicked & GS_MOUSE_LEFT)
            pick = button_hit(in.mouse_x, in.mouse_y);
    }
    if (pick < 1 || pick > 10)
        return;
    slot_t *s = &slots[pick - 1];
    char name[27];
    memcpy(name, s->b + 2, 26);
    name[26] = 0;
    if (!read_from("missdat", "saveinfo.dat", s->b, sizeof(s->b)))
        memset(s->b, 0, sizeof(s->b));
    put16(s->b, 1);
    put16(s->b + 0x26, 1);
    save_draw(slots);
    name_edit(name, 0x1a, 0x24, 14 * pick + 20);
    memset(s->b + 2, 0, 26);
    memcpy(s->b + 2, name, strlen(name));
    char dir[16];
    snprintf(dir, sizeof(dir), "game_%d", pick);
    if (!save_battle(dir) || !write_to(dir, "saveinfo.dat", s->b, sizeof(s->b)))
        puts("TACTICAL: cannot save the game.");
}

/* 0x2b840: the options */
void tc_options(void)
{
    static const long at[5] = {0x72e98L, 0x72ec4L, 0x72ed8L, 0x72f0cL, 0x72f40L};
    choice_t c[5];
    for (int i = 0; i < 5; ++i)
        if (!choice_read(at[i], &c[i]))
            return;
    c[0].sel = 5 - tc_opt[TC_OPT_SCROLL];
    c[1].sel = tc_opt[TC_OPT_SCROLL_TYPE];
    c[2].sel = tc_opt[TC_OPT_FIRE] - 1;
    c[3].sel = 5 - tc_opt[TC_OPT_XCOM];
    c[4].sel = 5 - tc_opt[TC_OPT_ALIENS];
    button_n = 0;
    tc_box_back(0, 0, 0xc8, 0x140, 6);
    tc_text_center(0xa0, 0x10, 1, tc_str(78), true);
    tc_text(0x10, 0x20, 1, tc_str(79), false);
    tc_text(0x96, 0x20, 1, tc_str(80), false);
    tc_text(0xb6, 0x2d, 1, tc_str(81), false);
    tc_text(0xb6, 0x3d, 1, tc_str(82), false);
    tc_text(0x10, 0x4a, 1, tc_str(83), false);
    tc_text(0x10, 0x6a, 1, tc_str(84), false);
    tc_text(0x10, 0x8a, 1, tc_str(85), false);
    button(0xae, 0x10, 0x10, 0x78, 1, tc_str(77));
    button(0xae, 0xb8, 0x10, 0x78, 1, tc_str(86));
    gs_input in = {0};
    unsigned held = ~0u;
    int pick = 0;
    while (plat_running() && !pick) {
        plat_poll(&in);
        const bool down = (in.buttons & GS_MOUSE_LEFT) && held != ~0u;
        const int mx = in.mouse_x, my = in.mouse_y;
        choices(&c[0], 0x2a, 0x10, 1, mx, my, down);
        choices(&c[1], 0x2a, 0x96, 1, mx, my, down);
        choices(&c[2], 0x54, 0x10, 1, mx, my, down);
        choices(&c[3], 0x74, 0x10, 1, mx, my, down);
        choices(&c[4], 0x94, 0x10, 1, mx, my, down);
        gs_ui_present(&in);
        const unsigned clicked = in.buttons & ~held;
        held = in.buttons;
        if (clicked & GS_MOUSE_LEFT)
            pick = button_hit(mx, my);
    }
    if (pick == 2)
        save_screen();
    tc_opt[TC_OPT_SCROLL] = 5 - c[0].sel;
    tc_opt[TC_OPT_FIRE] = c[2].sel + 1;
    tc_opt[TC_OPT_XCOM] = 5 - c[3].sel;
    tc_opt[TC_OPT_MOVE] = tc_opt[TC_OPT_XCOM];
    tc_opt[TC_OPT_ALIENS] = 5 - c[4].sel;
    tc_opt[TC_OPT_SCROLL_TYPE] = c[1].sel;
}
