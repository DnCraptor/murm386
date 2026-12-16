/*
 * The month's end, as the original GEOSCAPE.EXE's 0x226f0 runs it (after
 * the alien missions' part, gs_missions_month):
 *
 * - the funds: each country's last month's funding (DIPLOM.DAT 0x04 +
 *   month * 2, in thousands) paid; its new funding changed by 5..20 % when
 *   the aliens' points there (ALIEN.DAT) plus a 20th of their total, and
 *   X-COM's (XCOM.DAT) plus a 10th of its total and of the research score
 *   (UIGLOB.DAT 0x18), differ by more than 30 and a random number below the
 *   higher one exceeds the lower; a rise held to the country's most (0x22);
 *   a country that signed a pact with the aliens (0x1e) leaves (0x02: 0);
 * - the new month's points cleared; the maintenance (facilities built from
 *   FACIL.DAT 0x05, 1000 each, engineers 25000, scientists 30000, a
 *   Skyranger 500000, an Interceptor 600000, soldiers 20000) taken from the
 *   funds, into LIGLOB.DAT's last month's maintenance and spending; the
 *   new month's balance;
 * - the monthly report ("Месячный отчет проекта": the month, the rating:
 *   X-COM's points less the aliens', its word, the council's words, the
 *   debt's warning, the countries that raised or cut their funding or left,
 *   the funding's change); two bad months in a row, or a debt over 1000000
 *   two months in a row, end the game;
 * - the psionic training (0x242d0): the soldiers training at a base with a
 *   psionic laboratory (10 places each) gain 16..24, 5..12 or 1..3 of
 *   psionic strength by what they have;
 * - one month in five or so, an alien base revealed by secret agents ("Агенты
 *   Х-команды обнаружили базу пришельцев в ...");
 * - the pacts' flags cleared, 5 Secs.
 *
 * As the original's code reads, a base's empty square (0xFF) passes its
 * check for a facility (a signed byte against 0xFF) and costs FACIL.DAT's
 * entry -1's maintenance: the byte before FACIL.DAT, PRODUCT.DAT's last
 * entry's 0x09; kept so.
 *
 * After the report, when there are psionic laboratories, their screen
 * (0x24446): the bases that have them; a base's soldiers (0x24650) with
 * their psionic strength (once known), skill and the month's gain, a click
 * putting one into training or out of it, up to the base's places.
 *
 * The game lost at the month's end: gs_end.c (0x22450). The two months'
 * flags of a bad rating and of debt are kept for the session, as the
 * original keeps them.
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, SOLDIER_SIZE = 68, BASE_SIZE = 292, DIPLOM_SIZE = 36,
    FACIL_SIZE = 16, MONTH_SIZE = 31 * 4,
    LOCS = 50, SOLDIERS = 250, BASES = 8, COUNTRIES = 16,
    LOC_CRAFT = 2, LOC_ABASE = 4,
};

enum {
    STR_REPORT = 704, STR_MONTH = 705, STR_MONTHS = 626, STR_RATING = 718, STR_RATINGS = 698,
    STR_COUNCIL = 706, STR_FIRED = 709, STR_DEBT = 720, STR_AND = 712, STR_UP_ONE = 710,
    STR_UP_MANY = 711, STR_DOWN_ONE = 713, STR_DOWN_MANY = 714, STR_PACT_ONE = 716,
    STR_PACT_MANY = 717, STR_CHANGE = 719, STR_FOUND = 918, STR_COUNTRY = 601, STR_REGION = 543,
    STR_OK = 76,
};

static bool bad_rating, in_debt; /* the last month's (0x6d37e, 0x6d37c) */

