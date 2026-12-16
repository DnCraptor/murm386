/*
 * A base's research and manufacture, as the original GEOSCAPE.EXE's bases'
 * buttons run them.
 *
 * "Исследование" (0x19140): over BACK05 with the 2nd back palette, the
 * projects under way at the base (PROJECT.DAT's hours left), their
 * scientists and progress (0x19140's row: none; unknown until a third is
 * done, then by scientists per 100 hours: poor, average, good,
 * excellent); "Новый проект" lists the topics available (not researched,
 * not under way, their item in the stores or their live alien in the
 * base's containment, 0x198e0), asks (0x1a300), starts the project with
 * its hours at a half of RESEARCH.DAT's and up to as much again (the
 * alien taken out of containment) and gives it scientists (0x19b80: the
 * arrows, within the free scientists and laboratory room); a project's
 * row gives it scientists again.
 *
 * "Производство" (0x1a420): over BACK17 with the 7th back palette, the
 * manufacture under way (BPROD.DAT): engineers, done, ordered, the cost
 * of one and the time left (days/hours); "Новая продукция" lists what can
 * be made (0x1ad90: not under way, PRODUCT.DAT 0x10 clear, the craft's
 * hangar checked), shows its hours, cost, room and materials (0x1b1d0:
 * the workshop room checked, started with the materials there and the
 * money for one), then the engineers and the number to make (0x1b650:
 * the arrows, within the free engineers, workshop room, the hours of one
 * and the hangars; on OK for a new one the materials and the first one's
 * cost paid; "Остановить производство" ends it).
 */
#include "gs.h"

#include <stdio.h>
#include <string.h>

enum {
    BASE_SIZE = 292, LOC_SIZE = 20, PROJECT_SIZE = 288, BPROD_SIZE = 350, RESEARCH_SIZE = 22,
    PRODUCT_SIZE = 18, ASTORE_SIZE = 12, TOPICS = 96, PRODUCTS = 35, LOCS = 50,
};

static int get16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static uint8_t ink(int c) { return (uint8_t)(c - 1); }
static uint8_t *base(int i) { return gs_state[GS_F_BASE].data + i * BASE_SIZE; }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *project(int idx) { return gs_state[GS_F_PROJECT].data + idx * PROJECT_SIZE; }
static uint8_t *bprod(int idx) { return gs_state[GS_F_BPROD].data + idx * BPROD_SIZE; }
static uint8_t *topic(int t) { return gs_state[GS_F_RESEARCH].data + t * RESEARCH_SIZE; }
static uint8_t *product(int i) { return gs_state[GS_F_PRODUCT].data + i * PRODUCT_SIZE; }

static int text_at(const gs_font *f, int x, int y, int color, const char *s)
{
    gs_draw_text(f, x, y, ink(color), s);
    return x + gs_text_width(f, s);
}

/* as the original's 0x38f90: 2 pixels after a group's last digit */
static void number_after(const gs_font *f, int x, int y, int color, long v)
{
    gs_ui_number(f, x, y, ink(color), v);
}

static void centred(const gs_font *f, int y, int color, const char *s)
{
    gs_draw_text(f, 160 - gs_text_width(f, s) / 2, y, ink(color), s);
}

/* small text with '\n' as a new line 8 below */
static void text_lines(int x, int y, int color, const char *s)
{
    char line[64];
    while (*s) {
        size_t n = 0;
        while (s[n] && s[n] != '\n' && n + 1 < sizeof(line)) {
            line[n] = s[n];
            ++n;
        }
        line[n] = 0;
        gs_draw_text(&gs_small, x, y, ink(color), line);
        s += n;
        if (*s == '\n')
            ++s;
        y += 8;
    }
}

static int base_loc_of(int idx)
{
    int l = 0;
    while (l < LOCS && !(loc(l)[0] == 3 && loc(l)[1] == idx))
        ++l;
    return l;
}

