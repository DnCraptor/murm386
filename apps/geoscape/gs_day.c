/*
 * Every day, as the original GEOSCAPE.EXE's 0x2a470 does it: the bases'
 * facilities built a day further (done: the radars counted again and
 * "Производство <facility> в <base> завершено"), the research a day
 * further (each project's hours less its scientists; done: "Исследование
 * завершено" once a day, then the project's consequences, 0x2dc10), the
 * soldiers' wounds a day nearer healed. The alien bases' part of that day
 * is gs_missions_day (gs_ufo.c).
 *
 * A project done (0x2dc10): its points to this month's score; an alien's
 * interrogation (RESEARCH.DAT 0x03: the race) gives an UFOpaedia entry of
 * the rank's kind at random, and the race's entry; the topic's own entry
 * (0x06, 0x07); then the original's tree of what it opens: new research
 * (RESEARCH.DAT 0x12), new manufacture (PRODUCT.DAT 0x10), new facilities
 * (FACIL.DAT 0x0c bit 2); "Вы должны исследовать ... чтобы ..." for the
 * weapons that need their ammunition's research; "Мы можем исследовать"
 * (always shown) and "Мы можем производить".
 *
 * The state is changed at once; the windows are shown after the clock's
 * step (GS_CRAFT_EV_DAY), in the original's order.
 *
 * "ОТЧЕТ" shows the UFOpaedia's articles of the day's projects (0x448b0);
 * "Новое исследование" and "Производить" open the base's research and
 * manufacture.
 *
 * The facility's window opens in steps as the original's (0x2a668); the
 * research windows are drawn at once, as there.
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum {
    SOLDIER_SIZE = 68, BASE_SIZE = 292, PROJECT_SIZE = 288, RESEARCH_SIZE = 22,
    UP_SIZE = 12, PRODUCT_SIZE = 18, FACIL_SIZE = 16,
    SOLDIERS = 250, BASES = 8, TOPICS = 96, UPS = 113, PRODUCTS = 35, NEW = 4,
    SHOWS = 48,
};

enum {
    STR_BUILT = 177, STR_AT = 178, STR_DONE = 179, STR_RESEARCHED = 181, STR_REPORT = 182,
    STR_CAN_RESEARCH = 183, STR_CAN_MAKE = 184, STR_MUST = 42, STR_TO = 916,
    STR_NEW_RESEARCH = 726, STR_MAKE = 727, STR_OK = 76,
};

enum { SHOW_FACILITY, SHOW_RESEARCHED, SHOW_ARTICLE, SHOW_MUST, SHOW_RESEARCH, SHOW_MAKE };

typedef struct {
    uint8_t kind, base, topic, facility;
    uint8_t list[NEW];
} show;

static show shows[SHOWS];
static int n_shows;
static uint8_t new_research[NEW], new_make[NEW];

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static uint8_t *topic(int t) { return gs_state[GS_F_RESEARCH].data + t * RESEARCH_SIZE; }
static uint8_t *up(int i) { return gs_state[GS_F_UP].data + i * UP_SIZE; }
static uint8_t *product(int i) { return gs_state[GS_F_PRODUCT].data + i * PRODUCT_SIZE; }
static uint8_t *facil(int t) { return gs_state[GS_F_FACIL].data + t * FACIL_SIZE; }
static bool researched(int t) { return topic(t)[0x0a] & 1; }

static show *add_show(int kind)
{
    if (n_shows == SHOWS)
        return NULL;
    show *s = &shows[n_shows++];
    memset(s, 0xff, sizeof(*s));
    s->kind = (uint8_t)kind;
    return s;
}

/* this month's research score (UIGLOB.DAT 0x18) */
static void score(int month, int points)
{
    uint8_t *p = gs_state[GS_F_UIGLOB].data + 0x18 + month * 2;
    gs_put16(p, (unsigned)(get16(p) + points));
}

/* a research to be told of (0x2e600) */
static void open_research(int t)
{
    if (topic(t)[0x12] & 1)
        return;
    for (int i = 0; i < NEW; ++i)
        if (new_research[i] == 0xff) {
            new_research[i] = (uint8_t)t;
            return;
        }
}

