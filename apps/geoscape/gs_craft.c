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
#define STR_CYDONIA 282       /* the banner's button */
#define STR_CYDONIA_ASK 278   /* "Вы уверены, что хотите послать корабль на задание в Сидонию?" */
#define STR_MARS_LANDING 912  /* its words follow */
#define STR_MARS_ASSAULT 914  /* its words follow */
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
#define STR_HEADING_THERE 798 /* "НАЦЕЛИТЬ НА:" */
#define STR_LOW_FUEL 802
#define STR_UFO_N 235
#define STR_CRAFT_LABEL 236   /* "КОРАБЛЬ>" */
#define STR_CRASHED_UFO 237
#define STR_CRASH_BRIEF 238
#define STR_UFO_LANDED 239
#define STR_LANDING_BRIEF 240
#define STR_YES 279
#define STR_NO 280
#define STR_READY_FOR 343   /* two lines */
#define STR_BEGIN_MISSION 344
#define STR_CENTRE_SITE 48
#define STR_CANCEL_SITE 49
#define STR_TERRORISE 932
#define STR_TERROR_SITE 248
#define STR_TERROR_MISSION 249
#define STR_TERROR_BRIEF 250
#define STR_ABASE_ATTACK 244
#define STR_CRAFT_LABEL2 245 /* the same "КОРАБЛЬ>", another of its strings */
#define STR_ABASE_BRIEF 246
#define STR_TARGET 273
#define STR_STATUS_LOW_DAMAGED 288 /* low fuel: damaged, returning; 289 returning */
#define STR_STATUS_PATROL 290
#define STR_STATUS_PURSUIT 291
#define STR_STATUS_BASE 298 /* speed, top speed, altitude follow */
#define STR_ALT_VERY_LOW 302 /* .. 305 very high */
#define STR_FUEL 306
#define STR_WEAPON_1 307
#define STR_NOTHING 308
#define STR_AMMO 309
#define STR_WEAPON_2 310
#define STR_UFO_LOST 384
#define STR_LAST_KNOWN 386
#define STR_ALIEN_BASE_N 390 /* crash site, landing site, waypoint, terror site */
#define STR_HEADING_0 357 /* .. 364: north .. north-west */
#define STR_SIZE_0 367    /* by the type's size */
#define STR_ALTITUDE_0 373 /* .. 377: landed .. very high */
#define STR_DETECTED 378
#define STR_SIZE 379      /* altitude, heading, speed follow */
#define STR_CENTRE_ON_UFO 383
#define STR_DECODED 721    /* the hyperwave decoder's report */
#define STR_CRAFT_TYPE 722 /* race, mission, zone follow */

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
/* the soldiers it carries (the original's 0x62132) */
static int type_crew(int type) { return type < TYPES ? (int16_t)gs_le16(types + type * TYPE_SIZE + 0x12) : 0; }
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

int gs_loc_of_craft(int c)
{
    return craft_loc(c);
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
static uint8_t ink(int c) { return (uint8_t)(c - 1); }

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
        ev[n++] = (gs_craft_event){kind, c, item, refuel, 0, 0, 0};
    return n;
}

static bool followed(int l);

