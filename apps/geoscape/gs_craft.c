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
 * Flight as the original's (its GEOSCAPE.EXE read), for crafts and UFOs:
 * each 5-second step an entry moving (LOC 0x10 flag 2) counts down LOC 0x06
 * and then moves 1/8 degree towards its destination (CRAFT.DAT 0x04: 1 a
 * LOC entry 0x10, 2 a place 0x14/0x16), in longitude, latitude or both as
 * the way's two parts compare, at a cost of 5400 or 7560; the cost and
 * LOC 0x08 over the speed (0x0E, knots) give the next count and remainder.
 * A craft takes off 60 steps after its launch; at its waypoint it patrols
 * there (the waypoint gone, half speed, not moving); at its base it lands.
 *
 * As the original's code does it (its GEOSCAPE.EXE read): the launch
 * (0x0C 3, 0x0E the speed, the LOC entries' 0x10 flags 2 and 4, LOC 0x06 60,
 * 0x64 bit 0 off), the return (to 0x1A at full speed) and the landing
 * (repairs if 0x0A damage, else refuelling). Every 10 minutes the fuel
 * spent in the air (Skyranger and Interceptor speed / 100, the others 1)
 * and the low-fuel test: the 10-minute spells the fuel still lasts at the
 * type's speed against 12 (|dlon| cos(lat) + |dlat|) / speed + 1 (1/32
 * degree), the craft then turned home with "low fuel". At half and full
 * hours refuelling (+50; +5 for an Elerium-115 of the base's, the others);
 * each hour a point of repairs, then rearming from the base's stock (the
 * weapon's rate an hour, cannon rounds 50 to an item; lasers and plasma at
 * once), "not enough" told once (0x64 bits 2, 3, 4).
 * The low-fuel and "not enough" windows are placed as the original's code
 * places them (16,40,224,120 and 0,20,256,160, OK and OK - 5 secs).
 * Not yet: the crafts' targets other than a waypoint (UFOs, sites).
 */
#include "gs.h"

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
#define STR_OK_5_SECS 180
#define STR_NOT_ENOUGH 192
#define STR_TO_REFUEL 193
#define STR_TO_REARM 194
#define STR_AT 195
#define STR_CRAFT_NAME 569 /* .. 573 by type */
#define STR_WEAPONS_CREW 799
#define STR_LOW_FUEL 802
#define STR_UFO_N 235
#define STR_HEADING_0 357 /* .. 364: north .. north-west */
#define STR_SIZE_0 367    /* by the type's size */
#define STR_ALTITUDE_0 373 /* .. 377: landed .. very high */
#define STR_DETECTED 378
#define STR_SIZE 379      /* altitude, heading, speed follow */
#define STR_CENTRE_ON_UFO 383

enum {
    CRAFT_SIZE = 104, LOC_SIZE = 20, LOCS = 50, CRAFTS = 50, SOLDIER_SIZE = 68,
    SOLDIERS = 250, BASE_SIZE = 292, TYPE_SIZE = 28, TYPES = 13, XCOM_TYPES = 5,
    LOC_UFO = 1, LOC_CRAFT = 2, LOC_XBASE = 3, LOC_WAYPOINT = 7,
    WEAPON_SIZE = 18, WEAPONS = 6, INTER_SIZE = 142,
    STATUS_READY = 0, STATUS_OUT = 1, STATUS_REPAIRS = 2, STATUS_REFUELLING = 3,
    STATUS_REARMING = 4,
    /* CRAFT.DAT 0x64 */
    IN_BASE = 1, LOW_FUEL = 2, NO_ELERIUM = 4, NO_AMMO_LEFT = 8, NO_AMMO_RIGHT = 0x10,
    SKYRANGER = 0, INTERCEPTOR = 3, ELERIUM = 60, CANNON_ROUNDS = 8,
};

static uint8_t types[TYPE_SIZE * TYPES];
static uint8_t weapons[WEAPON_SIZE * WEAPONS];
static bool types_loaded;
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }

static int type_speed(int type) { return type < TYPES ? (int16_t)gs_le16(types + type * TYPE_SIZE) : 0; }
static int type_fuel(int type) { return type < TYPES ? (int16_t)gs_le16(types + type * TYPE_SIZE + 4) : 0; }