/* an item's manufacture to be told of (0x2e640) */
static void open_make(int cls)
{
    int j = 0;
    while (j < PRODUCTS && product(j)[0x0e] != cls)
        ++j;
    if (j == PRODUCTS || !product(j)[0x10])
        return;
    for (int i = 0; i < NEW; ++i)
        if (new_make[i] == 0xff) {
            new_make[i] = (uint8_t)cls;
            return;
        }
}

/* an UFOpaedia entry of a kind at random (0x2e850) */
static void random_entry(int kind, int month)
{
    int found[UPS], n = 0;
    for (int i = 0; i < UPS; ++i)
        if (up(i)[0] == kind && get16(up(i) + 2) < 100 && !(up(i)[8] & 2))
            found[n++] = i;
    if (!n)
        return;
    score(month, 50);
    up(found[gs_rand(n - 1)])[8] |= 2;
}

/* a project done at base k (0x2dc10); its UFOpaedia entries for the report */
static void completed(int t, int k, int month)
{
    uint8_t *r = topic(t);
    int fac = 0xff;
    score(month, r[8]);
    memset(new_research, 0xff, sizeof(new_research));
    memset(new_make, 0xff, sizeof(new_make));
    if (r[3]) { /* an interrogation */
        const int race = r[3] - 1;
        switch (r[4]) {
        case 3: random_entry(8, month); break;
        case 4: random_entry(5, month); break;
        case 5: random_entry(6, month); open_research(0x29); break;
        }
        if (!(topic(56)[0x12] & 1))
            open_research(0x38);
        if (r[4] < 3 && researched(56) && !(topic(57)[0x12] & 1))
            open_research(0x39);
        if (r[4] == 1 && researched(57) && !(topic(58)[0x12] & 1))
            open_research(0x3a);
        if (race == 2)
            open_research(0x28);
        if (race == 0 && r[4] < 3)
            open_research(0x28);
        const int link = (r[7] - 1) * 2; /* the race's entry */
        for (int i = 0; i < UPS; ++i)
            if (up(i)[0] == 5 && get16(up(i) + 2) == link) {
                if (!(up(i)[8] & 2)) {
                    score(month, 50);
                    show *a = add_show(SHOW_ARTICLE); /* 0x2dd78: when new */
                    if (a)
                        a->topic = (uint8_t)i;
                }
                up(i)[8] |= 2;
                break;
            }
    }
    for (int i = 0; i < UPS; ++i) /* the topic's own entry */
        if (up(i)[0] == r[6] && get16(up(i) + 2) == r[7] && (!r[3] || up(i)[4] == r[4])) {
            up(i)[8] |= 2;
            show *a = add_show(SHOW_ARTICLE); /* 0x2ddf0 */
            if (a)
                a->topic = (uint8_t)i;
            break;
        }
    if ((t == 0x0f || t == 0x11 || t == 0x12 || t == 0x19) && researched(15) &&
        researched(17) && researched(18) && researched(25))
        open_research(0x13);
    if (t == 0x19) {
        open_make(0x58);
        open_research(0x3b);
    }
    if (t == 0x11)
        open_make(0x50);
    if (t == 0x12)
        open_make(0x51);
    if (t == 0x3b)
        open_make(0x5a);
    if (t == 0x3c)
        open_make(0x5b);
    if (t == 0x3d)
        open_make(0x5c);
    if (!(topic(60)[0x12] & 1) && researched(17) && researched(15) && researched(59))
        open_research(0x3c);
    if (!(topic(61)[0x12] & 1) && researched(60) && researched(18))
        open_research(0x3d);
    if (t == 0x13)
        open_research(0x1a);
    if (t == 0x1a) {
        open_research(0x1b);
        open_make(0xcc);
    }
    if (t == 0x1b) {
        open_research(0x1c);
        open_research(0x26);
        open_make(0xc9);
    }
    if (t == 0x26)
        fac = 0x0c;
    if (t == 0x1c)
        open_make(0xca);
    if (t == 0)
        open_research(0x1d);
    if (t == 0x1d) {
        open_research(0x1e);
        open_make(0x1f);
    }
    if (t == 0x1e) {
        open_research(0x1f);
        open_make(0x20);
    }
    if (t == 0x1f) {
        open_research(0x20);
        open_make(0x21);
    }
    if (t == 0x20) {
        open_research(0x23);
        open_make(4);
        open_make(0x0c);
        up(13)[8] |= 2;
    }
    if (t == 0x23)
        fac = 9;
    if (t == 1)
        open_make(0x26);
    if (t == 2)
        open_make(0x27);
    if (t == 0x0e)
        open_make(0x3b);
    if (t == 0x10)
        open_make(0x3d);
    if (researched(10) && researched(11)) {
        open_make(0x37);
        open_make(0x38);
        open_research(0x22);
    }
    if (t == 0x22) {
        open_research(0x25);
        open_make(3);
        open_make(9);
    }
    if (t == 0x25)
        fac = 0x0b;
    if (researched(12) && researched(13)) {
        open_make(0x39);
        open_make(0x3a);
    }
    if (researched(10) && researched(11) && researched(33)) {
        open_make(0x0e);
        open_make(0x5f);
        up(15)[8] |= 2;
    }
    if (researched(4) && researched(5)) {
        open_research(0x21);
        open_make(0x31);
        open_make(0x32);
    }
    if (researched(6) && researched(7)) {
        open_research(0x21);
        open_make(0x33);
        open_make(0x34);
    }
    if (researched(8) && researched(9)) {
        open_make(0x35);
        open_make(0x36);
    }
    if (t == 0x21) {
        open_research(0x24);
        open_make(5);
    }
    if (t == 0x24)
        fac = 0x0a;
    if (researched(33)) {
        open_make(0x0d);
        up(14)[8] |= 2;
    }
    if (t == 0x29)
        fac = 0x0f;
    if (t == 0x28) {
        fac = 0x0e;
        open_research(0x27);
        open_research(3);
    }
    if (t == 0x27)
        fac = 0x0d;
    if (t == 3)
        open_make(0x28);

    /* "you must research the ammunition" (0x2e690) */
    if ((t == 4 || t == 6 || t == 8 || t == 10 || t == 12) && !researched(t + 1)) {
        show *s = add_show(SHOW_MUST);
        if (s)
            s->topic = (uint8_t)t;
    }
    show *s = add_show(SHOW_RESEARCH);
    if (s) {
        memcpy(s->list, new_research, NEW);
        s->base = (uint8_t)k;
    }
    for (int i = 0; i < NEW; ++i) /* told of: open */
        if (new_research[i] != 0xff)
            topic(new_research[i])[0x12] |= 1;
    if (new_make[0] != 0xff || fac != 0xff) {
        s = add_show(SHOW_MAKE);
        if (s) {
            memcpy(s->list, new_make, NEW);
            s->facility = (uint8_t)fac;
            s->base = (uint8_t)k;
        }
        for (int i = 0; i < NEW; ++i)
            for (int j = 0; new_make[i] != 0xff && j < PRODUCTS; ++j)
                if (product(j)[0x0e] == new_make[i]) {
                    product(j)[0x10] = 0;
                    break;
                }
        if (fac != 0xff)
            facil(fac)[0x0c] |= 4;
    }
}