/* a UFO lost by the crafts following it: its number and last place kept */
static int add_lost(gs_craft_event *ev, int n, int max, int l)
{
    if (n >= max)
        return n;
    n = add_event(ev, n, max, GS_CRAFT_EV_UFO_LOST, -1, l, false);
    ev[n - 1].id = gs_le16u(loc(l) + 0x0a);
    ev[n - 1].lon = get16(loc(l) + 2);
    ev[n - 1].lat = get16(loc(l) + 4);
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

/* a craft at a site, an alien base, a landed UFO: one without soldiers
 * or vehicles aboard waits over a landed UFO, else goes home (the
 * original's; with them the original asks for the battle: not yet) */
/* a craft at a site (0x40d97): with soldiers or items aboard and a craft
 * that carries them, the battle is asked about (crash and landing sites
 * here); else it hovers over a landing site or goes home */
static int at_site(int c, int kind, int site, gs_craft_event *ev, int n, int max)
{
    uint8_t *p = craft(c);
    leave_interception(p);
    bool crew = false;
    const int me = craft_loc(c);
    const uint8_t *sol = gs_state[GS_F_SOLDIER].data;
    if (type_crew(p[0])) {
        for (int i = 0; i < 250 && !crew; ++i)
            if (get16(sol + i * 68) != -1 && get16(sol + i * 68 + 4) == me)
                crew = true;
        for (int i = 0; i < 5 && !crew; ++i)
            crew = p[0x2c + i] != 0;
    }
    if (crew) {
        if (kind >= 4 && kind <= 8 && kind != 7)
            n = add_event(ev, n, max, GS_CRAFT_EV_SITE, c, site, false);
        return n;
    }
    if (kind == 6) {
        gs_put16(p + 0x0c, 1);
        gs_put16(p + 0x0e, (unsigned)(type_speed(p[0]) / 2));
    } else {
        return_to_base(c);
    }
    return n;
}

void gs_craft_go_home(int l)
{
    if (l >= 0 && l < LOCS && loc(l)[0] == LOC_CRAFT && loc(l)[1] < CRAFTS)
        return_to_base(loc(l)[1]);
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
                int kind = loc(dest)[0];
                if (kind == LOC_UFO && loc(dest)[1] < CRAFTS &&
                    !get16(craft(loc(dest)[1]) + 0x0c))
                    kind = 6; /* a UFO landed: as a landing site */
                if (kind == LOC_UFO && e[0] == LOC_CRAFT) {
                    uint8_t *u = craft(loc(dest)[1]);
                    if (get16(p + 0x12) == -1) {
                        if (gs_dogfight_engage(l, dest) >= 0)
                            n = add_event(ev, n, max, GS_CRAFT_EV_INTERCEPT, e[1], l, false);
                    } else if (get16(p + 0x0e) < get16(u + 0x0e)) {
                        leave_interception(p);
                    }
                    if (get16(p + 0x0e) > get16(u + 0x0e))
                        gs_put16(p + 0x0e, (unsigned)get16(u + 0x0e));
                } else if (kind >= 4 && kind <= 8 && kind != LOC_WAYPOINT && e[0] == LOC_CRAFT) {
                    n = at_site(e[1], kind, dest, ev, n, max);
                } else if (kind == LOC_XBASE && e[0] == LOC_CRAFT) {
                    land(e[1]);
                } else if (kind == LOC_XBASE && e[0] == LOC_UFO) {
                    n = add_event(ev, n, max, GS_CRAFT_EV_BASE_ATTACK, -1, l, false);
                } else if (kind == LOC_WAYPOINT && e[0] == LOC_CRAFT) {
                    const unsigned id = gs_le16u(loc(dest) + 0x0a);
                    patrol(e[1]);
                    n = add_event(ev, n, max, GS_CRAFT_EV_ARRIVED, e[1], (int)id, false);
                }
            } else if (e[0] == LOC_UFO) {
                const bool seen = !(e[0x10] & 1);
                if (gs_ufo_next_stage(l))
                    n = add_event(ev, n, max, GS_CRAFT_EV_TERROR, -1, l, false);
                if (!e[0] && seen && followed(l))
                    n = add_lost(ev, n, max, l);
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
    const int most = get16(r + 12);
    if (ammo >= most)
        return false;
    const int item = r[16], per = item == CANNON_ROUNDS ? 50 : 1;
    uint8_t *stock = base + 0x60 + item * 2;
    const bool more = gs_le16u(stock) != 0;
    const int have = (int)gs_le16u(stock) * per;
    int add = get16(r + 14);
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
    int seen[8], lost[8], nlost = 0;
    const int k = gs_ufo_detect(month, seen, 8, lost, &nlost);
    for (int i = 0; i < nlost; ++i)
        if (followed(lost[i]))
            n = add_lost(ev, n, max, lost[i]);
    for (int i = 0; i < k; ++i)
        n = add_event(ev, n, max, GS_CRAFT_EV_UFO_SEEN, -1, seen[i], false);
    return n;
}

/* every hour, crash and terror sites (0x29bb0): their hours counted down;
 * at the end kept 3 hours more while a craft is on its way, else gone (a
 * terror site's 1000 points to the aliens) */
static void sites_hour(int month)
{
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *e = loc(l);
        if (e[0] != 5 && e[0] != 8)
            continue;
        const int left = get16(e + 6) - 1;
        gs_put16(e + 6, (unsigned)left);
        if (left)
            continue;
        bool coming = false;
        for (int k = 0; k < LOCS; ++k) {
            const uint8_t *f = loc(k);
            if (f[0] == LOC_CRAFT && f[1] < CRAFTS && craft(f[1])[4] &&
                get16(craft(f[1]) + 0x10) == l)
                coming = true;
        }
        if (coming) {
            gs_put16(e + 6, 3);
            continue;
        }
        if (e[0] == 8)
            gs_ufo_activity(get16(e + 2), get16(e + 4), 1000, month);
        e[0] = 0;
        if (e[1] < CRAFTS)
            craft(e[1])[0] = 0xff;
    }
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
            gs_ufo_find_xbases();
            gs_ufo_find_bases();
        }
        if (t->hour != hour) {
            gs_missions_half_hour(t->month);
            n = detect(t->month, ev, n, max);
            n = refuel_pass(ev, n, max);
            repair_pass();
            n = rearm_pass(ev, n, max);
            sites_hour(t->month);
            n = gs_econ_hour(t->month, ev, n, max);
        }
        /* as the original: the month's end, then the day's */
        if (t->month != month) {
            gs_missions_month(t->month, t->year);
            n = gs_month_run(t->month, t->year, ev, n, max);
        }
        if (t->day != day) {
            n = gs_day_run(t->month, ev, n, max);
            gs_missions_day(t->month);
        }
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

static void with_back15(bool on)
{
    gs_ui_back(on ? "GEOGRAPH/BACK15.SCR" : "GEOGRAPH/BACK01.SCR");
    gs_ui_palette(on ? 7 : 0); /* the original's 8th (0x427c6, 0x43946) */
}

#define STR_CANCEL_LIST 71 /* "Отмена", the list's */

static void loc_name(int l, char *out, size_t size);

static void intercept_header(const gs_list *l) /* 0x39f0a */
{
    gs_ui_text_center(&gs_big, 0, 320, l->y + 16, ink(0xf0), gs_str(&gs_text, STR_LAUNCH));
    gs_draw_text(&gs_small, l->x + 14, l->y + 40, ink(0x86), gs_str(&gs_text, STR_CRAFT));
    gs_draw_text(&gs_small, l->x + 100, l->y + 40, ink(0x86), gs_str(&gs_text, STR_STATUS));
    gs_draw_text(&gs_small, l->x + 165, l->y + 40, ink(0x86), gs_str(&gs_text, STR_BASE));
    text_lines(&gs_small, l->x + 242, 0, l->y + 32, 8, ink(0x86), gs_str(&gs_text, STR_WEAPONS_CREW), false);
    gs_ui_button(l->button[0].x, l->button[0].y, l->button[0].w, l->button[0].h,
                 gs_str(&gs_text, STR_CANCEL_LIST), 0x86);
}

/* a number in 0x8b when not 0, else in the list's colour (0x3a1ce) */
static int count_at(int x, int y, int v)
{
    char s[12];
    snprintf(s, sizeof(s), "%d", v);
    gs_draw_text(&gs_small, x, y, ink(v ? 0x8b : 0xf0), s);
    return x + gs_text_width(&gs_small, s);
}