static struct {
    bool due, over, debt, psi;
    int prev, year, rating, council, change;
    int up, down, pacts;
    uint8_t up_list[COUNTRIES], down_list[COUNTRIES], pact_list[COUNTRIES];
    int base_found; /* an alien base revealed: its LOC entry, -1 */
} report;

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static int32_t get32(const uint8_t *p) { return (int32_t)gs_le32(p); }
static void add32(uint8_t *p, int32_t v) { gs_put32(p, (uint32_t)(get32(p) + v)); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *diplom(int i) { return gs_state[GS_F_DIPLOM].data + i * DIPLOM_SIZE; }

/* a base's places of psionic training: 10 a laboratory built (0x242f1) */
static int psi_places(int k)
{
    const uint8_t *b = gs_state[GS_F_BASE].data + k * BASE_SIZE;
    int n = 0;
    if (k < 0 || k >= BASES || (b[0x120] & 1))
        return 0;
    for (int i = 0; i < 36; ++i)
        if (b[0x16 + i] == 14 && !b[0x3a + i])
            n += 10;
    return n;
}

/* the psionic training (0x242d0) */
static void psionics(void)
{
    int places[BASES], labs = 0;
    for (int k = 0; k < BASES; ++k) {
        places[k] = psi_places(k);
        labs += places[k];
    }
    if (!labs)
        return;
    report.psi = true;
    for (int i = 0; i < SOLDIERS; ++i) {
        uint8_t *s = gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE;
        if (get16(s) == -1)
            continue;
        s[0x3f] = 0;
        if (!s[0x40])
            continue;
        const int at = get16(s + 2);
        if (at < 0 || at >= LOCS || loc(at)[1] >= BASES || !places[loc(at)[1]]) {
            s[0x40] = 0;
            continue;
        }
        const int gain = s[0x33] > 50 ? gs_rand(2) + 1 : s[0x33] > 16 ? gs_rand(7) + 5 : gs_rand(8) + 16;
        s[0x3f] = (uint8_t)gain;
        s[0x33] = (uint8_t)(s[0x33] + gain);
    }
}

int gs_month_run(int month, int year, gs_craft_event *ev, int n, int max)
{
    if (!gs_state_loaded() || month < 0 || month > 11)
        return n;
    const int prev = month ? month - 1 : 11;
    uint8_t *xcom = gs_state[GS_F_XCOM].data, *alien = gs_state[GS_F_ALIEN].data;
    uint8_t *lg = gs_state[GS_F_LIGLOB].data, *ui = gs_state[GS_F_UIGLOB].data;
    int x_total = 0, a_total = 0;
    for (int r = 16; r < 31; ++r) { /* the regions' sums */
        x_total += get32(xcom + prev * MONTH_SIZE + r * 4);
        a_total += get32(alien + prev * MONTH_SIZE + r * 4);
    }
    x_total += (uint16_t)get16(ui + 0x18 + prev * 2);
    const int a_part = a_total / 20, x_part = x_total / 10;
    memset(&report, 0, sizeof(report));
    report.base_found = -1;
    for (int c = 0; c < COUNTRIES; ++c) { /* the funding */
        uint8_t *d = diplom(c);
        const int last = get16(d + 4 + prev * 2);
        add32(lg, last * 1000);
        if (year == 1999 && month == 0) {
            gs_put16(d + 4 + month * 2, (unsigned)last);
            continue;
        }
        gs_put16(d + 0x1c, 0);
        if (!get16(d + 2))
            continue;
        if (get16(d + 0x1e)) { /* a pact: it leaves */
            report.pact_list[report.pacts++] = (uint8_t)c;
            gs_put16(d + 2, 0);
            gs_put16(d + 0x1c, (unsigned)-last);
        } else {
            int step = (gs_rand(15) + 5) * last / 100;
            const int a = (int16_t)(get32(alien + prev * MONTH_SIZE + c * 4) + a_part);
            const int x = (int16_t)(get32(xcom + prev * MONTH_SIZE + c * 4) + x_part);
            if (a > x + 30) {
                if ((int)gs_rand((uint16_t)a) > x && step) {
                    gs_put16(d + 0x1c, (unsigned)-step);
                    report.down_list[report.down++] = (uint8_t)c;
                }
            } else if (x > a + 30 && (int)gs_rand((uint16_t)x) > a) {
                if (last + step > get16(d + 0x22))
                    step = get16(d + 0x22) - last;
                gs_put16(d + 0x1c, (unsigned)step);
                if (step)
                    report.up_list[report.up++] = (uint8_t)c;
            }
        }
        gs_put16(d + 4 + month * 2, (unsigned)(last + get16(d + 0x1c)));
    }
    memset(xcom + month * MONTH_SIZE, 0, MONTH_SIZE);
    memset(alien + month * MONTH_SIZE, 0, MONTH_SIZE);
    gs_put16(ui + 0x18 + month * 2, 0);

    /* the maintenance */
    uint8_t *spent = lg + 4 + prev * 4, *upkeep = lg + 0x34 + prev * 4;
    gs_put32(upkeep, 0);
    const uint8_t *facil = gs_state[GS_F_FACIL].data;
    const uint8_t *before = gs_state[GS_F_PRODUCT].data + 34 * 18 + 9; /* FACIL.DAT's -1 */
    for (int k = 0; k < BASES; ++k) {
        const uint8_t *b = gs_state[GS_F_BASE].data + k * BASE_SIZE;
        if (b[0x120] & 1)
            continue;
        for (int i = 0; i < 36; ++i) {
            const int t = (int8_t)b[0x16 + i];
            if (b[0x3a + i] || t >= 0x11)
                continue;
            const int cost = (t < 0 ? *before : facil[t * FACIL_SIZE + 5]) * 1000;
            add32(lg, -cost);
            add32(upkeep, cost);
        }
        add32(upkeep, b[0x5e] * 25000);
        add32(lg, -b[0x5e] * 25000);
        add32(upkeep, b[0x5f] * 30000);
        add32(lg, -b[0x5f] * 30000);
    }
    for (int l = 0; l < LOCS; ++l) {
        const uint8_t *e = loc(l);
        if (e[0] != LOC_CRAFT)
            continue;
        const int type = gs_state[GS_F_CRAFT].data[e[1] * CRAFT_SIZE];
        const int cost = type == 0 ? 500000 : type == 3 ? 600000 : 0;
        add32(lg, -cost);
        add32(upkeep, cost);
    }
    int soldiers = 0;
    for (int i = 0; i < SOLDIERS; ++i)
        soldiers += get16(gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE) != -1;
    add32(upkeep, soldiers * 20000);
    add32(lg, -soldiers * 20000);
    add32(spent, get32(upkeep));
    gs_put32(lg + 0x64 + month * 4, (uint32_t)get32(lg));
    gs_put32(lg + 4 + month * 4, 0);
    if (year == 1999 && month == 0)
        goto done;

    /* the report */
    report.due = true;
    report.prev = prev;
    report.year = year;
    report.rating = x_total - a_total;
    const int bar = gs_difficulty() * 100 - 900;
    report.council = report.rating > 500 ? 1 : report.rating > bar ? 0 : 2;
    if (bad_rating && report.rating <= bar) {
        report.over = true;
        report.up = report.down = report.pacts = 0;
    }
    bad_rating = report.rating <= bar;
    if (!report.over) {
        if (get32(lg) < -1000000) {
            report.debt = true;
            if (in_debt) {
                report.over = true;
                report.up = report.down = report.pacts = 0;
            }
            in_debt = true;
        } else {
            in_debt = false;
        }
    }
    for (int c = 0; c < COUNTRIES; ++c)
        report.change += get16(diplom(c) + 0x1c);
    report.change *= 1000;
    if (!report.over)
        psionics();
    if (gs_rand(100) <= 20 && !report.over)
        for (int l = 0; l < LOCS; ++l) {
            uint8_t *e = loc(l);
            if (e[0] != LOC_ABASE || !(e[0x10] & 1))
                continue;
            e[0x10] &= (uint8_t)~1;
            report.base_found = l;
            break;
        }
done:
    for (int c = 0; c < COUNTRIES; ++c)
        gs_put16(diplom(c) + 0x1e, 0);
    if (n < max)
        ev[n++] = (gs_craft_event){GS_CRAFT_EV_MONTH, -1, -1, false, 0, 0, 0};
    return n;
}

/* ------------------------------------------------------------- windows */

static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static const char *str_id(int id) { return gs_str(&gs_text, id > 0 ? id - 1 : 0); }

/* small text from x 16 in lines of at most 310 pixels; the next y */
static int para(int y, const char *s)
{
    char line[128];
    while (*s) {
        size_t len = 0, cut = 0;
        while (s[len] && len + 1 < sizeof(line)) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (gs_text_width(&gs_small, line) > 310)
                break;
            if (s[len] == ' ')
                cut = len;
            ++len;
        }
        if (s[len] && cut)
            len = cut;
        line[len] = 0;
        gs_draw_text(&gs_small, 16, y, ink(0x8b), line);
        y += 8;
        s += len;
        while (*s == ' ')
            ++s;
    }
    return y;
}