int gs_day_run(int month, gs_craft_event *ev, int n, int max)
{
    if (!gs_state_loaded() || month < 0 || month > 11)
        return n;
    n_shows = 0;
    int last = -1;
    for (int k = 0; k < BASES; ++k) { /* the facilities built */
        uint8_t *b = base(k);
        if (b[0x120] & 1)
            continue;
        for (int i = 0; i < 36; ++i) {
            const uint8_t d = b[0x3a + i];
            if (!d || d == 0xff)
                continue;
            b[0x3a + i] = (uint8_t)(d - 1);
            if (d - 1)
                continue;
            gs_base_radars(k);
            const int t = (int8_t)b[0x16 + i];
            if (t >= 0x11 || t == last)
                continue;
            show *s = add_show(SHOW_FACILITY);
            if (s) {
                s->facility = (uint8_t)t;
                s->base = (uint8_t)k;
            }
            last = t;
        }
    }
    bool told = false;
    for (int k = 0; k < BASES; ++k) { /* the research */
        uint8_t *p = gs_state[GS_F_PROJECT].data + k * PROJECT_SIZE;
        for (int t = 0; t < TOPICS; ++t) {
            const int left = get16(p + t * 2);
            if (!left)
                continue;
            const int sci = p[0xc0 + t];
            if (sci < left) {
                gs_put16(p + t * 2, (unsigned)(left - sci));
                continue;
            }
            gs_put16(p + t * 2, 0);
            p[0xc0 + t] = 0;
            if (!topic(t)[3])
                topic(t)[0x0a] |= 1;
            if (!told) {
                add_show(SHOW_RESEARCHED);
                told = true;
            }
            completed(t, k, month);
        }
    }
    for (int i = 0; i < SOLDIERS; ++i) { /* the wounds */
        uint8_t *s = gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE;
        if (get16(s) != -1 && get16(s + 0x0c))
            gs_put16(s + 0x0c, (unsigned)(get16(s + 0x0c) - 1));
    }
    if (n_shows && n < max)
        ev[n++] = (gs_craft_event){GS_CRAFT_EV_DAY, -1, -1, false, 0, 0, 0};
    return n;
}

