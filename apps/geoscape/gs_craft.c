/*
 * Native GEOSCAPE: X-COM's crafts over the globe.
 *
 * The windows as the original draws them (placed from its screens): the
 * interception list (BACK12, background palette 4: title y 46, headers
 * y 62/70, rows from y 78 every 8, columns 14/100/165/250, Cancel
 * 16,146,288,16), "select the target" over the globe (0,0,256,28, Cancel
 * 110,8,60,12), "Target: waypoint" (16,64,224,72, OK 68,104 and Cancel
 * 138,104, 50x12), the craft at its destination (16,16,224,168, four big
 * lines from y 48, "Patrolling" y 120, OK 58,144 and Redirect 58,160,
 * 140x12). The craft's own window (return to base, new target, patrol) is
 * placed as OpenXcom places it, not yet checked against the original.
 *
 * Flight: a craft (CRAFT.DAT 0x04 flying, 0x10 its destination's LOC
 * entry, 0x1A its base's, 0x2A status) moves its LOC entry along the great
 * circle at its type's speed in knots (GEOSCAPE.ORG's craft table): speed /
 * 43200 degrees each 5 seconds of game time, all the steps of a clock tick
 * at once. The positions are kept finer than LOC's 1/8 degree in memory.
 * Not yet: fuel, the crafts' targets other than a waypoint (UFOs, sites),
 * the status after landing (refuelling, rearming).
 */
#include "gs.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define STR_CANCEL 49
#define STR_OK 76
#define STR_LAUNCH 264
#define STR_CRAFT 265
#define STR_STATUS 266
#define STR_BASE 267
#define STR_READY 268 /* .. 272 by status */
#define STR_TARGET_WAYPOINT 277
#define STR_SELECT_TARGET 281
#define STR_RETURN 284
#define STR_NEW_TARGET 285
#define STR_PATROL 286
#define STR_STATUS_COLON 287
#define STR_REDIRECT 385
#define STR_WAYPOINT_N 393
#define STR_REACHED 395
#define STR_DESTINATION 396
#define STR_PATROLLING 397
#define STR_CRAFT_NAME 569 /* .. 573 by type */
#define STR_WEAPONS_CREW 799

enum {
    CRAFT_SIZE = 104, LOC_SIZE = 20, LOCS = 50, CRAFTS = 50, SOLDIER_SIZE = 68,
    SOLDIERS = 250, BASE_SIZE = 292, TYPE_SIZE = 28, TYPES = 13, XCOM_TYPES = 5,
    LOC_CRAFT = 2, LOC_XBASE = 3, LOC_WAYPOINT = 7,
    STATUS_READY = 0, STATUS_OUT = 1,
};

static uint8_t types[TYPE_SIZE * TYPES];
static bool types_loaded;
/* the LOC entries' positions in degrees, finer than the file's 1/8 */
static float loc_lon[LOCS], loc_lat[LOCS];
static int16_t loc_seen_lon[LOCS], loc_seen_lat[LOCS];

#define PI 3.14159265f
#define DEG (PI / 180.0f)

/* The native runtime has sin, cos, atan and sqrt (dos-api-math.c) */
static float f_sin(float x) { return (float)sin(x); }
static float f_cos(float x) { return (float)cos(x); }
static float f_sqrt(float x) { return x > 0 ? (float)sqrt(x) : 0; }

static float f_atan2(float y, float x)
{
    if (x > 0)
        return (float)atan(y / x);
    if (x < 0)
        return (float)atan(y / x) + (y < 0 ? -PI : PI);
    return y > 0 ? PI / 2 : y < 0 ? -PI / 2 : 0;
}

static float f_asin(float v)
{
    if (v > 1) v = 1;
    if (v < -1) v = -1;
    return f_atan2(v, f_sqrt(1 - v * v));
}

static int16_t round8(float deg)
{
    const float v = deg * 8.0f;
    return (int16_t)(v < 0 ? v - 0.5f : v + 0.5f);
}

static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }

bool gs_craft_init(void)
{
    types_loaded = gs_org_craft_types(types, sizeof(types));
    return types_loaded;
}

static int craft_loc(int c)
{
    for (int i = 0; i < LOCS; ++i)
        if (loc(i)[0] == LOC_CRAFT && loc(i)[1] == c)
            return i;
    return -1;
}

static void craft_name(int c, char *out, size_t size)
{
    const int type = craft(c)[0];
    const int l = craft_loc(c);
    snprintf(out, size, "%s-%u", gs_str(&gs_text, STR_CRAFT_NAME + (type < XCOM_TYPES ? type : 0)),
             l >= 0 ? gs_le16u(loc(l) + 0x0a) : 0u);
}

/* position (degrees) of LOC entry i: the finer one while it matches the file */
static void loc_pos(int i, float *lon, float *lat)
{
    const int16_t fl = (int16_t)gs_le16(loc(i) + 2), fa = (int16_t)gs_le16(loc(i) + 4);
    if (fl != loc_seen_lon[i] || fa != loc_seen_lat[i]) {
        loc_lon[i] = fl / 8.0f;
        loc_lat[i] = fa / 8.0f;
        loc_seen_lon[i] = fl;
        loc_seen_lat[i] = fa;
    }
    *lon = loc_lon[i];
    *lat = loc_lat[i];
}

static void loc_set(int i, float lon, float lat)
{
    while (lon < 0) lon += 360.0f;
    while (lon >= 360.0f) lon -= 360.0f;
    loc_lon[i] = lon;
    loc_lat[i] = lat;
    loc_seen_lon[i] = (int16_t)(round8(lon) % 2880);
    loc_seen_lat[i] = round8(lat);
    gs_put16(loc(i) + 2, (uint16_t)loc_seen_lon[i]);
    gs_put16(loc(i) + 4, (uint16_t)loc_seen_lat[i]);
}

static int free_loc(void)
{
    for (int i = 0; i < LOCS; ++i)
        if (!loc(i)[0])
            return i;
    return -1;
}

/* ---------------------------------------------------------------- flight */

static void to_vec(float lon, float lat, float v[3])
{
    v[0] = f_cos(lat * DEG) * f_cos(lon * DEG);
    v[1] = f_cos(lat * DEG) * f_sin(lon * DEG);
    v[2] = f_sin(lat * DEG);
}