static void intercept_row(const gs_list *l, int item, int y) /* 0x3a034 */
{
    const int c = loc(item)[1];
    const uint8_t *p = craft(c);
    char s[40];
    craft_name(c, s, sizeof(s));
    gs_draw_text(&gs_small, l->x + 14, y, ink(0xf0), s);
    const unsigned status = gs_le16u(p + 0x2a);
    if (status <= 4)
        gs_draw_text(&gs_small, l->x + 100, y, ink(status ? 0xf0 : 0x8b), gs_str(&gs_text, STR_READY + status));
    const int base_loc = get16(p + 0x1a);
    if (base_loc >= 0 && base_loc < LOCS && loc(base_loc)[0] == LOC_XBASE) {
        char name[17];
        memcpy(name, gs_state[GS_F_BASE].data + loc(base_loc)[1] * BASE_SIZE, 16);
        name[16] = 0;
        gs_draw_text(&gs_small, l->x + 165, y, ink(0xf0), name);
    }
    uint8_t t[TYPE_SIZE];
    const bool carries = p[0] < TYPES && gs_org_read(0x6211a + p[0] * TYPE_SIZE, t, sizeof(t)) &&
                         get16(t + 0x18);
    int crew = 0, hwp = 0;
    if (carries) {
        for (int i = 0; i < SOLDIERS; ++i) {
            const uint8_t *s0 = gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE;
            if (get16(s0) != -1 && get16(s0 + 4) == item)
                ++crew;
        }
        for (int i = 0; i < 5; ++i)
            hwp += p[0x2c + i];
    }
    int x = count_at(l->x + 250, y, ((int8_t)p[1] != -1) + ((int8_t)p[5] != -1));
    gs_draw_text(&gs_small, x, y, ink(0xf0), "/");
    x = count_at(x + gs_text_width(&gs_small, "/"), y, crew);
    gs_draw_text(&gs_small, x, y, ink(0xf0), "/");
    count_at(x + gs_text_width(&gs_small, "/"), y, hwp);
}

/* "Запустите перехватчик" as the original's list (0x39d00, 0x39db0): the
 * crafts in the LOCs' order (all, or base_loc's), opened in steps; a row
 * picked: its craft, else -1 */
int gs_craft_intercept(gs_input *in, int base_loc)
{
    int16_t items[LOCS];
    int n = 0;
    for (int l = 0; l < LOCS; ++l) {
        const uint8_t *e = loc(l);
        if (e[0] != LOC_CRAFT || e[0x0e] || e[1] >= CRAFTS || get16(craft(e[1]) + 0x2a) == -1)
            continue;
        if (base_loc >= 0 && get16(craft(e[1]) + 0x1a) != base_loc)
            continue;
        items[n++] = (int16_t)l;
    }
    int first = 0;
    with_back12(true);
    const gs_list l = {.x = 0, .y = 30, .w = 320, .h = 140, .color = 0xf0, .row_h = 8,
                       .top = 40, .bottom = 116, .count = n, .items = items,
                       .header = intercept_header, .row = intercept_row, .buttons = 1,
                       .button = {{16, 146, 288, 16}}, .open_steps = 20, .open_x = 150,
                       .open_y = 30, .open_w = 20, .open_h = 140};
    const gs_list_pick p = gs_ui_list(in, &l, &first);
    with_back12(false);
    return p.button || p.item < 0 ? -1 : loc(p.item)[1];
}

/* a site, an alien base or a waypoint clicked on the globe (0x399a0): its
 * name and the crafts heading there, OK */
void gs_craft_site_info(gs_input *in, int l)
{
    static const box ok = {48, 135, 160, 16};
    char s[48];
    gs_ui_back("GEOGRAPH/BACK01.SCR");
    gs_ui_palette(0);
    gs_ui_window(32, 40, 192, 120, 0x8b + 2);
    loc_name(l, s, sizeof(s));
    gs_ui_text_center(&gs_big, 0, 256, 54, ink(0x8b), s);
    gs_ui_text_center(&gs_small, 0, 256, 74, ink(0xf0), gs_str(&gs_text, STR_HEADING_THERE));
    int y = 84;
    for (int k = 0; k < LOCS && y < 128; ++k) {
        const uint8_t *e = loc(k);
        if (e[0] != LOC_CRAFT || e[1] >= CRAFTS || get16(craft(e[1]) + 0x10) != l)
            continue;
        craft_name(e[1], s, sizeof(s));
        gs_ui_text_center(&gs_small, 0, 256, y, ink(0xf0), s);
        y += 8;
    }
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 0x86);
    unsigned prev = ~0u;
    while (wait_click(in, &prev) && !in_box(&ok, in)) {
    }
}

static void wrapped(int x, int y, int right, int step, uint8_t color, const char *s);

/* "Cydonia or Bust" researched (RESEARCH.DAT topic 58, the original's
 * 0x627fa) and craft c an Avenger (type 2): the banner's Cydonia button */
static bool cydonia_craft(int c)
{
    const uint8_t *r = gs_state[GS_F_RESEARCH].data + 58 * 22;
    return c >= 0 && c < CRAFTS && (r[0x0a] & 1) && craft(c)[0] == 2;
}

/* the target's banner (0x3aa30): "Выберите цель", Cancel; Cydonia when it
 * may go */
void gs_craft_target_banner(int c)
{
    gs_ui_window(0, 0, 256, 28, 242);
    gs_draw_text(&gs_small, 10, 10, 239, gs_str(&gs_text, STR_SELECT_TARGET));
    gs_ui_button(110, 8, 60, 12, gs_str(&gs_text, STR_CANCEL), 134);
    if (cydonia_craft(c))
        gs_ui_button(180, 8, 60, 12, gs_str(&gs_text, STR_CYDONIA), 134);
}