/* ------------------------------------------------------------- windows */

static uint8_t ink(int c) { return (uint8_t)(c - 1); }

static const char *str_id(int id) { return gs_str(&gs_text, id > 0 ? id - 1 : 0); }

static int org16(long linear)
{
    uint8_t v[2] = {0, 0};
    gs_org_read(linear, v, 2);
    return get16(v);
}

/* an item's or a craft's name (0x17540) */
static const char *item_name(int cls)
{
    if (cls >= 0xc8)
        return str_id(org16(0x6211a + (cls - 0xc8) * 28));
    const int s = gs_org_item_name(cls);
    return s >= 0 ? gs_str(&gs_text, s) : "";
}

const char *gs_item_name(int cls) { return item_name(cls); }

/* a topic's name (0x19820) */
const char *gs_topic_name(int t, char *s, size_t size)
{
    const uint8_t *r = topic(t);
    if (r[2])
        return item_name(r[2]);
    if (r[3]) {
        snprintf(s, size, "%s%s", str_id(org16(0x66162 + r[3] * 2)),
                 str_id(org16(0x66178 + r[4] * 2)));
        return s;
    }
    return str_id(org16(0x661a8 + r[4] * 2));
}

static void back_to_globe(void)
{
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
}

/* two buttons side by side or one above the other: the one clicked */
static int wait_two(gs_input *in, int x1, int y1, int x2, int y2, int w, int h, bool second)
{
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        const int mx = in->mouse_x, my = in->mouse_y;
        if (mx >= x1 && mx < x1 + w && my >= y1 && my < y1 + h)
            return 1;
        if (second && mx >= x2 && mx < x2 + w && my >= y2 && my < y2 + h)
            return 2;
    }
    return 1;
}

static void base_name(int idx, char *s, size_t size)
{
    snprintf(s, size, "%.16s", (const char *)base(idx));
}