bool gs_craft_init(void)
{
    types_loaded = gs_org_craft_types(types, sizeof(types)) &&
                   gs_org_craft_weapons(weapons, sizeof(weapons));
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

static int free_loc(void)
{
    for (int i = 0; i < LOCS; ++i)
        if (!loc(i)[0])
            return i;
    return -1;
}

/* ---------------------------------------------------------------- flight */

static void drop_waypoint(int c)
{
    const int dest = (int)gs_le16u(craft(c) + 0x10);
    if (dest < LOCS && loc(dest)[0] == LOC_WAYPOINT)
        loc(dest)[0] = 0;
}

static int16_t get16(const uint8_t *p) { return (int16_t)gs_le16(p); }

/* the craft's place in INTER.DAT (an interception) given up */
static void leave_interception(uint8_t *p)
{
    const int i = get16(p + 0x12);
    if (i >= 0 && (size_t)(i + 1) * INTER_SIZE <= gs_state[GS_F_INTER].size)
        gs_put16(gs_state[GS_F_INTER].data + i * INTER_SIZE, 1);
    gs_put16(p + 0x12, 0xffff);
}

/* off to LOC entry dest, as the original launches a craft */
static void send_to(int c, int dest)
{
    uint8_t *p = craft(c);
    const int me = craft_loc(c);
    gs_put16(p + 0x2a, STATUS_OUT);
    if (me >= 0) {
        loc(me)[0x10] |= 2;
        if (p[0x64] & IN_BASE) {
            gs_put16(loc(me) + 6, 60);
            gs_put16(loc(me) + 8, 0);
            p[0x64] &= (uint8_t)~IN_BASE;
        }
    }
    leave_interception(p);
    gs_put16(p + 0x10, (unsigned)dest);
    gs_put16(p + 0x0c, 3);
    p[4] = 1;
    loc(dest)[0x10] |= 4;
    gs_put16(p + 0x0e, (unsigned)type_speed(p[0]));
}

/* home, as the original turns a craft back (its orders, its fuel) */
static void return_to_base(int c)
{
    uint8_t *p = craft(c);
    const int me = craft_loc(c);
    gs_put16(p + 0x0e, (unsigned)type_speed(p[0]));
    if (me >= 0)
        loc(me)[0x10] |= 2;
    p[4] = 1;
    gs_put16(p + 0x10, gs_le16u(p + 0x1a));
    leave_interception(p);
}

/* at its base: repairs if damaged, else refuelling */
static void land(int c)
{
    uint8_t *p = craft(c);
    const int me = craft_loc(c);
    if (me >= 0)
        loc(me)[0x10] &= (uint8_t)~2;
    gs_put16(p + 0x0e, 0);
    gs_put16(p + 0x0c, 0);
    p[0x64] = (uint8_t)((p[0x64] | IN_BASE) & ~LOW_FUEL);
    p[4] = 0;
    gs_put16(p + 0x10, 0xffff);
    gs_put16(p + 0x2a, gs_le16u(p + 0x0a) ? STATUS_REPAIRS : STATUS_REFUELLING);
}

static int add_event(gs_craft_event *ev, int n, int max, int kind, int c, int item, bool refuel)
{
    if (n < max)
        ev[n++] = (gs_craft_event){kind, c, item, refuel};
    return n;
}

/* one move of 1/8 degree towards a place, as the original's (its cost in
 * 1/5400 of a 5-second step at a knot: 5400 straight, 7560 diagonal) */
typedef struct { int lon, lat, cost; } step;

static int cos_q10(int lat) { return lat >= 0 ? gs_cos[lat] : gs_sin[720 + lat]; }

static step step_to(int lon, int lat, int tlon, int tlat)
{
    step s = {lon, lat, 0};
    if (lat == 720 || lat == -720) {
        s.lon = tlon;
        s.lat = lat == 720 ? 719 : -719;
    } else {
        int dlon = lon > tlon ? lon - tlon : tlon - lon;
        if (dlon > 1440)
            dlon = 2880 - dlon;
        int east;
        if (lon < tlon)
            east = tlon - lon >= 1440 ? -1 : 1;
        else
            east = lon - tlon >= 1440 ? 1 : -1;
        const int dlat = lat > tlat ? lat - tlat : tlat - lat;
        int here = cos_q10(lat);
        int a = dlon * cos_q10(tlat), b = dlat << 10;
        int north = lat < tlat ? 1 : lat > tlat ? -1 : 0;
        if (dlon > 720 && 1440 - dlat < dlon) { /* over the pole */
            if ((tlat < 0 ? -tlat : tlat) <= (lat < 0 ? -lat : lat)) {
                north = north ? -north : lat > 0 ? 1 : -1;
                if (a < 720 << 10)
                    a = (1440 << 10) - a;
            }
            if (b < 720 << 10)
                b = (1440 << 10) - b;
        }
        if (!here)
            here = 1;
        int dx = (int16_t)((east << 10) / here);
        if ((dx < 0 ? -dx : dx) > dlon)
            dx = dx < 0 ? -dlon : dlon;
        const int nlon = (int16_t)(lon + dx), nlat = (int16_t)(lat + north);
        if (a > b) {
            s.lon = nlon;
            s.cost = 5400;
            if (a < b * 2) {
                s.lat = nlat;
                s.cost = 7560;
            }
        } else {
            s.lat = nlat;
            s.cost = 5400;
            if (b < a * 2) {
                s.lon = nlon;
                s.cost = 7560;
            }
        }
    }
    if (s.lon >= 2880)
        s.lon -= 2880;
    if (s.lon < 0)
        s.lon += 2880;
    if (s.lat == 720 || s.lat == -720)
        s.lon = tlon;
    return s;
}

/* a craft at its waypoint: the waypoint gone, it patrols at half speed */
static void patrol(int c)
{
    uint8_t *p = craft(c);
    const int me = craft_loc(c);
    drop_waypoint(c);
    gs_put16(p + 0x10, 0xffff);
    gs_put16(p + 0x0e, (unsigned)(type_speed(p[0]) / 2));
    p[4] = 0;
    if (me >= 0)
        loc(me)[0x10] &= (uint8_t)~2;
}

/* one 5-second step of all that moves (LOC 0x10 bit 1): LOC 0x06 the
 * steps to its next move, 0x08 the remainder of its cost over the speed */
static int move_all(const gs_time *t, gs_craft_event *ev, int n, int max, bool *moved)
{
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *e = loc(l);
        if (!(e[0x10] & 2) || !e[0] || e[1] >= CRAFTS)
            continue;
        const int wait = get16(e + 6) - 1;
        gs_put16(e + 6, (unsigned)wait);
        if (wait > 0)
            continue;
        uint8_t *p = craft(e[1]);
        if (!get16(p + 0x0c)) { /* a UFO taking off */
            gs_put16(p + 0x0c, 1);
            const int mission = get16(p + 0x1c);
            const int points = mission == 1 ? 30 : mission == 2 ? 50 : mission == 5 ? 10 : 0;
            if (points)
                gs_ufo_activity(get16(e + 2), get16(e + 4), points, t->month);
        }
        int tlon, tlat, dest = -1;
        if (p[4] == 1) {
            dest = get16(p + 0x10);
            if (dest < 0 || dest >= LOCS)
                continue;
            tlon = get16(loc(dest) + 2);
            tlat = get16(loc(dest) + 4);
            const int alt = loc(dest)[1] < CRAFTS ? get16(craft(loc(dest)[1]) + 0x0c) : 0;
            gs_put16(p + 0x0c, alt ? (unsigned)alt : 1u);
            gs_put16(p + 0x0e, (unsigned)type_speed(p[0]));
        } else if (p[4] == 2) {
            tlon = get16(p + 0x14);
            tlat = get16(p + 0x16);
        } else {
            continue;
        }
        const step s = step_to(get16(e + 2), get16(e + 4), tlon, tlat);
        gs_put16(e + 2, (unsigned)s.lon);
        gs_put16(e + 4, (unsigned)s.lat);
        *moved = true;
        if (s.lon == tlon && s.lat == tlat) {
            if (dest >= 0) {
                const int kind = loc(dest)[0];
                if (kind == LOC_XBASE && e[0] == LOC_CRAFT) {
                    land(e[1]);
                } else if (kind == LOC_WAYPOINT && e[0] == LOC_CRAFT) {
                    const unsigned id = gs_le16u(loc(dest) + 0x0a);
                    patrol(e[1]);
                    n = add_event(ev, n, max, GS_CRAFT_EV_ARRIVED, e[1], (int)id, false);
                }
            } else if (e[0] == LOC_UFO) {
                gs_ufo_next_stage(l);
            }
        }
        const int speed = get16(p + 0x0e);
        if (speed && get16(p + 0x0c)) {
            const int cost = s.cost + get16(e + 8);
            gs_put16(e + 6, (unsigned)(cost / speed));
            gs_put16(e + 8, (unsigned)(cost % speed));
        }
    }
    return n;
}