/* a click on the banner's Cydonia (0x3a888): the Avenger free (no UFO
 * followed, 0x12) with a soldier aboard or something in its hold, asked
 * "Вы уверены..." (0x3a941): true to go */
bool gs_craft_target_cydonia(gs_input *in, int c, int x, int y)
{
    if (!cydonia_craft(c) || get16(craft(c) + 0x12) != -1 || x < 180 || x >= 250 || y < 8 || y >= 20)
        return false;
    const int me = gs_loc_of_craft(c);
    bool crew = false;
    for (int i = 0; i < 250 && !crew; ++i) {
        const uint8_t *s0 = gs_state[GS_F_SOLDIER].data + i * SOLDIER_SIZE;
        crew = get16(s0) != -1 && get16(s0 + 4) == me;
    }
    for (int k = 0; k < 5 && !crew; ++k)
        crew = craft(c)[0x2c + k] != 0;
    if (!crew)
        return false;
    static const box yes = {60, 148, 80, 18}, no = {180, 148, 80, 18};
    gs_ui_back("GEOGRAPH/BACK12.SCR");
    gs_ui_palette(5); /* the original's 6th */
    gs_ui_window(32, 20, 256, 160, 0x86 + 2);
    gs_ui_text_block(&gs_big, 160, 240, 90, 16, ink(0x8b), gs_str(&gs_text, STR_CYDONIA_ASK));
    gs_ui_button(yes.x, yes.y, yes.w, yes.h, gs_str(&gs_text, STR_YES), 0x86);
    gs_ui_button(no.x, no.y, no.w, no.h, gs_str(&gs_text, STR_NO), 0x86);
    unsigned prev = ~0u;
    bool r = false;
    while (wait_click(in, &prev)) {
        if (in_box(&yes, in)) {
            r = true;
            break;
        }
        if (in_box(&no, in))
            break;
    }
    with_back12(false);
    return r;
}

/* Cydonia's briefings: the landing (0x353ad: BACK16, its craft) and the
 * final assault (0x358bc: BACK01) */
void gs_craft_cydonia_briefing(gs_input *in, int stage, int craft_loc)
{
    static const box ok = {100, 164, 120, 18};
    gs_ui_back(stage == 1 ? "GEOGRAPH/BACK16.SCR" : "GEOGRAPH/BACK01.SCR");
    gs_ui_palette(stage == 1 ? 6 : 0); /* the original's 7th and 1st */
    gs_ui_window(0, 0, 320, 200, 0xf0 + 2);
    gs_draw_text(&gs_big, 16, 24, ink(0x86), gs_str(&gs_text, stage == 1 ? STR_MARS_LANDING : STR_MARS_ASSAULT));
    if (stage == 1) {
        char s[64], name[40];
        const int c = craft_loc >= 0 && craft_loc < LOCS ? loc(craft_loc)[1] : -1;
        name[0] = 0;
        if (c >= 0 && c < CRAFTS)
            craft_name(c, name, sizeof(name));
        snprintf(s, sizeof(s), "%s%s", gs_str(&gs_text, STR_CRAFT_LABEL2), name);
        gs_draw_text(&gs_big, 16, 40, ink(0x86), s);
    }
    wrapped(16, 64, 288, 8, ink(0x86), gs_str(&gs_text, stage == 1 ? STR_MARS_LANDING + 1 : STR_MARS_ASSAULT + 1));
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 0x86);
    unsigned prev = ~0u;
    while (wait_click(in, &prev) && !in_box(&ok, in)) {
    }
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

static bool ufo_seen(gs_input *in, int l, bool detected);

/* a LOC entry's name, as the original's: NLO-n, the craft's, the base's,
 * alien base-n, crash site-n, landing site-n, waypoint-n, terror site-n */
static void loc_name(int l, char *out, size_t size)
{
    const uint8_t *e = loc(l);
    const unsigned id = gs_le16u(e + 0x0a);
    out[0] = 0;
    if (e[0] == LOC_CRAFT && e[1] < CRAFTS) {
        craft_name(e[1], out, size);
    } else if (e[0] == LOC_XBASE && e[1] < 8) {
        const uint8_t *b = gs_state[GS_F_BASE].data + e[1] * BASE_SIZE;
        size_t n = 0;
        while (n < 16 && b[n] && n + 1 < size) {
            out[n] = (char)b[n];
            ++n;
        }
        out[n] = 0;
    } else if (e[0] == LOC_UFO) {
        snprintf(out, size, "%s%u", gs_str(&gs_text, STR_UFO_N), id);
    } else if (e[0] >= 4 && e[0] <= 8) {
        snprintf(out, size, "%s%u", gs_str(&gs_text, STR_ALIEN_BASE_N + e[0] - 4), id);
    }
}

static void label_value(int x, int y, const char *label, const char *value)
{
    gs_draw_text(&gs_small, x, y, 239, label);
    gs_draw_text(&gs_small, x + gs_text_width(&gs_small, label), y, 138, value);
}

/* the craft's window, as the original's: 8,8,240,184 on BACK12, its name,
 * status, base, speeds, altitude, fuel, weapons */