/* big text from y in lines of at most 300 pixels, centred on 160 */
static void centred(int y, const char *s, uint8_t color)
{
    char line[128];
    while (*s) {
        size_t len = 0, cut = 0;
        while (s[len] && len + 1 < sizeof(line)) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (gs_text_width(&gs_big, line) > 300)
                break;
            if (s[len] == ' ')
                cut = len;
            ++len;
        }
        if (s[len] && cut)
            len = cut;
        line[len] = 0;
        gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, line) / 2, y, color, line);
        y += 16;
        s += len;
        while (*s == ' ')
            ++s;
    }
}

/* "A, B и C" and the words after them */
static void countries(char *s, size_t size, const uint8_t *list, int n, int one, int many)
{
    s[0] = 0;
    for (int i = 0; i < n; ++i) {
        size_t len = strlen(s);
        snprintf(s + len, size - len, "%s%s", str_id(get16(diplom(list[i]))),
                 i + 1 < n - 1 ? ", " : i + 1 == n - 1 ? gs_str(&gs_text, STR_AND) : "");
    }
    const size_t len = strlen(s);
    snprintf(s + len, size - len, "%s", gs_str(&gs_text, n > 1 ? many : one));
}

/* ------------------------------------------------- the psionic training */

enum { STR_UNKNOWN = 51, STR_NAME = 68, STR_YES = 279, STR_NO = 280, STR_PSI = 792 };