static int count_built(int idx, int type)
{
    const uint8_t *b = base(idx);
    int n = 0;
    for (int i = 0; i < 36; ++i)
        n += b[0x16 + i] == type && !b[0x3a + i];
    return n;
}

/* the original's arrow (0x61e2c up, 0x61ee2 down), 13x14, pressed inverted */
static void arrow(bool down, int x, int y, int color, bool pressed)
{
    static uint8_t d[2][182];
    static bool read;
    if (!read)
        read = gs_org_read(0x61e2c, d[0], 182) && gs_org_read(0x61ee2, d[1], 182);
    if (!read)
        return;
    for (int j = 0; j < 14; ++j)
        for (int i = 0; i < 13; ++i)
            gs_fb[(y + j) * GS_W + x + i] =
                (uint8_t)(pressed ? color + 4 - d[down][j * 13 + i] : color + d[down][j * 13 + i]);
}

static bool button_hit(const gs_input *in, int x, int y, int w, int h)
{
    return in->mouse_x >= x && in->mouse_x < x + w && in->mouse_y >= y && in->mouse_y < y + h;
}

/* while the button is held on an arrow: the first step, 35 retraces, then
 * one a retrace (0x19b80, 0x1b650) */
static void arrow_wait(gs_input *in, bool *repeating)
{
    const uint32_t end = plat_ms() + (*repeating ? 14 : 500);
    while (plat_running() && plat_ms() < end) {
        if (*repeating)
            continue;
        plat_poll(in);
        if (!(in->buttons & GS_MOUSE_LEFT))
            return;
    }
    *repeating = true;
}

/* ------------------------------------------------------------- research */

static int free_scientists(int idx)
{
    int n = base(idx)[0x5f];
    for (int i = 0; i < TOPICS; ++i)
        n -= project(idx)[0xc0 + i];
    return n;
}

/* the laboratories' room left (0x1a200) */
static int free_labs(int idx)
{
    int n = count_built(idx, 2) * 50;
    for (int i = 0; i < TOPICS; ++i)
        n -= project(idx)[0xc0 + i];
    return n;
}

typedef struct {
    int idx;
} work_ctx;

static void research_header(const gs_list *l)
{
    const work_ctx *c = l->ctx;
    const int free = free_scientists(c->idx);
    centred(&gs_big, 8, l->color, gs_str(&gs_text, 78));
    int x = text_at(&gs_small, 8, 24, l->color, gs_str(&gs_text, 79));
    number_after(&gs_small, x, 24, 0xd1, free);
    x = text_at(&gs_small, 160, 24, l->color, gs_str(&gs_text, 80));
    number_after(&gs_small, x, 24, 0xd1, base(c->idx)[0x5f] - free);
    x = text_at(&gs_small, 8, 34, l->color, gs_str(&gs_text, 81));
    number_after(&gs_small, x, 34, 0xd1, free_labs(c->idx));
    gs_draw_text(&gs_small, 8, 44, ink(l->color), gs_str(&gs_text, 82));
    gs_draw_text(&gs_small, 115, 44, ink(l->color), gs_str(&gs_text, 83));
    gs_draw_text(&gs_small, 250, 44, ink(l->color), gs_str(&gs_text, 84));
    gs_ui_button(8, 176, 148, 16, gs_str(&gs_text, 85), 0xf7);
    gs_ui_button(164, 176, 148, 16, gs_str(&gs_text, 76), 0xf7);
}

static void research_row(const gs_list *l, int item, int y)
{
    char s[48];
    const work_ctx *c = l->ctx;
    const uint8_t *p = project(c->idx);
    gs_draw_text(&gs_small, 10, y, ink(0xf7), gs_topic_name(item, s, sizeof(s)));
    const int sci = p[0xc0 + item];
    number_after(&gs_small, 168, y, 0xf7, sci);
    int progress = 0;
    if (sci) {
        const int total = get16(topic(item)), done = total - get16(p + item * 2);
        progress = 1;
        if (done > total / 3) {
            const int rate = total ? sci * 100 / total : 0;
            progress = rate > 25 ? 5 : rate > 13 ? 4 : rate > 7 ? 3 : 2;
        }
    }
    gs_draw_text(&gs_small, 250, y, ink(0xf7), gs_str(&gs_text, 50 + progress));
}

