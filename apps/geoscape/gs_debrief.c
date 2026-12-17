/*
 * Back from TACTICAL (geoscape "1"), as the original GEOSCAPE.EXE takes a
 * battle's outcome (its 0x14a10): MISSDAT/MISSION2.DAT with UNITPOS.DAT,
 * UNIREF2.DAT and OBPOS2.DAT as TACTICAL left them (0x30ce0): the soldiers' deaths,
 * wounds, missions, kills and experience, the tanks back in the stores, the
 * craft lost, the site gone, what was recovered into the base (live aliens
 * kept where there is containment), the UFO's parts; then the debriefing
 * with its score (0x31c90), the promotions (0x333c0) and the craft equipped
 * again from the stores (0x33de0).
 *
 * A base's defence: the base lost or what it lost (gs_basedef.c).
 *
 * Cydonia: its second stage lost, or its first stage lost, end the game
 * (gs_end.c); its second stage won is the game won.
 *
 * Its first stage won (0x14ac3): the second stage written (gs_battle.c,
 * 0x35490), its briefing, and back to TACTICAL (gs_cydonia_next()).
 *
 * IGLOB.DAT's counts are made again when the state is written (gs_save.c).
 * Not as in the original: the random numbers.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, SOLDIER_SIZE = 68, BASE_SIZE = 292,
    SOLDIERS = 250, LOCS = 50, CRAFTS = 50, ASTORE_SIZE = 12, ASTORES = 50,
    UNIPOS_SIZE = 14, UNIREF_SIZE = 124, OBPOS_SIZE = 16, OBDATA_SIZE = 54,
    UNIPOS_MAX = 80, UNIREF_MAX = 80, OBPOS_MAX = 170, MISSION_SIZE = 0xaa,
};

/* MISSION.DAT */
enum {
    M_TYPE = 0x14, M_PAIRS = 0x16, M_CRAFT_LOST = 0x46, M_SITE = 0x4c, M_CRAFT = 0x4d,
    M_STAGE = 0x4e, M_CRASH = 0x4f,
};

/* strings (the original's numbers less 1) */
enum {
    STR_OK = 76, STR_ITEM = 97, STR_QUANTITY = 127, STR_TOTAL = 160, STR_SCORE_ROW = 208,
    STR_UFO_PARTS = 221, STR_BASE_PARTS = 222, STR_BASE = 267, STR_NAME = 320,
    STR_RATING = 697, STR_SCORE = 703, STR_NEW_RANK = 818, STR_PROMOTIONS = 819,
    STR_NO_CONTAINMENT = 854, STR_ELERIUM = 895, STR_NO_EQUIPMENT = 911,
    STR_NO_CANNON = 908, STR_NO_ROCKETS = 909, STR_NO_BLASTER = 910, STR_RANK = 568,
};

static uint8_t mission[MISSION_SIZE];
static uint8_t *unipos, *uniref, *obpos, *obdata;
static int elerium; /* 0x6ede4 */
static bool died_note; /* live aliens with no containment */
static bool cydonia_next; /* Cydonia's second stage written: to TACTICAL */

bool gs_cydonia_next(void)
{
    const bool r = cydonia_next;
    cydonia_next = false;
    return r;
}

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static unsigned getu16(const uint8_t *p) { return (unsigned)(p[0] | p[1] << 8); }
static void add16(uint8_t *p, int v) { gs_put16(p, (unsigned)(get16(p) + v)); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }
static uint8_t *soldier(int i) { return gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE; }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }

static bool read_into(const char *path, uint8_t *dst, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    const bool ok = fread(dst, 1, max, f) > 0;
    fclose(f);
    return ok;
}

/* ---- the outcome (0x30ce0) ---- */

/* an experience's weight: 1..4 */
static int bracket(int e)
{
    return e > 10 ? 4 : e > 5 ? 3 : e > 2 ? 2 : 1;
}

static void train(uint8_t *s, int field, int e)
{
    if (!e)
        return;
    const int n = bracket(e);
    s[field] = (uint8_t)(s[field] + gs_rand(n) + n / 2);
}

/* the first stats, by the original's sums (as it has them) */
static void grow(uint8_t *s, int field, int cap, int base_field, int div)
{
    const int16_t v = (int16_t)(cap - s[base_field] + s[field]);
    if (v)
        s[field] = (uint8_t)(s[field] + gs_rand(v / div + 2));
}