typedef struct {
    int loc, places, trained;
} psi_ctx;

static uint8_t *soldier(int i) { return gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE; }

/* lines one under another, 8 apart */
static void lines(int x, int y, uint8_t color, const char *s)
{
    char line[64];
    while (*s) {
        size_t n = 0;
        while (s[n] && s[n] != '\n' && n + 1 < sizeof(line)) {
            line[n] = s[n];
            ++n;
        }
        line[n] = 0;
        gs_draw_text(&gs_small, x, y, color, line);
        y += 8;
        s += n;
        if (*s == '\n')
            ++s;
    }
}

static void psi_header(const gs_list *l) /* 0x2475e */
{
    const psi_ctx *c = l->ctx;
    const char *t = gs_str(&gs_text, STR_PSI);
    gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, l->y + 8, ink(0xdb), t);
    t = gs_str(&gs_text, STR_PSI + 1);
    gs_draw_text(&gs_small, 10, l->y + 24, ink(0xdb), t);
    gs_ui_number(&gs_small, 10 + gs_text_width(&gs_small, t), l->y + 24, ink(0xd1),
                 c->places - c->trained);
    gs_draw_text(&gs_small, 10, l->y + 40, ink(0xdb), gs_str(&gs_text, STR_NAME));
    lines(124, l->y + 32, ink(0xdb), gs_str(&gs_text, STR_PSI + 2));
    lines(188, l->y + 32, ink(0xdb), gs_str(&gs_text, STR_PSI + 3));
    lines(270, l->y + 32, ink(0xdb), gs_str(&gs_text, STR_PSI + 5));
    gs_ui_button(80, 174, 160, 14, gs_str(&gs_text, STR_OK), 0xdb);
}