/* the topics to start (0x198e0) */
static int new_topics(int idx, int16_t *items)
{
    const int base_loc = base_loc_of(idx);
    int n = 0;
    for (int t = 0; t < TOPICS; ++t) {
        uint8_t *r = topic(t);
        if ((r[0x0a] & 1) || !(r[0x12] & 1) || get16(project(idx) + t * 2))
            continue;
        if (r[2]) {
            if (get16(base(idx) + 0x60 + r[2] * 2))
                items[n++] = (int16_t)t;
        } else if (r[3]) {
            for (int a = 0; a < 50; ++a) {
                const uint8_t *e = gs_state[GS_F_ASTORE].data + a * ASTORE_SIZE;
                if (e[0] && e[2] == base_loc && e[0] == r[3] && e[1] == r[4]) {
                    items[n++] = (int16_t)t;
                    r[5] = (uint8_t)a;
                    break;
                }
            }
        } else {
            items[n++] = (int16_t)t;
        }
    }
    return n;
}

static void topics_header(const gs_list *l)
{
    centred(&gs_small, l->y + 8, l->color, gs_str(&gs_text, 86));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), 0xf7);
}

static void topics_row(const gs_list *l, int item, int y)
{
    char s[48];
    (void)l;
    centred(&gs_small, y, 0xd1, gs_topic_name(item, s, sizeof(s)));
}

/* "Старт проекта" or cancel (0x1a300) */
static bool start_project(gs_input *in, int t)
{
    char s[48];
    gs_ui_back("GEOGRAPH/BACK05.SCR");
    gs_ui_palette(1); /* the original's 2nd */
    gs_ui_window(45, 30, 230, 140, 0xf2 + 2);
    gs_ui_button(61, 145, 83, 16, gs_str(&gs_text, 91), 0xf7);
    gs_ui_button(176, 145, 83, 16, gs_str(&gs_text, 49), 0xf7);
    gs_ui_text_block(&gs_big, 160, 190, 80, 16, ink(0xf2), gs_topic_name(t, s, sizeof(s)));
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return false;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        if (button_hit(in, 61, 145, 83, 16))
            return true;
        if (button_hit(in, 176, 145, 83, 16))
            return false;
    }
    return false;
}

/* a project's scientists (0x19b80) */
static void scientists(gs_input *in, int idx, int t)
{
    char s[48];
    uint8_t *sci = &project(idx)[0xc0 + t];
    int free = free_scientists(idx), room = free_labs(idx);
    bool up = false, down = false, repeating = false;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_back("GEOGRAPH/BACK05.SCR");
        gs_ui_palette(1);
        gs_ui_window(45, 30, 230, 140, 0xd6 + 2);
        gs_ui_button(61, 145, 198, 16, gs_str(&gs_text, 76), 0xdb);
        gs_draw_text(&gs_big, 61, 40, ink(0xd6), gs_topic_name(t, s, sizeof(s)));
        int x = text_at(&gs_small, 61, 60, 0xd6, gs_str(&gs_text, 87));
        number_after(&gs_small, x, 60, 0xd1, free);
        x = text_at(&gs_small, 61, 70, 0xd6, gs_str(&gs_text, 88));
        number_after(&gs_small, x, 70, 0xd1, room);
        x = text_at(&gs_big, 61, 80, 0xd6, gs_str(&gs_text, 80));
        number_after(&gs_big, x, 80, 0xd1, *sci);
        gs_draw_text(&gs_big, 85, 100, ink(0xd6), gs_str(&gs_text, 89));
        arrow(false, 195, 100, 0xd6, up);
        gs_draw_text(&gs_big, 85, 120, ink(0xd6), gs_str(&gs_text, 90));
        arrow(true, 195, 120, 0xd6, down);
        gs_ui_present(in);
        if (up || down)
            arrow_wait(in, &repeating);
        else
            repeating = false;
        up = down = false;
        if (in->buttons & GS_MOUSE_LEFT) {
            const int mx = in->mouse_x, my = in->mouse_y;
            if (mx >= 195 && mx <= 209) {
                if (my >= 100 && my <= 114 && free && room) {
                    ++*sci;
                    --free;
                    --room;
                    up = true;
                }
                if (my >= 120 && my <= 134 && *sci) {
                    --*sci;
                    ++free;
                    ++room;
                    down = true;
                }
            }
            if (button_hit(in, 61, 145, 198, 16) && !(up || down))
                return;
        }
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return;
    }
}