static void trooper_back(const uint8_t *p, const uint8_t *u)
{
    if (u[0x28] == 0xff)
        return;
    uint8_t *s = soldier(u[0x28]);
    if (!u[0x0d] || !(p[10] & 2)) {
        gs_put16(s, 0xffff); /* killed */
        return;
    }
    add16(s + 0x08, 1);
    gs_put16(s + 0x0a, getu16(u + 0x4e));
    add16(s + 0x0e, 1);
    const int16_t e = (int16_t)(u[0x50] + u[0x51] + u[0x52] + u[0x55] + u[0x54]);
    if (e) {
        if (get16(s) == 0)
            gs_put16(s, 1);
        grow(s, 0x35, 0x50, 0x2a, 10);
        grow(s, 0x36, 0x3c, 0x2b, 10);
        grow(s, 0x39, 0x46, 0x2e, 10);
        grow(s, 0x37, 0x64, 0x2c, 15);
    }
    if (s[0x2d] + s[0x38] < 100)
        train(s, 0x38, u[0x50]);
    if (s[0x2f] + s[0x3a] < 120)
        train(s, 0x3a, u[0x51]);
    if (s[0x31] + s[0x3c] < 120)
        train(s, 0x3c, u[0x52]);
    if (s[0x30] + s[0x3b] < 120)
        train(s, 0x3b, u[0x53]);
    if (s[0x33] < 100)
        train(s, 0x33, u[0x54]);
    if (s[0x34] - s[0x3d] > 1 && u[0x55] > gs_rand(10))
        s[0x3d]++;
    if (u[0x0d] < u[0x1a]) { /* wounded: days to heal, out of the craft */
        const int n = (uint16_t)(u[0x1a] - u[0x0d]);
        gs_put16(s + 0x0c, (unsigned)(gs_rand(n) + n / 2));
        gs_put16(s + 0x06, getu16(s + 0x04));
        gs_put16(s + 0x04, 0xffff);
    }
}

static bool containment(const uint8_t *b)
{
    for (int x = 0; x < 6; ++x)
        for (int y = 0; y < 6; ++y)
            if (b[0x16 + x * 6 + y] == 8 && b[0x3a + x * 6 + y] == 0)
                return true;
    return false;
}

/* a live alien into ALIEN containment's records (ASTORE.DAT) */
static void keep_alien(int item, const uint8_t *r, int base_loc)
{
    uint8_t *a = gs_state[GS_F_ASTORE].data;
    for (int i = 0; i < ASTORES; ++i, a += ASTORE_SIZE) {
        if (a[0])
            continue;
        a[0] = (uint8_t)(item - 0x31);
        a[1] = r[0x0a];
        a[2] = (uint8_t)base_loc;
        a[0x0b] = 0;
        if ((int8_t)a[1] == 2) {
            const int zone = get16(craft(loc(mission[M_SITE])[1]) + 0x1e);
            a[3] = (uint8_t)zone;
            const uint8_t *m = gs_state[GS_F_MISSIONS].data;
            for (int k = 1; k < 8; ++k)
                a[3 + k] = m[zone * 56 + (k - 1) * 8];
        }
        return;
    }
}

static bool recover(int base_idx, int base_loc)
{
    uint8_t *b = base(base_idx);
    bool died = false;
    elerium = 0;
    for (int i = 0; i < OBPOS_MAX; ++i) {
        const uint8_t *r = obpos + i * OBPOS_SIZE;
        int item = (int8_t)r[0];
        if (item == -1 || item == 0x3b || item == 0x3c)
            continue;
        if (item == 0x42) {
            item = 0x3b;
        } else if (item == 0x3e) {
            item = 0x3c;
        } else {
            if (item >= 0x32 && item <= 0x3a && (r[0x0c] & 8)) {
                if (containment(b)) {
                    keep_alien(item, r, base_loc);
                    continue;
                }
                died = true;
            }
            if ((item >= 0x1f && item <= 0x21) || item >= 0x3d)
                continue;
        }
        uint8_t *n = b + 0x7e + item * 2;
        if (getu16(n) >= 0x7d00)
            continue;
        if (obdata[item * OBDATA_SIZE + 0x31] && get16(r + 6) != -1)
            continue;
        if (item == 0x2d) {
            add16(n, 50);
            ++elerium;
        } else {
            add16(n, 1);
        }
    }
    for (int i = 0; i < 10; ++i) { /* the UFO's parts */
        unsigned v = getu16(mission + i * 2);
        if (!v)
            continue;
        if (i == 8)
            gs_put16(mission + i * 2, v /= 5);
        add16(b + 0x100 + i * 2, (int)v);
    }
    return died;
}