/* every 10 minutes: the fuel spent in the air; low, the craft turns home
 * (the original's test: the 10-minute spells its fuel lasts at its type's
 * speed against the way home, |dlon| cos(lat) + |dlat|, flown at it) */
static int fuel_pass(gs_craft_event *ev, int n, int max)
{
    for (int l = 0; l < LOCS; ++l) {
        if (loc(l)[0] != LOC_CRAFT || loc(l)[1] >= CRAFTS)
            continue;
        const int c = loc(l)[1];
        uint8_t *p = craft(c);
        if (!gs_le16u(p + 0x0c) || (p[0x64] & IN_BASE))
            continue;
        const int type = p[0];
        const int use = type == SKYRANGER || type == INTERCEPTOR ? get16(p + 0x0e) / 100 : 1;
        int fuel = get16(p + 0x18);
        if (use >= fuel)
            continue;
        fuel -= use;
        gs_put16(p + 0x18, (unsigned)fuel);
        if (p[0x64] & LOW_FUEL)
            continue;
        const int left = fuel - use, speed = type_speed(type);
        if (left >= type_fuel(type) / 2 || speed < 100)
            continue;
        const int spells = left / (speed / 100);
        const int b = get16(p + 0x1a);
        if (b < 0 || b >= LOCS)
            continue;
        int dlon = get16(loc(l) + 2) - get16(loc(b) + 2);
        if (dlon < 0)
            dlon = -dlon;
        if (dlon > 1440)
            dlon = 2880 - dlon;
        int dlat = get16(loc(l) + 4) - get16(loc(b) + 4);
        if (dlat < 0)
            dlat = -dlat;
        const int mid = (get16(loc(b) + 4) + get16(loc(l) + 4)) / 2;
        const int cosv = mid >= 0 ? gs_cos[mid] : gs_sin[720 + mid];
        const int way = (cosv >> 8) * dlon + dlat * 4;
        if (way * 12 / speed + 1 < spells)
            continue;
        if (p[4] == 1)
            drop_waypoint(c);
        return_to_base(c);
        p[0x64] |= LOW_FUEL;
        n = add_event(ev, n, max, GS_CRAFT_EV_LOW_FUEL, c, 0, false);
    }
    return n;
}