/* a base's screen from a window, in the bases' palette (0x2e371) */
static void base_screen(gs_input *in, void (*screen)(gs_input *, int), int idx)
{
    gs_load_palette(1, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
    screen(in, idx);
    gs_load_palette(0, gs_palette);
    plat_set_palette(gs_palette, 0, 256);
}

bool gs_day_show(gs_input *in)
{
    bool five = false, report = false;
    char s[256], a[64], b[64];
    for (int i = 0; i < n_shows && plat_running(); ++i) {
        const show *w = &shows[i];
        switch (w->kind) {
        case SHOW_FACILITY: /* 0x2a52c */
            base_name(w->base, b, sizeof(b));
            snprintf(s, sizeof(s), "%s%s%s%s%s", gs_str(&gs_text, STR_BUILT),
                     str_id(get16(facil(w->facility))), gs_str(&gs_text, STR_AT), b,
                     gs_str(&gs_text, STR_DONE));
            gs_ui_back("GEOGRAPH/BACK17.SCR");
            gs_ui_palette(6); /* the original's 7th */
            gs_ui_window_open(112, 90, 32, 20, 32, 20, 256, 160, 20, 0xf0 + 2); /* 0x2a668 */
            gs_ui_text_block(&gs_big, 160, 240, 90, 16, ink(0xf0), s);
            gs_ui_button(100, 154, 120, 18, gs_str(&gs_text, STR_OK), 0x86);
            gs_ui_wait_button(in, 100, 154, 120, 18);
            five = true;
            break;
        case SHOW_RESEARCHED: /* 0x2db20 */
            gs_ui_back("GEOGRAPH/BACK05.SCR");
            gs_ui_palette(0);
            gs_ui_window(48, 30, 224, 140, 0xf0 + 2);
            gs_ui_text_center(&gs_big, 0, 320, 88, ink(0xf0), gs_str(&gs_text, STR_RESEARCHED));
            gs_ui_button(64, 146, 80, 14, gs_str(&gs_text, STR_OK), 0x86);
            gs_ui_button(176, 146, 80, 14, gs_str(&gs_text, STR_REPORT), 0x86);
            report = wait_two(in, 64, 146, 176, 146, 80, 14, true) == 2;
            break;
        case SHOW_ARTICLE: /* 0x2dd78, 0x2ddf0: with the report asked */
            if (report)
                gs_ufopaedia_article(in, w->topic);
            break;
        case SHOW_MUST: /* 0x2e690 */
            snprintf(s, sizeof(s), "%s%s%s%s", gs_str(&gs_text, STR_MUST),
                     gs_topic_name(w->topic + 1, a, sizeof(a)), gs_str(&gs_text, STR_TO),
                     gs_topic_name(w->topic, b, sizeof(b)));
            gs_ui_back("GEOGRAPH/BACK05.SCR");
            gs_ui_palette(0);
            gs_ui_window(16, 10, 288, 180, 0xf0 + 2);
            gs_ui_text_block(&gs_big, 160, 268, 90, 16, ink(0xf0), s);
            gs_ui_button(80, 150, 160, 18, gs_str(&gs_text, STR_OK), 0x86);
            gs_ui_wait_button(in, 80, 150, 160, 18);
            break;
        case SHOW_RESEARCH: { /* 0x2e216 */
            gs_ui_back("GEOGRAPH/BACK05.SCR");
            gs_ui_palette(1); /* the original's 2nd */
            gs_ui_window(16, 10, 288, 180, 0xf0 + 2);
            if (w->list[0] != 0xff) {
                gs_ui_text_center(&gs_big, 25, 270, 20, ink(0xf0),
                                  gs_str(&gs_text, STR_CAN_RESEARCH));
                int y = 56;
                for (int k = 0; k < NEW; ++k)
                    if (w->list[k] != 0xff) {
                        gs_ui_text_center(&gs_big, 25, 270, y, ink(0x8b),
                                          gs_topic_name(w->list[k], a, sizeof(a)));
                        y += 16;
                    }
            }
            gs_ui_button(80, 148, 160, 14, gs_str(&gs_text, STR_OK), 0x86);
            gs_ui_button(80, 164, 160, 14, gs_str(&gs_text, STR_NEW_RESEARCH), 0x86);
            if (wait_two(in, 80, 148, 80, 164, 160, 14, true) == 2)
                base_screen(in, gs_research, w->base);
            break;
        }
        case SHOW_MAKE: { /* 0x2e3ae */
            gs_ui_back("GEOGRAPH/BACK17.SCR");
            gs_ui_palette(6);
            gs_ui_window(16, 10, 288, 180, 0xf0 + 2);
            gs_ui_text_center(&gs_big, 25, 270, 20, ink(0xf0), gs_str(&gs_text, STR_CAN_MAKE));
            int y = 56;
            bool items = false;
            for (int k = 0; k < NEW; ++k)
                if (w->list[k] != 0xff) {
                    gs_ui_text_center(&gs_small, 25, 270, y, ink(0x8b), item_name(w->list[k]));
                    y += 16;
                    items = true;
                }
            if (w->facility != 0xff)
                gs_ui_text_center(&gs_big, 25, 270, y, ink(0x8b),
                                  str_id(get16(facil(w->facility))));
            gs_ui_button(80, 148, 160, 14, gs_str(&gs_text, STR_OK), 0x86);
            if (items)
                gs_ui_button(80, 164, 160, 14, gs_str(&gs_text, STR_MAKE), 0x86);
            if (wait_two(in, 80, 148, 80, 164, 160, 14, items) == 2)
                base_screen(in, gs_manufacture, w->base);
            break;
        }
        }
    }
    n_shows = 0;
    back_to_globe();
    return five;
}