static void craft_info(int c)
{
    const uint8_t *p = craft(c);
    char s[64], v[48];
    with_back12(true);
    gs_ui_window(8, 8, 240, 184, 242);
    craft_name(c, s, sizeof(s));
    gs_draw_text(&gs_big, 32, 20, 239, s);
    v[0] = 0;
    if (p[0x64] & LOW_FUEL) {
        snprintf(v, sizeof(v), "%s", gs_str(&gs_text, STR_STATUS_LOW_DAMAGED + (gs_le16u(p + 0x0a) ? 0 : 1)));
    } else if (p[4] == 0) {
        snprintf(v, sizeof(v), "%s", gs_str(&gs_text, STR_STATUS_PATROL));
    } else if (p[4] == 3) {
        snprintf(v, sizeof(v), "%s", gs_str(&gs_text, STR_STATUS_PURSUIT));
    } else if (p[4] == 1) {
        /* by the destination's kind: UFO, -, base, alien base, crash site,
         * landing site, waypoint, terror site */
        static const int16_t kinds[8] = {292, -1, 293, 294, 295, 296, 297, 248};
        const int d = get16(p + 0x10);
        const int kind = d >= 0 && d < LOCS ? loc(d)[0] : 0;
        if (kind >= 1 && kind <= 8 && kinds[kind - 1] >= 0) {
            if (kind == LOC_XBASE)
                snprintf(v, sizeof(v), "%s", gs_str(&gs_text, kinds[kind - 1]));
            else
                snprintf(v, sizeof(v), "%s%u", gs_str(&gs_text, kinds[kind - 1]),
                         gs_le16u(loc(d) + 0x0a));
        }
    }
    label_value(32, 36, gs_str(&gs_text, STR_STATUS_COLON), v);
    const int b = get16(p + 0x1a);
    v[0] = 0;
    if (b >= 0 && b < LOCS)
        loc_name(b, v, sizeof(v));
    label_value(32, 52, gs_str(&gs_text, STR_STATUS_BASE), v);
    snprintf(v, sizeof(v), "%d", get16(p + 0x0e));
    label_value(32, 60, gs_str(&gs_text, STR_STATUS_BASE + 1), v);
    snprintf(v, sizeof(v), "%d", type_speed(p[0]));
    label_value(32, 68, gs_str(&gs_text, STR_STATUS_BASE + 2), v);
    const int alt = get16(p + 0x0c);
    label_value(32, 76, gs_str(&gs_text, STR_STATUS_BASE + 3),
                alt >= 0 && alt <= 4 ? gs_str(&gs_text, STR_ALT_VERY_LOW + (alt ? alt - 1 : 0)) : "");
    const int full = type_fuel(p[0]);
    snprintf(v, sizeof(v), "%d%%", full ? get16(p + 0x18) * 100 / full : 0);
    label_value(32, 84, gs_str(&gs_text, STR_FUEL), v);
    for (int i = 0; i < 2; ++i) {
        const int w = (int8_t)p[i ? 5 : 1], y = 92 + i * 8;
        const char *label = gs_str(&gs_text, i ? STR_WEAPON_2 : STR_WEAPON_1);
        if (w < 0 || w >= WEAPONS) {
            label_value(32, y, label, gs_str(&gs_text, STR_NOTHING));
            continue;
        }
        label_value(32, y, label, gs_str(&gs_text, get16(weapons + w * WEAPON_SIZE) - 1));
        snprintf(v, sizeof(v), "%d", get16(p + (i ? 6 : 2)));
        label_value(164, y, gs_str(&gs_text, STR_AMMO), v);
    }
}

static int choose(gs_input *in, const box *b, const int *labels, int n)
{
    for (int i = 0; i < n; ++i)
        gs_ui_button(b[i].x, b[i].y, b[i].w, b[i].h, gs_str(&gs_text, labels[i]), 134);
    unsigned prev = ~0u;
    while (wait_click(in, &prev))
        for (int i = 0; i < n; ++i)
            if (in_box(&b[i], in))
                return i;
    return n - 1;
}

/* patrolling where it is, as the original orders it */
static void hold(int c)
{
    uint8_t *p = craft(c);
    const int me = craft_loc(c);
    p[4] = 0;
    gs_put16(p + 0x0e, (unsigned)(type_speed(p[0]) / 2));
    gs_put16(p + 0x10, 0xffff);
    if (me >= 0)
        loc(me)[0x10] &= (uint8_t)~2;
}

/* a craft out of its base: GS_CRAFT_* chosen (the buttons as the original's) */
int gs_craft_orders(gs_input *in, int c)
{
    static const box buttons[4] = {
        {32, 116, 192, 12}, {32, 132, 192, 12}, {32, 148, 192, 12}, {32, 164, 192, 12},
    };
    static const int labels[4] = {STR_RETURN, STR_NEW_TARGET, STR_PATROL, STR_CANCEL};
    craft_info(c);
    const int r = choose(in, buttons, labels, 4);
    with_back12(false);
    uint8_t *p = craft(c);
    if ((r == GS_CRAFT_RETURN || r == GS_CRAFT_PATROL) && (p[4] == 1 || p[4] == 3))
        drop_waypoint(c);
    if (p[0x64] & LOW_FUEL)
        return GS_CRAFT_CANCEL;
    if (r == GS_CRAFT_RETURN) {
        return_to_base(c);
    } else if (r == GS_CRAFT_PATROL) {
        drop_waypoint(c);
        gs_put16(p + 0x0c, 2);
        hold(c);
    }
    return r;
}

/* the objects shown about a point of the screen (max 8): as the original
 * finds them, a box of 30720 / ((cos lat + 1) zoom) by 32 / zoom units
 * (zoom: the globe's radius / 90); for a target not crafts, bases, waypoints */
int gs_pick(const gs_globe *g, int x, int y, bool target, int *found)
{
    int lon, lat;
    if (!gs_state_loaded() || !gs_globe_point(g, x, y, &lon, &lat))
        return 0;
    int zoom = g->radius / 90;
    if (zoom < 1)
        zoom = 1;
    const int c = (lat >= 0 ? gs_cos[lat] : gs_sin[720 + lat]) + 1;
    int n = 0;
    for (int l = 0; l < LOCS && n < 8; ++l) {
        const uint8_t *e = loc(l);
        if (!e[0] || (e[0x10] & 1))
            continue;
        if (e[0] == LOC_CRAFT && (e[1] >= CRAFTS || (craft(e[1])[0x64] & IN_BASE)))
            continue;
        int dlon = lon - get16(e + 2);
        if (dlon < 0)
            dlon = -dlon;
        if (dlon > 1440)
            dlon = 2880 - dlon;
        if (dlon >= 0x7800 / (c * zoom))
            continue;
        int dlat = lat - get16(e + 4);
        if (dlat < 0)
            dlat = -dlat;
        if (dlat >= 32 / zoom)
            continue;
        if (target && (e[0] == LOC_CRAFT || e[0] == LOC_XBASE || e[0] == LOC_WAYPOINT))
            continue;
        found[n++] = l;
    }
    return n;
}