static uint8_t *base_of(const uint8_t *p)
{
    const int b = get16(p + 0x1a);
    if (b < 0 || b >= LOCS)
        return NULL;
    return gs_state[GS_F_BASE].data + loc(b)[1] * BASE_SIZE;
}

/* the crafts at their bases with this status */
static uint8_t *docked(int l, unsigned status)
{
    if (loc(l)[0] != LOC_CRAFT || loc(l)[0x0e] || loc(l)[1] >= CRAFTS)
        return NULL;
    uint8_t *p = craft(loc(l)[1]);
    return gs_le16u(p + 0x2a) == status ? p : NULL;
}

/* every 30 minutes: fuel 50, or 5 for an Elerium-115 of the base's */
static int refuel_pass(gs_craft_event *ev, int n, int max)
{
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *p = docked(l, STATUS_REFUELLING);
        if (!p)
            continue;
        const int full = type_fuel(p[0]);
        int fuel = get16(p + 0x18);
        if (p[0] == SKYRANGER || p[0] == INTERCEPTOR) {
            fuel += 50;
        } else {
            uint8_t *base = base_of(p);
            if (!base)
                continue;
            uint8_t *stock = base + 0x60 + ELERIUM * 2;
            if (!gs_le16u(stock)) {
                if (!(p[0x64] & NO_ELERIUM))
                    n = add_event(ev, n, max, GS_CRAFT_EV_NO_ITEM, loc(l)[1], ELERIUM, true);
                p[0x64] |= NO_ELERIUM;
                continue;
            }
            gs_put16(stock, gs_le16u(stock) - 1u);
            fuel += 5;
            if (fuel >= full)
                p[0x64] &= (uint8_t)~NO_ELERIUM;
        }
        if (fuel >= full) {
            fuel = full;
            gs_put16(p + 0x2a, STATUS_REARMING);
        }
        gs_put16(p + 0x18, (unsigned)fuel);
    }
    return n;
}