static void psi_row(const gs_list *l, int item, int y) /* 0x2491e */
{
    (void)l;
    const uint8_t *so = soldier(item);
    const uint8_t c = ink(so[0x40] ? 0xd6 : 0xf7);
    char s[32];
    snprintf(s, sizeof(s), "%.25s", (const char *)so + 0x10);
    gs_draw_text(&gs_small, 10, y, c, s);
    if (so[0x33]) {
        gs_ui_number(&gs_small, 140, y, c, so[0x32]);
    } else {
        gs_draw_text(&gs_small, 124, y, c, gs_str(&gs_text, STR_UNKNOWN));
    }
    /* the skill, "/+" (0x606d0) and the month's gain, as 0x38f90 draws them */
    int x = gs_ui_number(&gs_small, 204, y, c, so[0x33]);
    gs_draw_text(&gs_small, x, y, c, "/+");
    gs_ui_number(&gs_small, x + gs_text_width(&gs_small, "/+"), y, c, so[0x3f]);
    gs_draw_text(&gs_small, 276, y, c, gs_str(&gs_text, so[0x40] ? STR_YES : STR_NO));
}

/* a base's soldiers in training or out (0x24650) */
static void psi_base(gs_input *in, int at)
{
    psi_ctx c = {at, psi_places(loc(at)[1]), 0};
    int first = 0;
    while (plat_running()) {
        int16_t items[SOLDIERS];
        int n = 0;
        c.trained = 0;
        for (int i = 0; i < SOLDIERS; ++i) {
            const uint8_t *so = soldier(i);
            if (get16(so) == -1 || get16(so + 2) != at || so[0x29] == 1)
                continue;
            items[n++] = (int16_t)i;
            c.trained += so[0x40] != 0;
        }
        gs_ui_back("GEOGRAPH/BACK01.SCR");
        gs_ui_palette(7); /* the original's 8th */
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                           .top = 44, .bottom = 172, .count = n, .items = items,
                           .header = psi_header, .row = psi_row, .buttons = 1,
                           .button = {{80, 174, 160, 14}}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button || p.item < 0)
            return;
        uint8_t *so = soldier(p.item);
        if (so[0x40])
            so[0x40] = 0;
        else if (c.trained < c.places)
            so[0x40] = 1;
    }
}

/* the bases with psionic laboratories (0x24429) */
static void psi_screen(gs_input *in)
{
    while (plat_running()) {
        gs_load_palette(1, gs_palette); /* the original's 2nd */
        plat_set_palette(gs_palette, 0, 256);
        gs_ui_back("GEOGRAPH/BACK01.SCR");
        memcpy(gs_fb, gs_back, GS_W * GS_H);
        gs_ui_palette(7);
        gs_ui_window(0, 0, 320, 200, 0xf7 + 2);
        const char *t = gs_str(&gs_text, STR_PSI);
        gs_draw_text(&gs_big, 160 - gs_text_width(&gs_big, t) / 2, 16, ink(0xdb), t);
        gs_ui_button(80, 174, 160, 14, gs_str(&gs_text, STR_OK), 0xdb);
        int list[LOCS], n = 0;
        for (int l = 0; l < LOCS && n < 8; ++l) {
            const uint8_t *e = loc(l);
            if (e[0] != 3 || !psi_places(e[1]))
                continue;
            char s[20];
            snprintf(s, sizeof(s), "%.16s", (const char *)gs_state[GS_F_BASE].data + e[1] * BASE_SIZE);
            gs_ui_button(80, 40 + 16 * n, 160, 14, s, 0xf7);
            list[n++] = l;
        }
        unsigned prev = ~0u;
        int pick = -2;
        while (pick == -2 && plat_running()) {
            plat_poll(in);
            gs_ui_present(in);
            const unsigned clicked = in->buttons & ~prev;
            prev = in->buttons;
            for (int i = 0; i < in->pressed_count; ++i)
                if (in->pressed[i] == GS_KEY_ESC)
                    pick = -1;
            if (!(clicked & GS_MOUSE_LEFT) || in->mouse_x < 80 || in->mouse_x >= 240)
                continue;
            if (in->mouse_y >= 174 && in->mouse_y < 188)
                pick = -1;
            for (int k = 0; k < n; ++k)
                if (in->mouse_y >= 40 + 16 * k && in->mouse_y < 54 + 16 * k)
                    pick = list[k];
        }
        if (pick < 0)
            break;
        psi_base(in, pick);
    }
    memset(gs_fb, 0, GS_W * GS_H);
    gs_load_palette(0, gs_palette); /* 0x2462b */
    plat_set_palette(gs_palette, 0, 256);
}