/* one of several objects, as the original asks: -1 none */
int gs_pick_one(gs_input *in, const int *found, int n)
{
    if (n <= 0)
        return -1;
    if (n == 1)
        return found[0];
    box b[8];
    char names[8][40];
    const int top = 94 - 10 * n;
    with_back15(true);
    gs_ui_window_open(60, 94, 136, 12, 60, top, 136, 20 * n + 12, 20, 0x86 + 2); /* 0x427fc */
    for (int i = 0; i < n; ++i) {
        b[i] = (box){70, top + 8 + 20 * i, 116, 16};
        loc_name(found[i], names[i], sizeof(names[i]));
        gs_ui_button(b[i].x, b[i].y, b[i].w, b[i].h, names[i], 134);
    }
    unsigned prev = ~0u;
    int r = -1;
    while (r < 0 && wait_click(in, &prev))
        for (int i = 0; i < n; ++i)
            if (in_box(&b[i], in))
                r = found[i];
    with_back12(false);
    return r;
}

/* a craft's target an object: "Target:" and its name, OK / Cancel */
bool gs_craft_to_object(gs_input *in, int c, int l)
{
    static const box ok = {68, 104, 50, 12}, cancel = {138, 104, 50, 12};
    char s[64], name[40];
    loc_name(l, name, sizeof(name));
    snprintf(s, sizeof(s), "%s%s", gs_str(&gs_text, STR_TARGET), name);
    gs_ui_window(16, 64, 224, 72, 242);
    gs_ui_text_center(&gs_big, 16, 224, 80, 239, s);
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 134);
    gs_ui_button(cancel.x, cancel.y, cancel.w, cancel.h, gs_str(&gs_text, STR_CANCEL), 134);
    unsigned prev = ~0u;
    while (wait_click(in, &prev)) {
        if (in_box(&cancel, in))
            return false;
        if (!in_box(&ok, in))
            continue;
        drop_waypoint(c);
        send_to(c, l);
        return true;
    }
    return false;
}

/* the original's text colours here (glyph colour 1 on them) */
enum { TEXT_YELLOW = 0x8b - 1, TEXT_TEAL = 0x86 - 1 };

/* a craft at a site with its crew (0x40e55): "<craft> ready for landing
 * near <site>. Begin mission?" over BACK15, Yes / No */
bool gs_craft_site(gs_input *in, const gs_craft_event *ev)
{
    static const box yes = {40, 150, 80, 20}, no = {136, 150, 80, 20};
    char s[48];
    gs_ui_back("GEOGRAPH/BACK15.SCR");
    gs_ui_palette(3); /* the original's 4th: its numbers count from 1 */
    gs_ui_window_open(112, 90, 32, 20, 20, 20, 216, 160, 20, 0x88); /* 0x40e98 */
    craft_name(ev->craft, s, sizeof(s));
    gs_ui_text_center(&gs_big, 20, 216, 40, TEXT_YELLOW, s);
    text_lines(&gs_big, 20, 216, 56, 16, TEXT_TEAL, gs_str(&gs_text, STR_READY_FOR), true);
    loc_name(ev->item, s, sizeof(s));
    gs_ui_text_center(&gs_big, 20, 216, 88, TEXT_YELLOW, s);
    gs_ui_text_center(&gs_big, 20, 216, 128, TEXT_TEAL, gs_str(&gs_text, STR_BEGIN_MISSION));
    gs_ui_button(yes.x, yes.y, yes.w, yes.h, gs_str(&gs_text, STR_YES), 0x86);
    gs_ui_button(no.x, no.y, no.w, no.h, gs_str(&gs_text, STR_NO), 0x86);
    unsigned prev = ~0u;
    bool r = false;
    while (wait_click(in, &prev)) {
        if (in_box(&yes, in)) {
            r = true;
            break;
        }
        if (in_box(&no, in))
            break;
    }
    with_back15(false);
    return r;
}

/* a terror site made (0x166a0): "Aliens terrorise" and the city over
 * BACK03; centre on it (5 Secs) or cancel */
bool gs_craft_terror(gs_input *in, const gs_craft_event *ev)
{
    static const box centre = {28, 140, 200, 16}, cancel = {28, 160, 200, 16};
    gs_ui_back("GEOGRAPH/BACK03.SCR");
    gs_ui_palette(3); /* the original's 4th */
    gs_ui_window_open(112, 90, 32, 20, 0, 0, 256, 200, 20, 0x88); /* 0x167c6 */
    gs_ui_text_center(&gs_big, 0, 256, 56, TEXT_TEAL, gs_str(&gs_text, STR_TERRORISE));
    gs_ui_text_center(&gs_big, 0, 256, 80, TEXT_TEAL, gs_str(&gs_text, gs_ufo_city(ev->item)));
    gs_ui_button(centre.x, centre.y, centre.w, centre.h, gs_str(&gs_text, STR_CENTRE_SITE), 0x86);
    gs_ui_button(cancel.x, cancel.y, cancel.w, cancel.h, gs_str(&gs_text, STR_CANCEL_SITE), 0x86);
    unsigned prev = ~0u;
    bool r = false;
    while (wait_click(in, &prev)) {
        if (in_box(&centre, in)) {
            r = true;
            break;
        }
        if (in_box(&cancel, in))
            break;
    }
    with_back15(false);
    return r;
}