void gs_research(gs_input *in, int idx)
{
    static work_ctx c;
    c.idx = idx;
    const int base_loc = base_loc_of(idx);
    int first = 0, tfirst = 0;
    while (plat_running()) {
        int16_t items[TOPICS];
        int n = 0;
        for (int t = 0; t < TOPICS; ++t)
            if (get16(project(idx) + t * 2))
                items[n++] = (int16_t)t;
        gs_ui_back("GEOGRAPH/BACK05.SCR");
        gs_ui_palette(1); /* the original's 2nd */
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xdb, .row_h = 8,
                           .top = 46, .bottom = 176, .count = n, .items = items,
                           .header = research_header, .row = research_row, .buttons = 2,
                           .button = {{8, 176, 148, 16}, {164, 176, 148, 16}}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button == 2)
            return;
        if (p.button == 0) {
            if (p.item >= 0)
                scientists(in, idx, p.item);
            continue;
        }
        /* a new project, until OK */
        while (plat_running()) {
            int16_t topics[TOPICS];
            const int nt = new_topics(idx, topics);
            gs_ui_back("GEOGRAPH/BACK05.SCR");
            gs_ui_palette(1);
            const gs_list tl = {.x = 45, .y = 30, .w = 230, .h = 140, .color = 0xdb, .row_h = 8,
                                .top = 16, .bottom = 116, .count = nt, .items = topics,
                                .header = topics_header, .row = topics_row, .buttons = 1,
                                .button = {{53, 146, 214, 16}}};
            const gs_list_pick q = gs_ui_list(in, &tl, &tfirst);
            if (q.button || q.item < 0)
                break;
            const int t = q.item;
            if (!start_project(in, t))
                continue;
            uint8_t *r = topic(t);
            const int hours = get16(r);
            gs_put16(project(idx) + t * 2, (unsigned)(hours / 2 + gs_rand(hours)));
            if (r[3])
                for (int a = 0; a < 50; ++a) {
                    uint8_t *e = gs_state[GS_F_ASTORE].data + a * ASTORE_SIZE;
                    if (e[0] == r[3] && e[1] == r[4] && e[2] == base_loc) {
                        e[0] = 0;
                        break;
                    }
                }
            scientists(in, idx, t);
        }
    }
}

/* ---------------------------------------------------------- manufacture */

static int free_engineers(int idx)
{
    int n = base(idx)[0x5e];
    for (int i = 0; i < PRODUCTS; ++i)
        n -= get16(bprod(idx) + 0x8c + i * 2);
    return n;
}

/* the workshops' room left (0x1b0b0): the engineers and the room of what
 * they make */
static int free_workshops(int idx)
{
    int n = count_built(idx, 3) * 50;
    for (int i = 0; i < PRODUCTS; ++i) {
        const int e = get16(bprod(idx) + 0x8c + i * 2);
        if (e)
            n -= e + get16(product(i) + 6);
    }
    return n;
}

static int32_t money(void) { return gs_le32(gs_state[GS_F_LIGLOB].data); }