static void outcome(void)
{
    const int type = get16(mission + M_TYPE), stage = mission[M_STAGE];
    const int craft_loc = mission[M_CRAFT], site = mission[M_SITE];
    int base_loc, c = -1;
    if (type == 2) {
        base_loc = craft_loc;
    } else {
        c = loc(craft_loc)[1];
        base_loc = get16(craft(c) + 0x1a);
    }
    const int base_idx = loc(base_loc)[1];
    uint8_t *b = base(base_idx);
    const uint8_t *p = unipos;
    for (int i = 0, r = 0; i < UNIPOS_MAX; ++i, p += UNIPOS_SIZE) {
        if ((p[10] & 4) && (p[10] & 0x18))
            continue; /* a tank's other squares */
        const uint8_t *u = uniref + (r < UNIREF_MAX ? r : UNIREF_MAX - 1) * UNIREF_SIZE;
        ++r;
        if (p[9]) { /* on the aliens' side */
            if (u[0x28] != 0xff)
                gs_put16(soldier(u[0x28]), 0xffff);
        } else if (p[10] & 4) { /* a tank */
            if (!(p[10] & 2))
                continue;
            add16(b + 0x74 + u[0x2e] * 2, 1);
            if (u[0x2e] == 0)
                add16(b + 0x11a, u[0x76]);
            if (u[0x2e] == 1)
                add16(b + 0x11c, u[0x76]);
            if (u[0x2e] == 4)
                add16(b + 0x11e, u[0x76]);
        } else {
            trooper_back(p, u);
        }
    }
    if (type == 2) { /* the base lost, or what it lost */
        gs_base_after_defence(base_loc, mission, stage < 2);
    } else if (stage >= 2) { /* all lost */
        loc(craft_loc)[0] = 0;
        if (c >= 0) {
            uint8_t v[2] = {0, 0};
            gs_put16(mission + M_CRAFT_LOST, 1);
            if (gs_org_read(0x6211c + (int8_t)craft(c)[0] * 28, v, 2))
                memcpy(mission + M_CRAFT_LOST + 2, v, 2);
            craft(c)[0] = 0xff;
        }
    }
    bool done = false;
    if (type < 1) {
        if (stage == 1 || stage == 3) {
            done = true;
            loc(site)[0] = 0;
            craft(loc(site)[1])[0] = 0xff;
        } else {
            gs_put16(loc(site) + 6, 1); /* the site goes at the next step */
        }
        if (mission[M_CRASH]) {
            loc(site)[0] = 0;
            craft(loc(site)[1])[0] = 0xff;
            done = true;
        }
    }
    if (type == 3 && (stage == 1 || get16(mission + 0x26))) {
        loc(site)[0] = 0;
        done = true;
    }
    if (type == 1) {
        loc(site)[0] = 0;
        craft(loc(site)[1])[0] = 0xff;
        done = true;
    }
    if (done) /* the crafts on their way to it go home */
        for (int l = 0; l < LOCS; ++l) {
            const uint8_t *e = loc(l);
            if (e[0] == 2 && craft(e[1])[4] == 1 && get16(craft(e[1]) + 0x10) == site)
                gs_craft_go_home(l);
        }
    if (recover(base_idx, base_loc))
        died_note = true;
}

/* ---- the screens ---- */

enum { STR_RANKS = 327, STR_TITLES_UFO = 196 };

/* the original's colours: glyph value 1 on them */
static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static void wait_ok(gs_input *in, int x, int y, int w, int h)
{
    unsigned prev = ~0u;
    for (;;) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        if (!plat_running())
            return;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return;
        if ((clicked & GS_MOUSE_LEFT) && gs_ui_inside(x, y, w, h, in))
            return;
    }
}