/* n 5-second steps of craft c towards its destination: true on arrival */
static bool fly(int c, int n)
{
    uint8_t *p = craft(c);
    const int me = craft_loc(c), dest = (int)gs_le16u(p + 0x10);
    if (me < 0 || dest >= LOCS)
        return false;
    float lon, lat, tlon, tlat;
    loc_pos(me, &lon, &lat);
    loc_pos(dest, &tlon, &tlat);
    const int type = p[0];
    const float step = (type < TYPES ? gs_le16u(types + type * TYPE_SIZE) : 0) * (float)n /
                       43200.0f * DEG;
    float a[3], b[3];
    to_vec(lon, lat, a);
    to_vec(tlon, tlat, b);
    /* the angle between them from both its sine and cosine: exact when small */
    const float cx = a[1] * b[2] - a[2] * b[1], cy = a[2] * b[0] - a[0] * b[2],
                cz = a[0] * b[1] - a[1] * b[0];
    const float angle = f_atan2(f_sqrt(cx * cx + cy * cy + cz * cz),
                               a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
    if (angle <= step || step <= 0) {
        loc_set(me, tlon, tlat);
        return true;
    }
    const float s = f_sin(angle), ka = f_sin(angle - step) / s, kb = f_sin(step) / s;
    float v[3];
    for (int k = 0; k < 3; ++k)
        v[k] = ka * a[k] + kb * b[k];
    loc_set(me, f_atan2(v[1], v[0]) / DEG, f_asin(v[2]) / DEG);
    return false;
}

int gs_craft_step(int steps)
{
    if (!gs_state_loaded() || !types_loaded)
        return -2;
    int r = -2;
    for (int c = 0; c < CRAFTS; ++c) {
        uint8_t *p = craft(c);
        if (p[0] == 0xff || !p[4] || gs_le16u(p + 0x10) == 0xffff)
            continue;
        r = -1;
        if (!fly(c, steps))
            continue;
        const int dest = (int)gs_le16u(p + 0x10);
        if (dest == (int)gs_le16u(p + 0x1a)) {
            /* home: landed */
            p[4] = 0;
            gs_put16(p + 0x10, 0xffff);
            gs_put16(p + 0x2a, STATUS_READY);
            continue;
        }
        return c; /* at its destination: the player is asked */
    }
    return r;
}

static void send_to(int c, int dest)
{
    uint8_t *p = craft(c);
    p[4] = 1;
    gs_put16(p + 0x10, (unsigned)dest);
    gs_put16(p + 0x2a, STATUS_OUT);
}

static void drop_waypoint(int c)
{
    const int dest = (int)gs_le16u(craft(c) + 0x10);
    if (dest < LOCS && loc(dest)[0] == LOC_WAYPOINT)
        loc(dest)[0] = 0;
}

/* --------------------------------------------------------------- windows */

typedef struct { int x, y, w, h; } box;

static bool in_box(const box *b, const gs_input *in)
{
    return in->mouse_x >= b->x && in->mouse_x < b->x + b->w &&
           in->mouse_y >= b->y && in->mouse_y < b->y + b->h;
}

/* lines split at '\n', each centred in [x, x+w) */
static void text_lines(const gs_font *f, int x, int w, int y, int step, uint8_t color,
                       const char *s, bool centre)
{
    char line[64];
    while (*s) {
        const char *end = strchr(s, '\n');
        const size_t len = end ? (size_t)(end - s) : strlen(s);
        const size_t n = len < sizeof(line) ? len : sizeof(line) - 1;
        memcpy(line, s, n);
        line[n] = 0;
        if (centre)
            gs_ui_text_center(f, x, w, y, color, line);
        else
            gs_draw_text(f, x, y, color, line);
        s += len;
        if (*s == '\n')
            ++s;
        y += step;
    }
}

/* the next left click: its position in *in, false on Esc */
static bool wait_click(gs_input *in, unsigned *prev)
{
    for (;;) {
        plat_poll(in);
        gs_ui_present(in);
        const unsigned clicked = in->buttons & ~*prev;
        *prev = in->buttons;
        for (int i = 0; i < in->pressed_count; ++i)
            if (in->pressed[i] == GS_KEY_ESC)
                return false;
        if (!plat_running())
            return false;
        if (clicked & GS_MOUSE_LEFT)
            return true;
    }
}

static void with_back12(bool on)
{
    gs_ui_back(on ? "GEOGRAPH/BACK12.SCR" : "GEOGRAPH/BACK01.SCR");
    gs_ui_palette(on ? 4 : 0);
}

int gs_craft_intercept(gs_input *in)
{
    static const box cancel = {16, 146, 288, 16};
    int rows[8], n = 0;
    for (int c = 0; c < CRAFTS && n < 8; ++c)
        if (craft(c)[0] < XCOM_TYPES)
            rows[n++] = c;

    with_back12(true);
    gs_ui_window(0, 30, 320, 140, 242);
    gs_ui_text_center(&gs_big, 10, 300, 46, 239, gs_str(&gs_text, STR_LAUNCH));
    gs_draw_text(&gs_small, 14, 70, 133, gs_str(&gs_text, STR_CRAFT));
    gs_draw_text(&gs_small, 100, 70, 133, gs_str(&gs_text, STR_STATUS));
    gs_draw_text(&gs_small, 165, 70, 133, gs_str(&gs_text, STR_BASE));
    text_lines(&gs_small, 242, 0, 62, 8, 133, gs_str(&gs_text, STR_WEAPONS_CREW), false);
    for (int r = 0; r < n; ++r) {
        const uint8_t *p = craft(rows[r]);
        const int y = 78 + 8 * r, l = craft_loc(rows[r]);
        char s[40];
        craft_name(rows[r], s, sizeof(s));
        gs_draw_text(&gs_small, 14, y, 239, s);
        const unsigned status = gs_le16u(p + 0x2a);
        gs_draw_text(&gs_small, 100, y, 138, gs_str(&gs_text, STR_READY + (status < 5 ? status : 0)));
        const int base_loc = (int)gs_le16u(p + 0x1a);
        if (base_loc < LOCS && loc(base_loc)[0] == LOC_XBASE) {
            char name[17];
            memcpy(name, gs_state[GS_F_BASE].data + loc(base_loc)[1] * BASE_SIZE, 16);
            name[16] = 0;
            gs_draw_text(&gs_small, 165, y, 239, name);
        }
        int crew = 0, hwp = 0;
        for (int i = 0; i < SOLDIERS; ++i) {
            const uint8_t *s0 = gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE;
            if (gs_le16u(s0) != 0xffff && l >= 0 && (int)gs_le16u(s0 + 4) == l)
                ++crew;
        }
        for (int i = 0; i < 5; ++i)
            hwp += p[0x2c + i];
        snprintf(s, sizeof(s), "%d/%d/%d", (p[1] != 0xff) + (p[5] != 0xff), crew, hwp);
        gs_draw_text(&gs_small, 250, y, 239, s);
    }
    gs_ui_button(cancel.x, cancel.y, cancel.w, cancel.h, gs_str(&gs_text, STR_CANCEL), 134);

    unsigned prev = ~0u;
    int chosen = -1;
    while (wait_click(in, &prev)) {
        if (in_box(&cancel, in))
            break;
        const int r = (in->mouse_y - 78) / 8;
        if (in->mouse_y >= 78 && r < n && in->mouse_x >= 8 && in->mouse_x < 312) {
            chosen = rows[r];
            break;
        }
    }
    with_back12(false);
    return chosen;
}

void gs_craft_target_banner(void)
{
    gs_ui_window(0, 0, 256, 28, 242);
    gs_draw_text(&gs_small, 10, 10, 239, gs_str(&gs_text, STR_SELECT_TARGET));
    gs_ui_button(110, 8, 60, 12, gs_str(&gs_text, STR_CANCEL), 134);
}

bool gs_craft_target_cancel(int x, int y)
{
    return x >= 110 && x < 170 && y >= 8 && y < 20;
}

/* OK on "Target: waypoint" sends craft c there */
bool gs_craft_to_point(gs_input *in, int c, int lon, int lat)
{
    static const box ok = {68, 104, 50, 12}, cancel = {138, 104, 50, 12};
    gs_ui_window(16, 64, 224, 72, 242);
    gs_ui_text_center(&gs_big, 16, 224, 80, 239, gs_str(&gs_text, STR_TARGET_WAYPOINT));
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 134);
    gs_ui_button(cancel.x, cancel.y, cancel.w, cancel.h, gs_str(&gs_text, STR_CANCEL), 134);
    unsigned prev = ~0u;
    while (wait_click(in, &prev)) {
        if (in_box(&cancel, in))
            return false;
        if (!in_box(&ok, in))
            continue;
        const int w = free_loc();
        if (w < 0)
            return false;
        drop_waypoint(c);
        uint8_t *e = loc(w);
        memset(e, 0, LOC_SIZE);
        e[0] = LOC_WAYPOINT;
        uint8_t *next = gs_state[GS_F_UIGLOB].data + 5 * 2;
        gs_put16(e + 0x0a, gs_le16u(next));
        gs_put16(next, gs_le16u(next) + 1);
        gs_put16(e + 2, (unsigned)lon);
        gs_put16(e + 4, (unsigned)lat);
        send_to(c, w);
        return true;
    }
    return false;
}