bool gs_month_show(gs_input *in)
{
    if (!report.due)
        return false;
    report.due = false;
    char s[512];
    const uint8_t hi = ink(0xf0), lo = ink(0x8b);
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(3); /* the original's 4th */
    gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
    gs_draw_text(&gs_big, 16, 8, hi, gs_str(&gs_text, STR_REPORT));
    const char *label = gs_str(&gs_text, STR_MONTH);
    gs_draw_text(&gs_small, 16, 24, hi, label);
    int x = 16 + gs_text_width(&gs_small, label);
    const char *name = gs_str(&gs_text, STR_MONTHS + report.prev);
    gs_draw_text(&gs_small, x, 24, lo, name);
    /* 0x22f16: the year 6 pixels on, the rating and 4 more, numbers as
       0x38f90 draws them */
    gs_ui_number(&gs_small, x + gs_text_width(&gs_small, name) + 6, 24, lo, report.year);
    label = gs_str(&gs_text, STR_RATING);
    gs_draw_text(&gs_small, 125, 24, hi, label);
    x = gs_ui_number(&gs_small, 125 + gs_text_width(&gs_small, label), 24, lo, report.rating) + 4;
    const int bar = gs_difficulty() * 100 - 900, r = report.rating;
    const int word = r > 500 ? 4 : r > 0 ? 3 : r > bar ? 2 : r > bar - 300 ? 1 : 0;
    gs_draw_text(&gs_small, x, 24, hi, gs_str(&gs_text, STR_RATINGS + word));
    label = gs_str(&gs_text, STR_CHANGE);
    gs_draw_text(&gs_small, 16, 32, hi, label);
    x = 16 + gs_text_width(&gs_small, label);
    if (report.change > 0) { /* "+" (0x606b4), then the number (0x2365e) */
        gs_draw_text(&gs_small, x, 32, lo, "+");
        x += gs_text_width(&gs_small, "+");
    }
    gs_ui_number(&gs_small, x, 32, lo, report.change);

    int y = para(40, gs_str(&gs_text, report.over && !report.debt ? STR_FIRED
                                                                  : STR_COUNCIL + report.council));
    if (report.debt) {
        y += 2;
        y = para(y, gs_str(&gs_text, report.over ? STR_FIRED : STR_DEBT));
    }
    y += 2;
    if (report.up) {
        countries(s, sizeof(s), report.up_list, report.up, STR_UP_ONE, STR_UP_MANY);
        y = para(y, s);
    }
    y += 2;
    if (report.down) {
        countries(s, sizeof(s), report.down_list, report.down, STR_DOWN_ONE, STR_DOWN_MANY);
        y = para(y, s);
    }
    y += 2;
    if (report.pacts) {
        countries(s, sizeof(s), report.pact_list, report.pacts, STR_PACT_ONE, STR_PACT_MANY);
        para(y, s);
    }
    gs_ui_button(135, 180, 50, 12, gs_str(&gs_text, STR_OK), 0x8b);
    gs_ui_wait_button(in, 135, 180, 50, 12);
    if (report.over) {
        gs_end_game(in, 1); /* 0x236c2 */
        gs_ui_back("GEOGRAPH/BACK01.SCR");
        gs_ui_palette(0);
        return true;
    }
    if (report.psi) /* 0x236d1 */
        psi_screen(in);

    if (report.base_found >= 0) { /* 0x23729 */
        const uint8_t *e = loc(report.base_found);
        const int lon = get16(e + 2), lat = get16(e + 4);
        const int c = gs_ufo_country(lon, lat), z = gs_ufo_zone(lon, lat);
        if (c >= 0)
            snprintf(s, sizeof(s), "%s%s,%s", gs_str(&gs_text, STR_FOUND),
                     gs_str(&gs_text, STR_COUNTRY + c), gs_str(&gs_text, STR_REGION + z));
        else
            snprintf(s, sizeof(s), "%s%s", gs_str(&gs_text, STR_FOUND),
                     gs_str(&gs_text, STR_REGION + z));
        gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
        centred(60, s, hi);
        gs_ui_button(135, 180, 50, 12, gs_str(&gs_text, STR_OK), 0x8b);
        gs_ui_wait_button(in, 135, 180, 50, 12);
    }
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
    return false;
}