/* lines of at most w pixels, broken at spaces, centred in [x, x + w) */
static int centred(const gs_font *f, int x, int w, int y, int step, uint8_t color, const char *s)
{
    char line[128];
    while (*s) {
        size_t n = 0, cut = 0;
        while (s[n] && s[n] != '\n' && n + 1 < sizeof(line)) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (gs_text_width(f, line) > w)
                break;
            if (s[n] == ' ')
                cut = n;
            ++n;
        }
        if (s[n] && s[n] != '\n' && cut)
            n = cut;
        line[n] = 0;
        gs_ui_text_center(f, x, w, y, color, line);
        s += n;
        while (*s == ' ' || *s == '\n')
            ++s;
        y += step;
    }
    return y;
}

/* text, then its x after it */
static int text_at(const gs_font *f, int x, int y, int color, const char *s)
{
    gs_draw_text(f, x, y, ink(color), s);
    return x + gs_text_width(f, s);
}

/* '.' up to column `to` (0x275e0), by the small font's advance */
static int dots(int x, int to, int y, int color)
{
    const int step = gs_text_width(&gs_small, "."); /* the original's advance of '.', 2 */
    while (x < to) {
        gs_draw_text(&gs_small, x, y, ink(color), ".");
        x += step;
    }
    return x;
}

/* as the original's 0x38f90: 2 pixels after a group's last digit */
static int number_at(int x, int y, int color, int v)
{
    return gs_ui_number(&gs_small, x, y, ink(color), v);
}

/* a message over the screen: its frame, its words, OK */
static void message(gs_input *in, int x, int y, int w, int h, int frame, int text_y,
                    const char *s, int ok_y)
{
    gs_ui_window(x, y, w, h, frame + 2);
    centred(&gs_big, 40, 240, text_y, 16, ink(0x86), s);
    gs_ui_button(100, ok_y, 120, 18, gs_str(&gs_text, STR_OK), 0x86);
    wait_ok(in, 100, ok_y, 120, 18);
}

/* the score's row: name, its count and its points */
static int score_row(int y, const char *label, int count, int points)
{
    const int x = number_at(dots(text_at(&gs_small, 16, y, 0xf0, label), 200, y, 0xf0), y, 0x8b, count);
    number_at(dots(x, 260, y, 0xf0), y, 0x8b, points);
    return y + 8;
}

/* the debriefing (0x31c90): the battle's rows, what was found, the total
 * and the rating; the score then added to the month's (XCOM.DAT) */
static void debriefing(gs_input *in, int month)
{
    static const int16_t parts_points[10] = {20, 5, 1, 2, 2, 2, 2, 2, 1, 1};
    const int type = get16(mission + M_TYPE);
    int stage = mission[M_STAGE] > 2 ? 2 : mission[M_STAGE];
    if (type == 3 && get16(mission + 0x26) == 1)
        stage = 1;
    gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
    uint8_t titles[18 * 2];
    int title = 0;
    if (gs_org_read(0x67a4c, titles, sizeof(titles)))
        title = get16(titles + (type * 3 + stage) * 2) - 1;
    text_at(&gs_big, 16, 8, 0x86, gs_str(&gs_text, title));
    text_at(&gs_small, 16, 24, 0x86, gs_str(&gs_text, STR_ITEM));
    text_at(&gs_small, 200, 24, 0x86, gs_str(&gs_text, STR_QUANTITY));
    text_at(&gs_small, 260, 24, 0x86, gs_str(&gs_text, STR_SCORE));
    int y = 32, total = 0;
    for (int i = 0; i < 13; ++i) {
        const int n = get16(mission + M_PAIRS + i * 4), pts = get16(mission + M_PAIRS + i * 4 + 2);
        if (!n)
            continue;
        y = score_row(y, gs_str(&gs_text, STR_SCORE_ROW + i), n, pts);
        total += pts;
    }
    bool parts = false;
    for (int i = 0; i < 9; ++i)
        parts = parts || get16(mission + i * 2);
    if (parts) {
        y += 4;
        text_at(&gs_small, 16, y, 0x86, gs_str(&gs_text, type < 2 ? STR_UFO_PARTS : STR_BASE_PARTS));
        y += 8;
        uint8_t names[20];
        const bool have = gs_org_read(0x66188, names, sizeof(names));
        for (int i = 0; i < 10; ++i) {
            const int n = get16(mission + i * 2);
            if (!n)
                continue;
            const int pts = parts_points[i] * n;
            total += pts;
            if (y < 0xa4)
                y = score_row(y, have ? gs_str(&gs_text, get16(names + i * 2) - 1) : "", n, pts);
        }
    }
    if (elerium) {
        y = score_row(y, gs_str(&gs_text, STR_ELERIUM), elerium * 50, elerium * 5);
        total += elerium * 5;
    }
    y += 4;
    const int x = text_at(&gs_small, 16, y, 0x86, gs_str(&gs_text, STR_TOTAL));
    number_at(dots(x, 260, y, 0x86), y, 0x86, total);
    const int rating = total > 500 ? 4 : total > 200 ? 3 : total > 0 ? 2 : total > -200 ? 1 : 0;
    const int rx = text_at(&gs_small, 64, 180, 0x86, gs_str(&gs_text, STR_RATING));
    text_at(&gs_small, rx, 180, 0x86, gs_str(&gs_text, STR_RATING + 1 + rating));
    gs_ui_button(16, 180, 40, 12, gs_str(&gs_text, STR_OK), 0xf0);
    wait_ok(in, 16, 180, 40, 12);
    const uint8_t *e = loc(mission[M_CRAFT]);
    gs_xcom_score(get16(e + 2), get16(e + 4), total, month);
}