/* every hour: a point of damage */
static void repair_pass(void)
{
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *p = docked(l, STATUS_REPAIRS);
        if (!p)
            continue;
        const unsigned damage = gs_le16u(p + 0x0a) - 1u;
        gs_put16(p + 0x0a, damage);
        if (!damage)
            gs_put16(p + 0x2a, STATUS_REFUELLING);
    }
}

/* one weapon (type at 'at', ammunition at at+1) from the base's stock:
 * true while it still takes some */
static bool rearm_weapon(uint8_t *p, int at, uint8_t warned, uint8_t *base, int c,
                         gs_craft_event *ev, int *n, int max)
{
    const int w = (int8_t)p[at];
    if (w < 0 || w >= WEAPONS)
        return false;
    const uint8_t *r = weapons + w * WEAPON_SIZE;
    int ammo = get16(p + at + 1);
    if (w > 3) { /* lasers and plasma: full at once */
        if (ammo >= 100)
            return false;
        gs_put16(p + at + 1, 100);
        return true;
    }
    const int most = get16(r);
    if (ammo >= most)
        return false;
    const int item = r[4], per = item == CANNON_ROUNDS ? 50 : 1;
    uint8_t *stock = base + 0x60 + item * 2;
    const bool more = gs_le16u(stock) != 0;
    const int have = (int)gs_le16u(stock) * per;
    int add = get16(r + 2);
    if (add > have) {
        add = have;
        if (ammo + add < most) {
            if (!(p[0x64] & warned))
                *n = add_event(ev, *n, max, GS_CRAFT_EV_NO_ITEM, c, item, false);
            p[0x64] |= warned;
        }
    }
    if (ammo + add > most) {
        add = most - ammo;
        p[0x64] &= (uint8_t)~warned;
    }
    ammo += add;
    gs_put16(p + at + 1, (unsigned)ammo);
    if (add) {
        const int used = add / per ? add / per : 1;
        gs_put16(stock, gs_le16u(stock) - (unsigned)used);
    }
    return more;
}

/* every hour, after the repairs: ammunition from the base's stock */
static int rearm_pass(gs_craft_event *ev, int n, int max)
{
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *p = docked(l, STATUS_REARMING);
        uint8_t *base = p ? base_of(p) : NULL;
        if (!base)
            continue;
        const int c = loc(l)[1];
        bool busy = rearm_weapon(p, 1, NO_AMMO_LEFT, base, c, ev, &n, max);
        busy |= rearm_weapon(p, 5, NO_AMMO_RIGHT, base, c, ev, &n, max);
        if (!busy)
            gs_put16(p + 0x2a, STATUS_READY);
    }
    return n;
}

static int detect(int month, gs_craft_event *ev, int n, int max)
{
    int seen[8];
    const int k = gs_ufo_detect(month, seen, 8);
    for (int i = 0; i < k; ++i)
        n = add_event(ev, n, max, GS_CRAFT_EV_UFO_SEEN, -1, seen[i], false);
    return n;
}