/* small text in lines of at most w pixels, broken at spaces */
/* small words up to a right edge (the original's 0x6d41c) */
static void wrapped(int x, int y, int right, int step, uint8_t color, const char *s)
{
    char line[96];
    while (*s) {
        size_t n = 0, cut = 0;
        while (s[n] && s[n] != '\n' && n + 1 < sizeof(line)) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (x + gs_text_width(&gs_small, line) - 2 >= right && cut)
                break;
            if (s[n] == ' ')
                cut = n;
            ++n;
        }
        if (s[n] && s[n] != '\n' && cut)
            n = cut;
        line[n] = 0;
        gs_draw_text(&gs_small, x, y, color, line);
        s += n;
        while (*s == ' ' || *s == '\n')
            ++s;
        y += step;
    }
}

/* the battle's briefing (0x3478f): BACK16, the site's UFO, the craft, what
 * was found and what to do; OK */
void gs_craft_briefing(gs_input *in, const gs_craft_event *ev)
{
    static const box ok = {100, 164, 120, 18};
    const int kind = loc(ev->item)[0];
    const bool crash = kind == 5, terror = kind == 8, abase = kind == 4;
    char s[64], name[40];
    gs_ui_back(abase ? "GEOGRAPH/BACK01.SCR" : "GEOGRAPH/BACK16.SCR");
    gs_ui_palette(terror ? 2 : 0); /* the original's 3rd and 1st */
    gs_ui_window(0, 0, 320, 200, 0xf2);
    gs_draw_text(&gs_big, 16, 24, TEXT_TEAL,
                 gs_str(&gs_text, abase    ? STR_ABASE_ATTACK
                                  : terror ? STR_TERROR_MISSION
                                  : crash  ? STR_CRASHED_UFO
                                           : STR_UFO_LANDED));
    int y = 40;
    if (!abase) {
        snprintf(s, sizeof(s), "%s%u", gs_str(&gs_text, terror ? STR_TERROR_SITE : STR_UFO_N),
                 gs_le16u(loc(ev->item) + 0x0a));
        gs_draw_text(&gs_big, 16, y, TEXT_TEAL, s);
        y += 16;
    }
    craft_name(ev->craft, name, sizeof(name));
    snprintf(s, sizeof(s), "%s %s",
             gs_str(&gs_text, terror || abase ? STR_CRAFT_LABEL2 : STR_CRAFT_LABEL), name);
    gs_draw_text(&gs_big, 16, y, TEXT_TEAL, s);
    wrapped(16, abase ? 64 : 72, 288, 8, TEXT_TEAL,
            gs_str(&gs_text, abase    ? STR_ABASE_BRIEF
                             : terror ? STR_TERROR_BRIEF
                             : crash  ? STR_CRASH_BRIEF
                                      : STR_LANDING_BRIEF));
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 0x86);
    unsigned prev = ~0u;
    while (wait_click(in, &prev) && !in_box(&ok, in)) {
    }
    with_back15(false);
}

/* after the question, as the original: the craft home (0x3b360), marked
 * when its crew went into battle */
void gs_craft_after_site(const gs_craft_event *ev, bool battle)
{
    if (battle)
        craft(ev->craft)[0x64] |= 2;
    return_to_base(ev->craft);
}

bool gs_ufo_info(gs_input *in, int l)
{
    return ufo_seen(in, l, false);
}

/* the crafts following UFO l */
static bool follows(int c, int l)
{
    const uint8_t *p = craft(c);
    return p[0] < XCOM_TYPES && (p[4] == 1 || p[4] == 3) && get16(p + 0x10) == l;
}

static bool followed(int l)
{
    for (int c = 0; c < CRAFTS; ++c)
        if (follows(c, l))
            return true;
    return false;
}

/* a UFO lost: told when followed, then each craft following it is asked:
 * home, patrol, or to the UFO's last known place (a waypoint) */