static void make_header(const gs_list *l)
{
    const work_ctx *c = l->ctx;
    const int free = free_engineers(c->idx);
    centred(&gs_big, 8, l->color, gs_str(&gs_text, 92));
    int x = text_at(&gs_small, 8, 24, l->color, gs_str(&gs_text, 93));
    number_after(&gs_small, x, 24, 0xd1, free);
    x = text_at(&gs_small, 160, 24, l->color, gs_str(&gs_text, 94));
    number_after(&gs_small, x, 24, 0xd1, base(c->idx)[0x5e] - free);
    x = text_at(&gs_small, 8, 34, l->color, gs_str(&gs_text, 95));
    number_after(&gs_small, x, 34, 0xd1, free_workshops(c->idx));
    x = text_at(&gs_small, 160, 34, l->color, gs_str(&gs_text, 96));
    x = text_at(&gs_small, x, 34, 0xd1, "$");
    number_after(&gs_small, x, 34, 0xd1, money());
    gs_draw_text(&gs_small, 10, 52, ink(0xf2), gs_str(&gs_text, 97));
    text_lines(90, 44, 0xf2, gs_str(&gs_text, 98));
    text_lines(137, 44, 0xf2, gs_str(&gs_text, 99));
    text_lines(180, 44, 0xf2, gs_str(&gs_text, 100));
    text_lines(223, 44, 0xf2, gs_str(&gs_text, 101));
    text_lines(265, 44, 0xf2, gs_str(&gs_text, 102));
    gs_ui_button(8, 176, 148, 16, gs_str(&gs_text, 103), 0xdb);
    gs_ui_button(164, 176, 148, 16, gs_str(&gs_text, 76), 0xdb);
}

static void make_row(const gs_list *l, int item, int y)
{
    const work_ctx *c = l->ctx;
    const uint8_t *b = bprod(c->idx), *pr = product(item);
    gs_draw_text(&gs_small, 9, y, ink(0xdb), gs_item_name(pr[0x0e]));
    const int eng = get16(b + 0x8c + item * 2), done = get16(b + 0x118 + item * 2);
    const int total = get16(b + 0xd2 + item * 2);
    number_after(&gs_small, 114, y, 0xdb, eng);
    number_after(&gs_small, 153, y, 0xdb, done);
    number_after(&gs_small, 198, y, 0xdb, total);
    const int x = text_at(&gs_small, 225, y, 0xdb, "$");
    number_after(&gs_small, x, y, 0xdb, gs_le32(pr));
    if (!eng) {
        gs_draw_text(&gs_small, 280, y, ink(0xdb), "-");
        return;
    }
    /* the hours left by the engineers (0x1a580): days and hours */
    unsigned left = (uint16_t)((total - 1 - done) * (int)gs_le16u(pr + 4) +
                               (int)gs_le16u(b + item * 4));
    left /= (unsigned)eng;
    int days = 0;
    while (left > 24) {
        ++days;
        left -= 24;
    }
    /* 0x1ad07: the days, "/" (0x60370) and the hours, as 0x38f90 */
    int x2 = gs_ui_number(&gs_small, 272, y, ink(0xdb), days);
    gs_draw_text(&gs_small, x2, y, ink(0xdb), "/");
    gs_ui_number(&gs_small, x2 + gs_text_width(&gs_small, "/"), y, ink(0xdb), (long)left);
}

static void products_header(const gs_list *l)
{
    centred(&gs_big, l->y + 8, l->color, gs_str(&gs_text, 104));
    gs_draw_text(&gs_small, 10, l->y + 24, ink(l->color), gs_str(&gs_text, 97));
    gs_draw_text(&gs_small, 166, l->y + 24, ink(l->color), gs_str(&gs_text, 105));
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, 76), 0xdb);
}