/* ------------------------------------------------------------- funding */

static int text_at(const gs_font *f, int x, int y, int color, const char *s)
{
    gs_draw_text(f, x, y, ink(color), s);
    return x + gs_text_width(f, s);
}

/* the original's dots up to x (0x275e0) */
static int dots_to(int x, int to, int y, int color)
{
    const int step = gs_text_width(&gs_small, "."); /* the original's advance of '.', 2 */
    while (x < to) {
        gs_draw_text(&gs_small, x, y, ink(color), ".");
        x += step;
    }
    return x;
}

/* "Международные отношения": the countries' funding this month and its last
 * change (the original's 0x3b490, drawn at once as there) */
void gs_funding(gs_input *in, int month)
{
    if (!gs_state_loaded() || month < 0 || month > 11)
        return;
    gs_ui_back("GEOGRAPH/BACK13.SCR");
    gs_ui_palette(0); /* the original's 1st */
    gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
    gs_draw_text(&gs_big, 32, 8, ink(0xf0), gs_str(&gs_text, 638));
    gs_draw_text(&gs_big, 32, 24, ink(0xf0), gs_str(&gs_text, 639));
    gs_draw_text(&gs_big, 140, 24, ink(0xf0), gs_str(&gs_text, 640));
    gs_draw_text(&gs_big, 200, 24, ink(0xf0), gs_str(&gs_text, 641));
    int total = 0, y = 40;
    for (int c = 0; c < COUNTRIES; ++c, y += 8) {
        const uint8_t *d = diplom(c);
        int x = text_at(&gs_small, 32, y, 0xf0, str_id(get16(d)));
        x = text_at(&gs_small, dots_to(x, 140, y, 0xf0), y, 0xf0, "$");
        const int funds = get16(d + 4 + month * 2) * 1000;
        total += funds;
        x = gs_ui_number(&gs_small, x, y, ink(0x8b), funds); /* 0x3b671 */
        x = dots_to(x, 240, y, 0xf0);
        const int change = get16(d + 0x1c);
        if (change > 0) /* "+" (0x60964) and the number */
            gs_ui_number(&gs_small, text_at(&gs_small, 240, y, 0x8b, "+"), y, ink(0x8b),
                         change * 1000);
        else
            gs_ui_number(&gs_small, 240, y, ink(change ? 0x8b : 0xf0), change * 1000);
    }
    gs_ui_button(135, 180, 50, 12, gs_str(&gs_text, STR_OK), 0xf0);
    int x = text_at(&gs_small, 32, y, 0x86, gs_str(&gs_text, 160));
    x = text_at(&gs_small, dots_to(x, 140, y, 0x86), y, 0x86, "$");
    gs_ui_number(&gs_small, x, y, ink(0x86), total);
    gs_ui_wait_button(in, 135, 180, 50, 12);
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
}