/* a soldier's worth for a promotion (0x336c0) */
static int worth(const uint8_t *s)
{
    int v = (10 - s[0x34] - s[0x3d]) * 40 + (s[0x2a] + s[0x35]) * 3 + (s[0x2b] + s[0x36]) * 2 +
            (s[0x37] + s[0x2c]) * 2 + (s[0x2e] + s[0x39]) + (s[0x2d] + s[0x38]) * 4 +
            (s[0x3a] + s[0x2f]) * 6 + (s[0x3b] + s[0x30]) + (s[0x31] + s[0x3c]);
    if (s[0x33])
        v += s[0x32] + s[0x33] * 2;
    v += (int16_t)(get16(s + 8) + get16(s + 0x0a)) * 10;
    return (int16_t)v;
}

/* the best of a rank, -1 if none */
static int best(int rank)
{
    int who = -1, top = -1;
    for (int i = 0; i < SOLDIERS; ++i) {
        const uint8_t *s = soldier(i);
        if (get16(s) != rank)
            continue;
        const int w = worth(s);
        if (w > top) {
            top = w;
            who = i;
        }
    }
    return who;
}

static void promote(int i, int rank, int add)
{
    uint8_t *s = soldier(i);
    gs_put16(s, (unsigned)rank);
    s[0x41] = 1;
    add16(s + 0x0e, add);
}

static void promotions_header(const gs_list *l) /* 0x33927 */
{
    gs_ui_text_center(&gs_big, 0, 320, l->y + 8, ink(0x86), gs_str(&gs_text, STR_PROMOTIONS));
    text_at(&gs_small, l->x + 16, l->y + 32, 0xf0, gs_str(&gs_text, STR_NAME));
    text_at(&gs_small, l->x + 130, l->y + 32, 0xf0, gs_str(&gs_text, STR_NEW_RANK));
    text_at(&gs_small, l->x + 200, l->y + 32, 0xf0, gs_str(&gs_text, STR_BASE));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, STR_OK), 0xf0);
}

static void promotions_row(const gs_list *l, int i, int y) /* 0x33a20 */
{
    const uint8_t *s = soldier(i);
    char name[26] = {0}, where[17] = {0};
    memcpy(name, s + 0x10, 25);
    const int bl = get16(s + 2);
    if (bl >= 0 && bl < LOCS && loc(bl)[0] == 3)
        memcpy(where, base(loc(bl)[1]), 16);
    text_at(&gs_small, l->x + 16, y, 0x8b, name);
    text_at(&gs_small, l->x + 130, y, 0x8b, gs_str(&gs_text, STR_RANKS + get16(s)));
    text_at(&gs_small, l->x + 200, y, 0x8b, where);
}

/* the promotions (0x337a0) in the original's list window (0x24c00): the
 * soldiers promoted, scrolled by its arrows, the window opened in steps
 * from 128,90 at each showing, until OK */