int gs_craft_run(gs_time *t, int steps, gs_craft_event *ev, int max, bool *moved)
{
    *moved = false;
    if (!gs_state_loaded() || !types_loaded) {
        gs_time_step(t, 5 * steps);
        return 0;
    }
    int n = 0;
    /* step by step, as the original; stopped by what the player is told */
    while (steps-- > 0 && !n) {
        const int minute = t->minute, hour = t->hour, day = t->day, month = t->month;
        gs_time_step(t, 5);
        n = move_all(t, ev, n, max, moved);
        if (t->minute == minute)
            continue;
        if (t->minute == 30) {
            gs_missions_half_hour(t->month);
            n = detect(t->month, ev, n, max);
            n = refuel_pass(ev, n, max);
        }
        if (t->minute % 10 == 0) {
            n = fuel_pass(ev, n, max);
            gs_ufo_find_bases();
        }
        if (t->hour != hour) {
            gs_missions_half_hour(t->month);
            n = detect(t->month, ev, n, max);
            n = refuel_pass(ev, n, max);
            repair_pass();
            n = rearm_pass(ev, n, max);
        }
        if (t->day != day)
            gs_missions_day(t->month);
        if (t->month != month)
            gs_missions_month(t->month, t->year);
    }
    return n;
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

/* a craft at its waypoint (already patrolling there): true to redirect it */
bool gs_craft_arrived(gs_input *in, const gs_craft_event *ev)
{
    const int c = ev->craft;
    static const box ok = {58, 144, 140, 12}, redirect = {58, 160, 140, 12};
    char name[40], target[40];
    craft_name(c, name, sizeof(name));
    snprintf(target, sizeof(target), "%s%d", gs_str(&gs_text, STR_WAYPOINT_N), ev->item);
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
        return_to_base(c);
    } else if (r == GS_CRAFT_PATROL) {
        patrol(c);
    }
    return r;
}

/* s word-wrapped to w and centred in [x, x+w), its lines centred about y */
static void text_wrapped(const gs_font *f, int x, int w, int y, int step, uint8_t color,
                         const char *s)
{
    char lines[6][64];
    int n = 0;
    while (*s && n < 6) {
        while (*s == ' ')
            ++s;
        char *line = lines[n];
        size_t len = 0;
        line[0] = 0;
        while (*s) {
            const char *end = s;
            while (*end && *end != ' ')
                ++end;
            char try[64];
            const size_t word = (size_t)(end - s);
            if (len + 1 + word >= sizeof(try))
                break;
            memcpy(try, line, len);
            size_t k = len;
            if (k)
                try[k++] = ' ';
            memcpy(try + k, s, word);
            try[k + word] = 0;
            if (len && gs_text_width(f, try) > w)
                break;
            memcpy(line, try, k + word + 1);
            len = k + word;
            s = end;
            while (*s == ' ')
                ++s;
        }
        if (!len && *s) { /* a word wider than the line */
            size_t word = 0;
            while (s[word] && s[word] != ' ')
                ++word;
            len = word < 63 ? word : 63;
            memcpy(line, s, len);
            line[len] = 0;
            s += word;
        }
        ++n;
    }
    y -= n * step / 2;
    for (int i = 0; i < n; ++i)
        gs_ui_text_center(f, x, w, y + i * step, color, lines[i]);
}

/* a joined with b, a space between them unless one of them has it */
static void join(char *out, size_t size, const char *b)
{
    size_t len = strlen(out);
    if (len && out[len - 1] != ' ' && *b && *b != ' ' && len + 1 < size)
        out[len++] = ' ';
    while (*b && len + 1 < size)
        out[len++] = *b++;
    out[len] = 0;
}

static bool two_buttons(gs_input *in, const box *ok, const box *five)
{
    gs_ui_button(ok->x, ok->y, ok->w, ok->h, gs_str(&gs_text, STR_OK), 134);
    gs_ui_button(five->x, five->y, five->w, five->h, gs_str(&gs_text, STR_OK_5_SECS), 134);
    unsigned prev = ~0u;
    bool slow = false;
    while (wait_click(in, &prev)) {
        if (in_box(ok, in))
            break;
        if (in_box(five, in)) {
            slow = true;
            break;
        }
    }
    with_back12(false);
    return slow;
}

/* a UFO seen, as the original's window: 24,48,208,120 on BACK15, its
 * number, size, altitude, heading and speed; Centre on UFO - 5 secs,
 * Cancel (48,128 and 48,144, 160x12) */