static void products_row(const gs_list *l, int item, int y)
{
    (void)l;
    const int cls = product(item)[0x0e];
    gs_draw_text(&gs_small, 10, y, ink(0xd1), gs_item_name(cls));
    uint8_t kind = 0xc, id[2] = {0, 0};
    if (cls < 0xc8)
        gs_org_read(0x652a0 + cls, &kind, 1);
    gs_org_read(0x620f8 + kind * 2, id, 2);
    gs_draw_text(&gs_small, 166, y, ink(0xd1), gs_str(&gs_text, get16(id) - 1));
}

/* the materials a start takes (0x6e4c8, 0x6e4ce) */
static int material_item[3], material_count[3];

/* "СТАРТ ПРОИЗВОДСТВА" (0x1b1d0): true to start */
static bool start_product(gs_input *in, int idx, int pi)
{
    const uint8_t *pr = product(pi);
    gs_ui_back("GEOGRAPH/BACK17.SCR");
    gs_ui_palette(6); /* the original's 7th */
    if (free_workshops(idx) <= get16(pr + 6)) {
        gs_base_message(in, 5, 0xf2);
        return false;
    }
    gs_ui_window(0, 20, 320, 160, 0xdb + 2);
    centred(&gs_big, 30, 0xdb, gs_item_name(pr[0x0e]));
    char s[16];
    snprintf(s, sizeof(s), "%u", gs_le16u(pr + 4));
    int x = text_at(&gs_small, 16, 50, 0xdb, s);
    text_at(&gs_small, x, 50, 0xdb, gs_str(&gs_text, 107));
    x = text_at(&gs_small, 16, 60, 0xdb, gs_str(&gs_text, 108));
    number_after(&gs_small, x, 60, 0xd1, gs_le32(pr));
    x = text_at(&gs_small, 16, 70, 0xdb, gs_str(&gs_text, 109));
    number_after(&gs_small, x, 70, 0xd1, get16(pr + 6));
    bool can = true;
    for (int i = 0; i < 3; ++i)
        material_item[i] = material_count[i] = 0;
    if (pr[8] != 0xff) {
        centred(&gs_small, 84, 0xdb, gs_str(&gs_text, 110));
        text_lines(30, 92, 0xdb, gs_str(&gs_text, 111));
        text_lines(155, 92, 0xdb, gs_str(&gs_text, 112));
        text_lines(230, 92, 0xdb, gs_str(&gs_text, 113));
        int y = 110;
        for (int i = 0; i < 3; ++i) {
            material_item[i] = pr[8 + i];
            if (pr[8 + i] == 0xff) {
                material_count[i] = 0;
                continue;
            }
            material_count[i] = pr[0x0b + i];
            gs_draw_text(&gs_small, 30, y, ink(0xdb), gs_item_name(pr[8 + i]));
            number_after(&gs_small, 170, y, 0xd1, pr[0x0b + i]);
            const int have = (uint16_t)get16(base(idx) + 0x60 + pr[8 + i] * 2);
            number_after(&gs_small, 245, y, 0xd1, have);
            if (pr[0x0b + i] > have) {
                can = false;
                material_count[i] = 0;
            } else {
                y += 10;
            }
        }
    }
    gs_ui_button(16, 155, 136, 16, gs_str(&gs_text, 49), 0xdb);
    const bool start = can && money() >= gs_le32(pr);
    if (start)
        gs_ui_button(168, 155, 136, 16, gs_str(&gs_text, 106), 0xdb);
    unsigned prev = ~0u;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~prev;
        prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return false;
        if (!(clicked & GS_MOUSE_LEFT))
            continue;
        if (button_hit(in, 16, 155, 136, 16))
            return false;
        if (start && button_hit(in, 168, 155, 136, 16))
            return true;
    }
    return false;
}