static void promotions_screen(gs_input *in)
{
    int16_t items[SOLDIERS];
    int n = 0;
    for (int i = 0; i < SOLDIERS; ++i) {
        const uint8_t *s = soldier(i);
        if (get16(s) != -1 && s[0x41])
            items[n++] = (int16_t)i;
    }
    int first = 0;
    while (plat_running()) {
        gs_ui_back("GEOGRAPH/BACK01.SCR");
        gs_load_palette(0, gs_palette); /* the original's 44bf0(1) */
        gs_ui_palette(0);
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xf0, .row_h = 8,
                           .top = 32, .bottom = 176, .count = n, .items = items,
                           .header = promotions_header, .row = promotions_row,
                           .buttons = 1, .button = {{16, 176, 288, 16}},
                           .open_steps = 20, .open_x = 128, .open_y = 90, .open_w = 32,
                           .open_h = 20};
        if (gs_ui_list(in, &l, &first).button)
            return;
    }
}

/* 0x333c0: a commander from 30 soldiers, a colonel for each 23, a captain
 * for each 11, a sergeant for each 5, each the best of the rank below */
static void promotions(gs_input *in)
{
    int n = 0, by_rank[6] = {0};
    for (int i = 0; i < SOLDIERS; ++i) {
        uint8_t *s = soldier(i);
        const int r = get16(s);
        if (r == -1)
            continue;
        s[0x41] = 0;
        ++n;
        if (r >= 2 && r <= 5)
            by_rank[r]++;
    }
    int promoted = 0, i;
    if (!by_rank[5] && n >= 30 && (i = best(4)) >= 0) {
        promote(i, 5, 10);
        by_rank[4]--;
        promoted++;
    }
    while (n / 23 > by_rank[4] && (i = best(3)) >= 0) {
        promote(i, 4, 7);
        by_rank[4]++;
        by_rank[3]--;
        promoted++;
    }
    while (n / 11 > by_rank[3] && (i = best(2)) >= 0) {
        promote(i, 3, 4);
        by_rank[3]++;
        by_rank[2]--;
        promoted++;
    }
    while (n / 5 > by_rank[2] && (i = best(1)) >= 0) {
        promote(i, 2, 2);
        by_rank[2]++;
        promoted++;
    }
    if (promoted)
        promotions_screen(in);
}

/* a craft's equipment and its tanks' ammunition again from the stores */
static void equip(uint8_t *c, uint8_t *b, bool *items, bool *cannon, bool *rockets, bool *blaster)
{
    for (int i = 0; i < 55; ++i) {
        uint8_t *n = b + 0x74 + i * 2;
        if ((int)getu16(n) < c[0x2c + i]) {
            c[0x2c + i] = n[0];
            gs_put16(n, 0);
            *items = true;
        } else {
            add16(n, -c[0x2c + i]);
        }
    }
    static const struct { int craft, stock, tanks, per; } ammo[3] = {
        {0x2c, 0x11a, 0x74, 30}, {0x2d, 0x11c, 0x76, 8}, {0x30, 0x11e, 0x7c, 8}};
    bool *flags[3] = {cannon, rockets, blaster};
    for (int k = 0; k < 3; ++k) {
        const int have = c[ammo[k].craft];
        if (!have)
            continue;
        if ((int)getu16(b + ammo[k].stock) < have * ammo[k].per) {
            add16(b + ammo[k].tanks, have);
            *flags[k] = true;
            c[ammo[k].craft] = (uint8_t)(get16(b + ammo[k].stock) / ammo[k].per);
            add16(b + ammo[k].tanks, -c[ammo[k].craft]);
        }
        add16(b + ammo[k].stock, -c[ammo[k].craft] * ammo[k].per);
    }
}