/* craft c at its destination: true to redirect it, false: it patrols */
bool gs_craft_arrived(gs_input *in, int c)
{
    static const box ok = {58, 144, 140, 12}, redirect = {58, 160, 140, 12};
    char name[40], target[40] = "";
    craft_name(c, name, sizeof(name));
    const int dest = (int)gs_le16u(craft(c) + 0x10);
    if (dest < LOCS && loc(dest)[0] == LOC_WAYPOINT)
        snprintf(target, sizeof(target), "%s%u", gs_str(&gs_text, STR_WAYPOINT_N),
                 gs_le16u(loc(dest) + 0x0a));
    with_back12(true);
    gs_ui_window(16, 16, 224, 168, 242);
    gs_ui_text_center(&gs_big, 16, 224, 48, 239, name);
    gs_ui_text_center(&gs_big, 16, 224, 64, 239, gs_str(&gs_text, STR_REACHED));
    gs_ui_text_center(&gs_big, 16, 224, 80, 239, gs_str(&gs_text, STR_DESTINATION));
    gs_ui_text_center(&gs_big, 16, 224, 96, 239, target);
    gs_ui_text_center(&gs_big, 16, 224, 120, 239, gs_str(&gs_text, STR_PATROLLING));
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 134);
    gs_ui_button(redirect.x, redirect.y, redirect.w, redirect.h, gs_str(&gs_text, STR_REDIRECT), 134);
    unsigned prev = ~0u;
    bool again = false;
    while (wait_click(in, &prev)) {
        if (in_box(&ok, in))
            break;
        if (in_box(&redirect, in)) {
            again = true;
            break;
        }
    }
    with_back12(false);
    drop_waypoint(c);
    gs_put16(craft(c) + 0x10, 0xffff); /* patrolling where it is */
    return again;
}