/* the engineers and how many to make (0x1b650) */
static void engineers(gs_input *in, int idx, int pi, bool fresh)
{
    uint8_t *b = bprod(idx);
    const uint8_t *pr = product(pi);
    uint8_t *eng = b + 0x8c + pi * 2, *total = b + 0xd2 + pi * 2;
    const int min_total = get16(b + 0x118 + pi * 2) + 1;
    int free = free_engineers(idx), room = free_workshops(idx);
    if (!get16(eng))
        room -= get16(pr + 6);
    bool up1 = false, down1 = false, up2 = false, down2 = false, repeating = false;
    while (plat_running()) {
        plat_poll(in);
        gs_ui_back("GEOGRAPH/BACK17.SCR");
        gs_ui_palette(6);
        gs_ui_window(0, 25, 320, 150, 0xf2 + 2);
        gs_ui_button(16, 150, 136, 16, gs_str(&gs_text, 114), 0xf7);
        gs_ui_button(168, 150, 136, 16, gs_str(&gs_text, 76), 0xf7);
        centred(&gs_big, 35, 0xf2, gs_item_name(pr[0x0e]));
        int x = text_at(&gs_small, 16, 55, 0xf2, gs_str(&gs_text, 115));
        number_after(&gs_small, x, 55, 0xd1, free);
        x = text_at(&gs_small, 16, 65, 0xf2, gs_str(&gs_text, 116));
        number_after(&gs_small, x, 65, 0xd1, room);
        gs_draw_text(&gs_big, 16, 75, ink(0xf2), gs_str(&gs_text, 117));
        gs_draw_text(&gs_big, 16, 91, ink(0xf2), gs_str(&gs_text, 118));
        x = text_at(&gs_big, 128, 83, 0xf2, ">");
        number_after(&gs_big, x, 83, 0xd1, get16(eng));
        gs_draw_text(&gs_small, 40, 113, ink(0xf2), gs_str(&gs_text, 119));
        arrow(false, 132, 109, 0xf2, up1);
        gs_draw_text(&gs_small, 40, 133, ink(0xf2), gs_str(&gs_text, 120));
        arrow(true, 132, 131, 0xf2, down1);
        gs_draw_text(&gs_big, 168, 75, ink(0xf2), gs_str(&gs_text, 121));
        gs_draw_text(&gs_big, 168, 91, ink(0xf2), gs_str(&gs_text, 122));
        x = text_at(&gs_big, 272, 83, 0xf2, ">");
        number_after(&gs_big, x, 83, 0xd1, get16(total));
        gs_draw_text(&gs_small, 192, 113, ink(0xf2), gs_str(&gs_text, 119));
        arrow(false, 284, 109, 0xf2, up2);
        gs_draw_text(&gs_small, 192, 133, ink(0xf2), gs_str(&gs_text, 120));
        arrow(true, 284, 131, 0xf2, down2);
        gs_ui_present(in);
        if (up1 || down1 || up2 || down2)
            arrow_wait(in, &repeating);
        else
            repeating = false;
        up1 = down1 = up2 = down2 = false;
        int button = 0;
        if (in->buttons & GS_MOUSE_LEFT) {
            const int mx = in->mouse_x, my = in->mouse_y;
            if (mx >= 132 && mx <= 146) {
                if (my >= 109 && my <= 123 && free && room &&
                    get16(eng) < (int)gs_le16u(pr + 4)) {
                    gs_put16(eng, (unsigned)get16(eng) + 1);
                    --free;
                    --room;
                    up1 = true;
                }
                if (my >= 131 && my <= 145 && get16(eng)) {
                    gs_put16(eng, (unsigned)get16(eng) - 1);
                    ++free;
                    ++room;
                    down1 = true;
                }
            }
            if (mx >= 284 && mx <= 298) {
                if (my >= 109 && my <= 123) {
                    if (pr[0x0e] >= 0xc8 && gs_base_free_hangars(idx) < get16(total)) {
                        gs_ui_back("GEOGRAPH/BACK17.SCR");
                        gs_ui_palette(6);
                        gs_base_message(in, 0, 0xf2);
                    } else {
                        gs_put16(total, (unsigned)get16(total) + 1);
                        up2 = true;
                    }
                }
                if (my >= 131 && my <= 145 && get16(total) > min_total) {
                    gs_put16(total, (unsigned)get16(total) - 1);
                    down2 = true;
                }
            }
            if (!(up1 || down1 || up2 || down2)) {
                if (button_hit(in, 16, 150, 136, 16))
                    button = 1;
                if (button_hit(in, 168, 150, 136, 16))
                    button = 2;
            }
        }
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                button = 2;
        if (button == 1) { /* "Остановить производство" */
            gs_put32(b + pi * 4, 0);
            gs_put16(eng, 0);
            gs_put16(total, 0);
            gs_put16(b + 0x118 + pi * 2, 0);
            return;
        }
        if (button == 2) {
            if (fresh && get16(total)) {
                gs_put32(b + pi * 4, gs_le16u(pr + 4));
                gs_put16(b + 0x118 + pi * 2, 0);
                for (int i = 0; i < 3; ++i) {
                    if (material_item[i] == 0xff)
                        continue;
                    uint8_t *st = base(idx) + 0x60 + material_item[i] * 2;
                    gs_put16(st, (unsigned)(get16(st) - material_count[i]));
                }
                uint8_t *lg = gs_state[GS_F_LIGLOB].data;
                gs_put32(lg, (uint32_t)(money() - gs_le32(pr)));
            }
            if (!get16(total))
                gs_put16(eng, 0);
            return;
        }
    }
}