/* 0x33de0: the craft (a base's: its crafts) equipped again; what lacked */
static void reequip(gs_input *in)
{
    const int type = get16(mission + M_TYPE);
    int base_loc = mission[M_CRAFT];
    if (type != 2)
        base_loc = get16(craft(loc(mission[M_CRAFT])[1]) + 0x1a);
    bool items = false, cannon = false, rockets = false, blaster = false;
    if (mission[M_STAGE] < 2) {
        uint8_t *b = base(loc(base_loc)[1]);
        if (type == 2) {
            for (int l = 0; l < LOCS; ++l) {
                const uint8_t *e = loc(l);
                if (e[0] != 2)
                    continue;
                uint8_t *c = craft(e[1]);
                const int st = get16(c + 0x2a);
                if (get16(c + 0x1a) == base_loc && st != 1 && st != -1)
                    equip(c, b, &items, &cannon, &rockets, &blaster);
            }
        } else {
            equip(craft(loc(mission[M_CRAFT])[1]), b, &items, &cannon, &rockets, &blaster);
        }
    }
    if (!items && !cannon && !rockets && !blaster)
        return;
    gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
    int y = 20;
    if (items) {
        centred(&gs_big, 40, 240, y, 16, ink(0x86), gs_str(&gs_text, STR_NO_EQUIPMENT));
        y = 0x34;
    }
    if (cannon) {
        centred(&gs_big, 40, 240, y, 16, ink(0x86), gs_str(&gs_text, STR_NO_CANNON));
        y += 0x20;
    }
    if (rockets) {
        centred(&gs_big, 40, 240, y, 16, ink(0x86), gs_str(&gs_text, STR_NO_ROCKETS));
        y += 0x20;
    }
    if (blaster)
        centred(&gs_big, 40, 240, y, 16, ink(0x86), gs_str(&gs_text, STR_NO_BLASTER));
    gs_ui_button(100, 174, 120, 18, gs_str(&gs_text, STR_OK), 0x86);
    wait_ok(in, 100, 174, 120, 18);
}

/* geoscape "1" (0x14a10): false when there is no battle to take */
bool gs_after_battle(gs_input *in, int month)
{
    if (!read_into("MISSDAT/MISSION2.DAT", mission, sizeof(mission)))
        return false;
    const int type = get16(mission + M_TYPE);
    if (type == 5 || (type == 4 && mission[M_STAGE] > 1)) { /* Cydonia's end (0x14a84) */
        gs_end_game(in, type == 5 && mission[M_STAGE] == 1 ? 3 : 2);
        return true;
    }
    if (type == 4) { /* Cydonia's first stage won: its second (0x35490) */
        gs_music_play(GS_MUSIC_CYDONIA);
        if (gs_battle_cydonia2(mission)) {
            gs_craft_cydonia_briefing(in, 2, mission[M_CRAFT]);
            cydonia_next = true;
        } else {
            puts("GEOSCAPE: the battle cannot be written to MISSDAT.");
        }
        return true;
    }
    if (type > 3)
        return false;
    size_t size = 0;
    obdata = gs_load_file("GEODATA/OBDATA.DAT", &size);
    unipos = calloc(UNIPOS_MAX, UNIPOS_SIZE);
    uniref = calloc(UNIREF_MAX, UNIREF_SIZE);
    obpos = calloc(OBPOS_MAX, OBPOS_SIZE);
    bool ok = obdata && size >= 80 * OBDATA_SIZE && unipos && uniref && obpos;
    if (ok) {
        memset(obpos, 0xff, OBPOS_MAX * OBPOS_SIZE);
        read_into("MISSDAT/UNITPOS.DAT", unipos, UNIPOS_MAX * UNIPOS_SIZE); /* 0x60724 */
        read_into("MISSDAT/UNIREF2.DAT", uniref, UNIREF_MAX * UNIREF_SIZE);
        read_into("MISSDAT/OBPOS2.DAT", obpos, OBPOS_MAX * OBPOS_SIZE);
        gs_ui_back("GEOGRAPH/BACK01.SCR");
        memcpy(gs_fb, gs_back, GS_W * GS_H);
        gs_ui_palette(0);
        died_note = false;
        outcome();
        if (died_note) {
            message(in, 32, 20, 256, 160, 0xd6, 64, gs_str(&gs_text, STR_NO_CONTAINMENT), 154);
            add16(mission + M_PAIRS + 4, 1);
            add16(mission + M_PAIRS + 8, -1);
        }
        debriefing(in, month);
        promotions(in);
        reequip(in);
    }
    free(unipos);
    free(uniref);
    free(obpos);
    free(obdata);
    unipos = uniref = obpos = obdata = NULL;
    return ok;
}