static void ufo_lost(gs_input *in, const gs_craft_event *ev)
{
    static const box ok = {98, 112, 60, 12};
    static const box buttons[3] = {{16, 132, 224, 12}, {16, 148, 224, 12}, {16, 164, 224, 12}};
    static const int labels[3] = {STR_RETURN, STR_PATROL, STR_LAST_KNOWN};
    char s[40];
    snprintf(s, sizeof(s), "%s%d", gs_str(&gs_text, STR_UFO_N), ev->id);
    with_back15(true); /* as the original's 0x438ff: 0x86 throughout */
    gs_ui_window(32, 48, 192, 104, 0x86 + 2);
    gs_ui_text_center(&gs_big, 32, 192, 72, ink(0x86), s);
    gs_ui_text_center(&gs_big, 32, 192, 88, ink(0x86), gs_str(&gs_text, STR_UFO_LOST));
    gs_ui_button(ok.x, ok.y, ok.w, ok.h, gs_str(&gs_text, STR_OK), 134);
    unsigned prev = ~0u;
    while (wait_click(in, &prev) && !in_box(&ok, in)) {
    }
    for (int c = 0; c < CRAFTS; ++c) {
        if (!follows(c, ev->item))
            continue;
        craft_info(c);
        gs_ui_text_center(&gs_big, 8, 240, 108, 239, gs_str(&gs_text, STR_REDIRECT));
        const int r = choose(in, buttons, labels, 3);
        uint8_t *p = craft(c);
        drop_waypoint(c);
        if (r == 0) {
            return_to_base(c);
        } else if (r == 1) {
            hold(c);
        } else {
            const int w = free_loc();
            if (w < 0)
                continue;
            uint8_t *e = loc(w);
            uint8_t *next = gs_state[GS_F_UIGLOB].data + 5 * 2;
            memset(e, 0, LOC_SIZE);
            e[0] = LOC_WAYPOINT;
            gs_put16(e + 2, (unsigned)ev->lon);
            gs_put16(e + 4, (unsigned)ev->lat);
            gs_put16(e + 0x0a, gs_le16u(next));
            gs_put16(next, gs_le16u(next) + 1u);
            p[4] = 1;
            gs_put16(p + 0x10, (unsigned)w);
        }
    }
    with_back12(false);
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

/* the original's dots from x up to `to` (0x275e0) */
static int dots_to(int x, int to, int y, uint8_t color)
{
    const int step = gs_text_width(&gs_small, ".") + 2;
    for (; x < to; x += step)
        gs_draw_text(&gs_small, x, y, color, ".");
    return x;
}

/* a label, dots up to the value's column and the value (0x43301) */
static void seen_row(int x, int to, int y, const char *label, const char *value)
{
    dots_to(x + gs_text_width(&gs_small, label), to, y, ink(0x86));
    gs_draw_text(&gs_small, x, y, ink(0x86), label);
    gs_draw_text(&gs_small, to, y, ink(0x8b), value);
}

/* a UFO seen, as the original's window (0x431d0) on BACK15, opened from
 * 112,90 (32x20) in 20 steps: its number, size, altitude, heading and
 * speed; with a hyperwave decoder's report (the UFO's 0x64 bit 0x40) a
 * longer one with its type, race, mission and zone. Centre on UFO - 5
 * secs, Cancel */
static bool ufo_seen(gs_input *in, int l, bool detected)
{
    const uint8_t *e = loc(l), *p = craft(e[1]);
    const bool decoded = p[0x64] & 0x40;
    const int alt = get16(p + 0x0c);
    const int x = decoded ? 28 : 48, to = decoded ? 115 : 130, top = decoded ? 60 : 82;
    const box centre = {48, decoded ? 144 : 128, 160, 12}, cancel = {48, decoded ? 160 : 144, 160, 12};
    char s[48];
    gs_ui_back("GEOGRAPH/BACK15.SCR");
    gs_ui_palette(decoded ? 2 : 7); /* the original's 3rd and 8th */
    if (decoded)
        gs_ui_window_open(112, 90, 32, 20, 16, 10, 224, 180, 20, 0x86 + 2);
    else
        gs_ui_window_open(112, 90, 32, 20, 24, 48, 208, 120, 20, 0x86 + 2);
    snprintf(s, sizeof(s), "%s%u", gs_str(&gs_text, STR_UFO_N), gs_le16u(e + 0x0a));
    gs_draw_text(&gs_big, x, decoded ? 20 : 56, ink(0x86), s);
    if (detected)
        gs_draw_text(&gs_small, x, decoded ? 36 : 72, ink(0x86), gs_str(&gs_text, STR_DETECTED));
    if (decoded) /* the report decoded, centred on 128 */
        gs_ui_text_center(&gs_small, 28, 200, 44, ink(0x86), gs_str(&gs_text, STR_DECODED));
    const int size = p[0] < TYPES ? get16(types + p[0] * TYPE_SIZE + 8) : 0;
    snprintf(s, sizeof(s), "%d", alt ? get16(p + 0x0e) : 0);
    const char *values[4] = {gs_str(&gs_text, STR_SIZE_0 + size),
                             gs_str(&gs_text, STR_ALTITUDE_0 + alt),
                             gs_str(&gs_text, STR_HEADING_0 + gs_ufo_heading(l)), s};
    for (int i = 0; i < 4; ++i)
        seen_row(x, to, top + i * 8, gs_str(&gs_text, STR_SIZE + i), values[i]);
    if (decoded) {
        uint8_t ids[2];
        const char *more[4];
        char type[40] = "";
        if (p[0] < TYPES && gs_org_read(0x6211a + p[0] * TYPE_SIZE, ids, 2))
            snprintf(type, sizeof(type), "%s", gs_str(&gs_text, get16(ids) - 1));
        more[0] = type;
        more[1] = gs_org_read(0x66164 + get16(p + 0x24) * 2, ids, 2) ? gs_str(&gs_text, get16(ids) - 1) : "";
        more[2] = gs_org_read(0x66226 + get16(p + 0x1c) * 2, ids, 2) ? gs_str(&gs_text, get16(ids) - 1) : "";
        more[3] = gs_org_read(0x66208 + get16(p + 0x1e) * 2, ids, 2) ? gs_str(&gs_text, get16(ids) - 1) : "";
        for (int i = 0; i < 4; ++i)
            seen_row(x, to, 96 + i * 8, gs_str(&gs_text, STR_CRAFT_TYPE + i), more[i]);
    }
    gs_ui_button(centre.x, centre.y, centre.w, centre.h, gs_str(&gs_text, STR_CENTRE_ON_UFO), 0x86);
    gs_ui_button(cancel.x, cancel.y, cancel.w, cancel.h, gs_str(&gs_text, STR_CANCEL), 0x86);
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
        return ufo_seen(in, ev->item, true);
    if (ev->kind == GS_CRAFT_EV_UFO_LOST) {
        ufo_lost(in, ev);
        return false;
    }
    char name[40];
    craft_name(ev->craft, name, sizeof(name));
    with_back12(true);
    if (ev->kind == GS_CRAFT_EV_LOW_FUEL) {
        /* as the original's 0x2ae58: 16,40,224,120 in 0x86 opened from
         * 144,90; the name and the words in 0x8b centred on 128; OK 30,120
         * and OK - 5 secs 136,120 (90x18) */
        static const box ok = {30, 120, 90, 18}, five = {136, 120, 90, 18};
        gs_ui_window_open(144, 90, 32, 20, 16, 40, 224, 120, 20, 0x86 + 2);
        gs_ui_text_center(&gs_big, 0, 256, 60, ink(0x8b), name);
        text_lines(&gs_small, 0, 256, 90, 8, ink(0x8b), gs_str(&gs_text, STR_LOW_FUEL), true);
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