/* a craft in flight: GS_CRAFT_* chosen */
int gs_craft_orders(gs_input *in, int c)
{
    static const box buttons[4] = {
        {22, 124, 212, 12}, {22, 140, 212, 12}, {22, 156, 212, 12}, {22, 172, 212, 12},
    };
    static const int labels[4] = {STR_RETURN, STR_NEW_TARGET, STR_PATROL, STR_CANCEL};
    char name[40], s[64];
    craft_name(c, name, sizeof(name));
    with_back12(true);
    gs_ui_window(8, 8, 240, 184, 242);
    gs_ui_text_center(&gs_big, 8, 240, 20, 239, name);
    const unsigned status = gs_le16u(craft(c) + 0x2a);
    snprintf(s, sizeof(s), "%s %s", gs_str(&gs_text, STR_STATUS_COLON),
             gs_str(&gs_text, STR_READY + (status < 5 ? status : 0)));
    gs_draw_text(&gs_small, 32, 40, 239, s);
    for (int i = 0; i < 4; ++i)
        gs_ui_button(buttons[i].x, buttons[i].y, buttons[i].w, buttons[i].h,
                     gs_str(&gs_text, labels[i]), 134);
    unsigned prev = ~0u;
    int r = GS_CRAFT_CANCEL;
    while (wait_click(in, &prev)) {
        int i = 0;
        while (i < 4 && !in_box(&buttons[i], in))
            ++i;
        if (i == 4)
            continue;
        r = i;
        break;
    }
    with_back12(false);
    if (r == GS_CRAFT_RETURN) {
        drop_waypoint(c);
        send_to(c, (int)gs_le16u(craft(c) + 0x1a));
    } else if (r == GS_CRAFT_PATROL) {
        drop_waypoint(c);
        gs_put16(craft(c) + 0x10, 0xffff);
    }
    return r;
}

bool gs_craft_flying(int c)
{
    return c >= 0 && c < CRAFTS && craft(c)[0] != 0xff && craft(c)[4];
}

bool gs_craft_ready(int c)
{
    return c >= 0 && c < CRAFTS && craft(c)[0] < XCOM_TYPES && !craft(c)[4] &&
           gs_le16u(craft(c) + 0x2a) == STATUS_READY;
}