static bool ufo_seen(gs_input *in, int l)
{
    static const box centre = {48, 128, 160, 12}, cancel = {48, 144, 160, 12};
    const uint8_t *e = loc(l), *p = craft(e[1]);
    const int alt = get16(p + 0x0c);
    char s[48];
    gs_ui_back("GEOGRAPH/BACK15.SCR");
    gs_ui_palette(4);
    gs_ui_window(24, 48, 208, 120, 242);
    snprintf(s, sizeof(s), "%s%u", gs_str(&gs_text, STR_UFO_N), gs_le16u(e + 0x0a));
    gs_draw_text(&gs_big, 48, 56, 239, s);
    gs_draw_text(&gs_small, 48, 72, 239, gs_str(&gs_text, STR_DETECTED));
    const int size = p[0] < TYPES ? get16(types + p[0] * TYPE_SIZE + 8) : 0;
    snprintf(s, sizeof(s), "%d", alt ? get16(p + 0x0e) : 0);
    const char *values[4] = {gs_str(&gs_text, STR_SIZE_0 + size),
                             gs_str(&gs_text, STR_ALTITUDE_0 + alt),
                             gs_str(&gs_text, STR_HEADING_0 + gs_ufo_heading(l)), s};
    for (int i = 0; i < 4; ++i) {
        const char *label = gs_str(&gs_text, STR_SIZE + i);
        const int y = 82 + i * 8;
        gs_draw_text(&gs_small, 48, y, 239, label);
        gs_draw_text(&gs_small, 48 + gs_text_width(&gs_small, label) + gs_small.space, y, 138,
                     values[i]);
    }
    gs_ui_button(centre.x, centre.y, centre.w, centre.h, gs_str(&gs_text, STR_CENTRE_ON_UFO), 134);
    gs_ui_button(cancel.x, cancel.y, cancel.w, cancel.h, gs_str(&gs_text, STR_CANCEL), 134);
    unsigned prev = ~0u;
    bool go = false;
    while (wait_click(in, &prev)) {
        if (in_box(&centre, in)) {
            go = true;
            break;
        }
        if (in_box(&cancel, in))
            break;
    }
    with_back12(false);
    return go;
}

bool gs_craft_message(gs_input *in, const gs_craft_event *ev)
{
    if (ev->kind == GS_CRAFT_EV_UFO_SEEN)
        return ufo_seen(in, ev->item);
    char name[40];
    craft_name(ev->craft, name, sizeof(name));
    with_back12(true);
    if (ev->kind == GS_CRAFT_EV_LOW_FUEL) {
        /* as the original: 16,40,224,120; OK 30,120 and OK - 5 secs 136,120 (90x18) */
        static const box ok = {30, 120, 90, 18}, five = {136, 120, 90, 18};
        gs_ui_window(16, 40, 224, 120, 242);
        gs_ui_text_center(&gs_big, 21, 214, 60, 239, name);
        text_lines(&gs_small, 21, 214, 78, 10, 239, gs_str(&gs_text, STR_LOW_FUEL), true);
        return two_buttons(in, &ok, &five);
    }
    /* not enough of an item: 0,20,256,160; OK 48,150 and OK - 5 secs 172,150 (100x18) */
    static const box ok = {48, 150, 100, 18}, five = {172, 150, 100, 18};
    char s[160] = "", base[17] = "";
    const int item = gs_org_item_name(ev->item);
    const uint8_t *b = base_of(craft(ev->craft));
    if (b) {
        memcpy(base, b, 16);
        base[16] = 0;
    }
    join(s, sizeof(s), gs_str(&gs_text, STR_NOT_ENOUGH));
    if (item >= 0)
        join(s, sizeof(s), gs_str(&gs_text, item));
    join(s, sizeof(s), gs_str(&gs_text, ev->refuel ? STR_TO_REFUEL : STR_TO_REARM));
    join(s, sizeof(s), name);
    join(s, sizeof(s), gs_str(&gs_text, STR_AT));
    join(s, sizeof(s), base);
    gs_ui_window(0, 20, 256, 160, 242);
    text_wrapped(&gs_big, 5, 246, 96, 16, 239, s);
    return two_buttons(in, &ok, &five);
}

bool gs_craft_flying(int c)
{
    return c >= 0 && c < CRAFTS && craft(c)[0] < XCOM_TYPES && !(craft(c)[0x64] & IN_BASE);
}

bool gs_craft_ready(int c)
{
    return c >= 0 && c < CRAFTS && craft(c)[0] < XCOM_TYPES && !craft(c)[4] &&
           gs_le16u(craft(c) + 0x2a) == STATUS_READY;
}