void gs_manufacture(gs_input *in, int idx)
{
    static work_ctx c;
    c.idx = idx;
    int first = 0, pfirst = 0;
    while (plat_running()) {
        int16_t items[PRODUCTS];
        int n = 0;
        for (int i = 0; i < PRODUCTS; ++i)
            if (gs_le32(bprod(idx) + i * 4))
                items[n++] = (int16_t)i;
        gs_ui_back("GEOGRAPH/BACK17.SCR");
        gs_ui_palette(6); /* the original's 7th */
        const gs_list l = {.x = 0, .y = 0, .w = 320, .h = 200, .color = 0xf7, .row_h = 8,
                           .top = 72, .bottom = 176, .count = n, .items = items,
                           .header = make_header, .row = make_row, .buttons = 2,
                           .button = {{8, 176, 148, 16}, {164, 176, 148, 16}}, .ctx = &c};
        const gs_list_pick p = gs_ui_list(in, &l, &first);
        if (p.button == 2)
            return;
        if (p.button == 0) {
            if (p.item >= 0)
                engineers(in, idx, p.item, false);
            continue;
        }
        /* new manufacture, until OK */
        while (plat_running()) {
            int16_t products[PRODUCTS];
            int np = 0;
            for (int i = 0; i < PRODUCTS; ++i)
                if (!gs_le32(bprod(idx) + i * 4) && !product(i)[0x10])
                    products[np++] = (int16_t)i;
            gs_ui_back("GEOGRAPH/BACK17.SCR");
            gs_ui_palette(6);
            const gs_list pl = {.x = 0, .y = 30, .w = 320, .h = 140, .color = 0xf2, .row_h = 8,
                                .top = 32, .bottom = 116, .count = np, .items = products,
                                .header = products_header, .row = products_row, .buttons = 1,
                                .button = {{8, 146, 304, 16}}};
            const gs_list_pick q = gs_ui_list(in, &pl, &pfirst);
            if (q.button || q.item < 0)
                break;
            const int pi = q.item;
            if (product(pi)[0x0e] >= 0xc8 && !gs_base_free_hangars(idx)) {
                gs_base_message(in, 0, 0xf2);
                continue;
            }
            if (!start_product(in, idx, pi))
                continue;
            gs_put32(bprod(idx) + pi * 4, gs_le16u(product(pi) + 4));
            engineers(in, idx, pi, true);
        }
    }
}
