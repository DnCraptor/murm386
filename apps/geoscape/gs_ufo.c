/*
 * Native GEOSCAPE: the alien missions and the UFOs' flight, as the
 * original's GEOSCAPE.EXE does them.
 *
 * Missions (MISSIONS.DAT: 12 zones x 7 missions of wave, UFOs of the wave
 * so far, half hours to the next UFO, race): one starts in a zone drawn by
 * ZONAL.DAT's weights, the mission by the zone's ACTS.DAT weights (that
 * weight then 0, the zone's too when it was its last), its race from the
 * months played (GEOSCAPE.ORG's table). Each half hour a running mission
 * counts down and sends the UFO of its wave (8 waves of type, number, plan,
 * time: the next one in time/2 + 0..time); after its last wave it ends, an
 * alien base mission with the alien base (LOC type 4). A new game starts
 * one; its first base a research mission in its zone (5 half hours); each
 * month two, from the 13th month (less the difficulty) or once the research
 * 57 is done a retaliation in an X-COM base's zone, from the 16th a terror
 * mission. Each day an alien base
 * adds 5 activity and sends a supply ship to itself one time in 17.
 *
 * A UFO (LOC type 1, its CRAFT.DAT record: 0x14/0x16 the place it flies
 * to, 0x1C its mission, 0x1E the mission's zone, 0x20 the stage of its
 * flight plan, 0x22 the plan) follows one of 10 flight plans (GEOSCAPE.ORG):
 * each stage a place of a kind in the mission's zone, an altitude and a
 * speed in % of its type's. At the last stage it leaves (its entries freed).
 * Altitude 0 is landed: the UFO waits the plan's time (in 5-second steps)
 * and, taking off, adds to the alien activity of the country and region
 * under it (ALIEN.DAT, the month's: mission 1 30, 2 50, 5 10).
 *
 * Detection, each half hour: a UFO is seen within 200 (1/1024 of the
 * earth's radius, a chord) of a craft out of its base, within 800 of a base
 * with a hyperwave decoder, or by a base's radars: within 750 BASE 0x12's
 * chance, within 500 0x10's, in % less 15 for each size above 3 (type
 * table), less 30 landed, 20 very low, 10 low or very high; once seen it
 * stays seen while some radar has it. Newly seen it gets its number and the
 * player is told. Each UFO adds 1 to the activity there (2 landed). Every
 * 10 minutes a craft patrolling finds an alien base, 50 - 2 (distance / 20)
 * in %, and a retaliation UFO past its second stage, not landing, finds an
 * X-COM base within 80: (its facilities built / 6 + 15) in %, divided by
 * the mind shields + 1 (XBASES.DAT: the zone's base known, the next
 * retaliation UFO, a battleship, flies straight at it).
 *
 * A UFO brought down in an interception (0x17360): its mission may end and
 * start again elsewhere, and a retaliation may start in its zone or the
 * zone of the craft's base (gs_mission_after_battle).
 *
 * An infiltration's last wave (0x168f0): a country of its zone signs a pact
 * (it leaves at the month's end), 150 to the activity there, an alien base
 * built in the zone; with more countries to win the mission begins again.
 * IGLOB.DAT's counts: gs_save.c; the hyperwave decoder's window: gs_craft.c.
 */
#include "gs.h"

#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, TYPE_SIZE = 28, TYPES = 13,
    PLANS = 10, PLAN_SIZE = 52, ZONES = 12, ZONE_SIZE = 480, KINDS = 6, PLACES = 10,
    REGIONS = 34, COUNTRIES = 37, BOX_SIZE = 10,
    MONTH_SIZE = 124, COUNTRY_SLOTS = 16, REGION_SLOTS = 15,
    MISSIONS = 7, WAVES = 8, MISSION_KINDS = 8, RACE_STEPS = 5, LOCS = 50, CRAFTS = 50,
    LOC_UFO = 1, LOC_XBASE = 3, LOC_ABASE = 4,
    SUPPLY = 7, RETALIATION = 6, INFILTRATION = 3, TERROR = 5, TERROR_SHIP = 10, ALIEN_BASE = 4, RESEARCH = 0,
};

static uint8_t plans[PLANS * PLAN_SIZE];
static uint8_t zones[ZONES * ZONE_SIZE];
static uint8_t regions[REGIONS * BOX_SIZE], countries[COUNTRIES * BOX_SIZE];
static uint8_t types[TYPE_SIZE * TYPES];
static uint8_t waves[MISSION_KINDS * WAVES * 8], races[RACE_STEPS * 70];
static bool loaded;
static int difficulty;

static int16_t get16(const uint8_t *p) { return (int16_t)gs_le16(p); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }

bool gs_ufo_init(void)
{
    loaded = gs_org_ufo_tables(plans, zones, regions, countries, waves, races) &&
             gs_org_craft_types(types, sizeof(types));
    return loaded;
}

/* a place of this kind in the zone: one of its boxes (not an empty one) */
static void place(int zone, int kind, int *lon, int *lat)
{
    const uint8_t *b;
    do
        b = zones + zone * ZONE_SIZE + kind * 80 + gs_rand(PLACES - 1) * 8;
    while (get16(b) == -1);
    int x = get16(b) + gs_rand((uint16_t)get16(b + 4));
    int y = get16(b + 2) + gs_rand((uint16_t)get16(b + 6));
    if (y > 720) { /* over the pole */
        y = 1440 - y;
        x += 1440;
    }
    if (x >= 2880)
        x -= 2880;
    *lon = x;
    *lat = y;
}

bool gs_ufo_next_stage(int l)
{
    if (!loaded)
        return false;
    uint8_t *e = loc(l), *p = craft(e[1]);
    const int stage = get16(p + 0x20) + 1, plan = get16(p + 0x22);
    if (plan < 0 || plan >= PLANS || p[0] >= TYPES)
        return false;
    const uint8_t *pl = plans + plan * PLAN_SIZE;
    if (stage == get16(pl)) { /* gone */
        e[0] = 0;
        p[0] = 0xff;
        return false;
    }
    gs_put16(p + 0x20, (unsigned)stage);
    const int zone = get16(p + 0x1e), kind = get16(pl + 2 + stage * 2);
    if (zone >= 0 && zone < ZONES && kind >= 0 && kind < KINDS) {
        int lon, lat;
        place(zone, kind, &lon, &lat);
        gs_put16(p + 0x14, (unsigned)lon);
        gs_put16(p + 0x16, (unsigned)lat);
    }
    gs_put16(p + 0x0c, (unsigned)get16(pl + 0x12 + stage * 2));
    const unsigned speed = (unsigned)get16(types + p[0] * TYPE_SIZE) *
                           (unsigned)get16(pl + 0x22 + stage * 2) / 100u;
    gs_put16(p + 0x0e, speed);
    if (!get16(p + 0x0c)) {
        if (get16(p + 0x1c) == TERROR && p[0] == TERROR_SHIP) {
            /* a terror ship landed (0x165c7): a terror site for 4..10 hours */
            uint8_t *ui = gs_state[GS_F_UIGLOB].data + 2;
            gs_put16(e + 0x0a, (unsigned)get16(ui));
            gs_put16(ui, (unsigned)(get16(ui) + 1));
            e[0] = 8;
            gs_put16(e + 6, (unsigned)(gs_rand(6) + 4));
            e[0x10] &= 0xfc;
            return true;
        }
        gs_put16(e + 6, (unsigned)get16(pl + 0x32)); /* landed: its time on the ground */
        return false;
    }
    if (speed) {
        gs_put16(e + 6, 5400u / speed);
        gs_put16(e + 8, 5400u % speed);
    }
    return false;
}

/* the city of a terror site, its name's string (0x166a0; the first city's
 * when none is there, as the original) */
int gs_ufo_city(int l)
{
    if (!loaded)
        return -1;
    const uint8_t *e = loc(l);
    int name = 0x2d9;
    for (int z = 0; z < ZONES; ++z) {
        if (z == 1 || z == 2)
            continue;
        for (int c = 0; c < PLACES; ++c) {
            const uint8_t *b = zones + z * ZONE_SIZE + 3 * 80 + c * 8;
            if (get16(b) == -1)
                continue;
            if (get16(b) == get16(e + 2) && get16(b + 2) == get16(e + 4))
                return name - 1;
            ++name;
        }
    }
    return 0x2d9 - 1;
}

/* the number of the first box (from, to; a longitude range may wrap) */
static int find(const uint8_t *boxes, int n, int lon, int lat, int none)
{
    for (int i = 0; i < n; ++i) {
        const uint8_t *b = boxes + i * BOX_SIZE;
        const int x0 = get16(b), x1 = get16(b + 2);
        const bool in_lon = x0 < x1 ? lon >= x0 && lon <= x1 : lon >= x0 || lon <= x1;
        if (in_lon && lat >= get16(b + 4) && lat <= get16(b + 6))
            return get16(b + 8);
    }
    return none;
}

static void add32(uint8_t *p, int v)
{
    const uint32_t x = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
                       (uint32_t)p[3] << 24;
    gs_put32(p, x + (uint32_t)v);
}

/* the month's points of a country and a region (ALIEN.DAT, XCOM.DAT) */
static void add_points(int file, int lon, int lat, int points, int month)
{
    if (!loaded || month < 0 || month > 11)
        return;
    uint8_t *m = gs_state[file].data + month * MONTH_SIZE;
    const int c = find(countries, COUNTRIES, lon, lat, -1);
    if (c >= 0 && c < COUNTRY_SLOTS)
        add32(m + c * 4, points);
    const int r = find(regions, REGIONS, lon, lat, 0);
    if (r >= 0 && r < REGION_SLOTS)
        add32(m + COUNTRY_SLOTS * 4 + r * 4, points);
}

void gs_ufo_activity(int lon, int lat, int points, int month)
{
    add_points(GS_F_ALIEN, lon, lat, points, month);
}

void gs_xcom_score(int lon, int lat, int points, int month)
{
    add_points(GS_F_XCOM, lon, lat, points, month);
}

/* ------------------------------------------------------------- missions */

static uint8_t *mission(int zone, int m)
{
    return gs_state[GS_F_MISSIONS].data + (zone * MISSIONS + m) * 8;
}

/* wave w of mission kind m: field 0 type, 1 UFOs, 2 plan, 3 time */
static int wave(int m, int w, int field)
{
    return get16(waves + (m * WAVES + w) * 8 + field * 2);
}

static int months(void) { return get16(gs_state[GS_F_UIGLOB].data + 8); }

static int free_loc(void)
{
    for (int i = 0; i < LOCS; ++i)
        if (!loc(i)[0])
            return i;
    return -1;
}

void gs_ufo_difficulty(int d) { difficulty = d; }

int gs_difficulty(void) { return difficulty; }

void gs_mission_start(void)
{
    if (!loaded)
        return;
    uint8_t *zonal = gs_state[GS_F_ZONAL].data, *acts = gs_state[GS_F_ACTS].data;
    int total = 0;
    for (int z = 0; z < ZONES; ++z)
        total += zonal[z];
    if (!total)
        return;
    int r = gs_rand(total - 1) + 1, z = 0;
    while (z < ZONES - 1 && (r -= zonal[z]) > 0)
        ++z;
    uint8_t *a = acts + z * MISSIONS;
    int all = 0;
    for (int m = 0; m < MISSIONS; ++m)
        all += a[m];
    if (!all)
        return;
    r = gs_rand(all - 1) + 1;
    int m = 0;
    while (m < MISSIONS - 1 && (r -= a[m]) > 0)
        ++m;
    if (a[m] == all)
        zonal[z] = 0;
    a[m] = 0;
    uint8_t *rec = mission(z, m);
    int w = get16(rec);
    if (w == -1) {
        w = 0;
        gs_put16(rec, 0);
    }
    const int t = (uint16_t)wave(m, w, 3);
    gs_put16(rec + 4, (unsigned)(gs_rand(t) + t / 2));
    const int n = months();
    const int step = n >= 9 ? 4 : n >= 6 ? 3 : n >= 3 ? 2 : n >= 1 ? 1 : 0;
    gs_put16(rec + 6, races[step * 70 + m * 10 + gs_rand(9)]);
}

/* a mission's start with its first UFO in 5 half hours */
static void start_now(int zone, int m, int race)
{
    uint8_t *rec = mission(zone, m);
    gs_put16(rec, 0);
    gs_put16(rec + 2, 0);
    gs_put16(rec + 4, 5);
    gs_put16(rec + 6, (unsigned)race);
}

static int region_of(int lon, int lat) { return find(regions, REGIONS, lon, lat, 0); }

void gs_mission_first_base(int lon, int lat)
{
    if (!loaded)
        return;
    const int z = region_of(lon, lat);
    if (z >= 0 && z < ZONES)
        start_now(z, RESEARCH, 0);
}

/* a UFO of wave w of mission m from zone; a supply ship to LOC entry to */
static void new_ufo(int zone, int m, int w, int to)
{
    const int l = free_loc();
    if (l < 0)
        return;
    int c = 0;
    while (c < CRAFTS && craft(c)[0] != 0xff)
        ++c;
    if (c == CRAFTS)
        return;
    uint8_t *e = loc(l), *p = craft(c), *xb = gs_state[GS_F_XBASES].data + zone * 4;
    e[0] = LOC_UFO;
    e[1] = (uint8_t)c;
    gs_put16(e + 6, 1);
    gs_put16(e + 8, 0);
    gs_put16(e + 0x0a, 0);
    e[0x0e] = 0;
    e[0x10] = (uint8_t)((e[0x10] | 3) & ~4);
    const bool base_known = m == RETALIATION && get16(xb);
    p[0] = (uint8_t)(base_known ? 11 : wave(m, w, 0));
    gs_put16(p + 0x0a, 0);
    const int plan = wave(m, w, 2);
    if (plan < 0 || plan >= PLANS || p[0] >= TYPES) {
        e[0] = 0;
        p[0] = 0xff;
        return;
    }
    const uint8_t *pl = plans + plan * PLAN_SIZE;
    gs_put16(p + 0x0c, (unsigned)get16(pl + 0x12));
    gs_put16(p + 0x0e, (unsigned)get16(types + p[0] * TYPE_SIZE) * (unsigned)get16(pl + 0x22) / 100u);
    p[4] = 2;
    gs_put16(p + 0x10, 0xffff);
    int lon, lat;
    place(zone, get16(pl + 2), &lon, &lat);
    gs_put16(e + 2, (unsigned)lon);
    gs_put16(e + 4, (unsigned)lat);
    place(zone, get16(pl + 4), &lon, &lat);
    if (base_known) { /* straight at the X-COM base the aliens know */
        p[4] = 1;
        gs_put16(p + 0x10, (unsigned)get16(xb + 2));
        gs_put16(mission(zone, m), 0xffff);
    } else {
        gs_put16(p + 0x14, (unsigned)lon);
        gs_put16(p + 0x16, (unsigned)lat);
    }
    gs_put16(p + 0x18, 0);
    gs_put16(p + 0x1a, 0);
    gs_put16(p + 0x1c, (unsigned)m);
    gs_put16(p + 0x1e, (unsigned)zone);
    gs_put16(p + 0x22, (unsigned)plan);
    gs_put16(p + 0x20, 0);
    p[0x64] &= (uint8_t)~3;
    gs_put16(p + 0x24, m < MISSIONS ? (unsigned)get16(mission(zone, m) + 6) : 0u);
    if (m == SUPPLY && to >= 0) {
        gs_put16(p + 0x14, (unsigned)get16(loc(to) + 2));
        gs_put16(p + 0x16, (unsigned)get16(loc(to) + 4));
        gs_put16(p + 0x24, loc(to)[1]);
    }
}

/* an alien base mission done: the base, at a place of its kind 4 */
static void build_alien_base(int zone, int race, int month)
{
    const int l = free_loc();
    if (l < 0)
        return;
    uint8_t *e = loc(l), *ui = gs_state[GS_F_UIGLOB].data;
    e[0] = LOC_ABASE;
    e[0x10] = (uint8_t)((e[0x10] | 1) & ~2);
    e[1] = (uint8_t)race;
    int lon, lat;
    place(zone, 4, &lon, &lat);
    gs_put16(e + 2, (unsigned)lon);
    gs_put16(e + 4, (unsigned)lat);
    gs_put16(e + 0x0a, gs_le16u(ui + 4));
    gs_put16(ui + 4, gs_le16u(ui + 4) + 1u);
    gs_ufo_activity(lon, lat, 50, month);
}

/* an infiltration's last wave sent (0x168f0): a country of the zone signs
 * a pact (DIPLOM.DAT 0x1E; it leaves at the month's end): the first of the
 * zone's list still a member, the mission then begun again for the next
 * one; the list's last one signs anyhow and the mission ends. 150 to the
 * aliens' activity of that country and of the zone, this month. Zones 1, 2
 * and 11 have no country to win. */
static void infiltrated(int z, uint8_t *rec, int month)
{
    static const int8_t order[ZONES][6] = {
        {0, 15, -1}, {-1}, {-1}, {10, -1}, {2, 3, 4, 5, 6, -1}, {12, 14, -1},
        {13, -1}, {9, -1}, {7, 8, -1}, {1, -1}, {11, -1}, {-1},
    };
    int k = 0;
    if (order[z][0] < 0)
        return;
    while (order[z][k + 1] >= 0 &&
           !get16(gs_state[GS_F_DIPLOM].data + order[z][k] * 36 + 2))
        ++k;
    const int c = order[z][k];
    gs_put16(gs_state[GS_F_DIPLOM].data + c * 36 + 0x1e, 1);
    if (order[z][k + 1] >= 0) { /* begun again from its first wave */
        const int t = (uint16_t)wave(INFILTRATION, 0, 3);
        gs_put16(rec, 0);
        gs_put16(rec + 4, (unsigned)(gs_rand(t) + t / 2));
    }
    uint8_t *row = gs_state[GS_F_ALIEN].data + month * 124;
    gs_put32(row + c * 4, (uint32_t)(gs_le32(row + c * 4) + 150));
    gs_put32(row + (16 + z) * 4, (uint32_t)(gs_le32(row + (16 + z) * 4) + 150));
}

void gs_missions_half_hour(int month)
{
    if (!loaded)
        return;
    for (int z = 0; z < ZONES; ++z)
        for (int m = 0; m < MISSIONS; ++m) {
            uint8_t *rec = mission(z, m);
            const int w = get16(rec);
            if (w == -1)
                continue;
            const int16_t left = (int16_t)(get16(rec + 4) - 1);
            gs_put16(rec + 4, (uint16_t)left);
            if (left)
                continue;
            const int t = (uint16_t)wave(m, w, 3);
            gs_put16(rec + 4, (unsigned)(gs_rand(t) + t / 2));
            new_ufo(z, m, w, -1);
            gs_put16(rec + 2, gs_le16u(rec + 2) + 1u);
            if (get16(rec + 2) != wave(m, w, 1))
                continue;
            const int next = get16(rec) + 1;
            gs_put16(rec, (unsigned)next);
            gs_put16(rec + 2, 0);
            if (next == WAVES || wave(m, next, 1) == -1) { /* the last wave sent */
                gs_put16(rec, 0xffff);
                gs_put16(rec + 4, 0);
                if (m == INFILTRATION)
                    infiltrated(z, rec, month);
                if (m == ALIEN_BASE || m == INFILTRATION) /* its base too (0x16ed8) */
                    build_alien_base(z, get16(rec + 6), month);
            }
        }
}

void gs_missions_day(int month)
{
    if (!loaded)
        return;
    for (int l = 0; l < LOCS; ++l) {
        if (loc(l)[0] != LOC_ABASE)
            continue;
        const int lon = get16(loc(l) + 2), lat = get16(loc(l) + 4);
        gs_ufo_activity(lon, lat, 5, month);
        if (gs_rand(100) < 6)
            new_ufo(region_of(lon, lat), SUPPLY, 0, l);
    }
}

void gs_missions_month(int month, int year)
{
    if (!loaded)
        return;
    const int n = months();
    if (!n)
        gs_mission_start();
    if (year != 1999 || month != 0) {
        gs_mission_start();
        gs_mission_start();
    }
    /* a retaliation in the zone of an X-COM base: in its month, or once the
       research 57 is done */
    if (n >= 13 - difficulty || (gs_state[GS_F_RESEARCH].data[57 * 22 + 0x0a] & 1))
        for (int l = 0; l < LOCS; ++l) {
            if (loc(l)[0] != LOC_XBASE)
                continue;
            const int z = region_of(get16(loc(l) + 2), get16(loc(l) + 4));
            if (z >= 0 && z < ZONES && get16(mission(z, RETALIATION)) == -1) {
                start_now(z, RETALIATION, gs_rand(4));
                break;
            }
        }
    if (n >= 16 - difficulty) /* a terror mission, not in zones 1 and 2 */
        for (int i = 0; i < 40; ++i) {
            const int z = gs_rand(10);
            if (z == 1 || z == 2)
                continue;
            if (get16(mission(z, TERROR)) == -1) {
                start_now(z, TERROR, gs_rand(4));
                break;
            }
        }
    gs_put16(gs_state[GS_F_UIGLOB].data + 8, (unsigned)(n + 1));
}

/* ------------------------------------------------------------ detection */

static unsigned isqrt(unsigned v)
{
    unsigned r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* a point on the sphere of radius 1024, as the original's */
static void vec(int lon, int lat, int v[3])
{
    int c, s;
    if (lat >= 0) {
        c = gs_cos[lat];
        s = gs_sin[lat];
    } else {
        c = gs_sin[720 + lat];
        s = -gs_sin[-lat];
    }
    v[0] = (int16_t)((c * gs_sin[lon]) >> 10);
    v[1] = s;
    v[2] = (int16_t)((c * gs_cos[lon]) >> 10);
}

/* the chord between two places, in 1/1024 of the radius */
static int dist(const uint8_t *a, const uint8_t *b)
{
    int u[3], v[3];
    vec(get16(a + 2), get16(a + 4), u);
    vec(get16(b + 2), get16(b + 4), v);
    const int dx = u[0] - v[0], dy = u[1] - v[1], dz = u[2] - v[2];
    return (int)isqrt((unsigned)(dx * dx + dy * dy + dz * dz));
}

static bool radars_see(const uint8_t *u, int bonus, bool seen, bool *hyper)
{
    bool found = false;
    for (int l = 0; l < LOCS; ++l) {
        const uint8_t *e = loc(l);
        if (e[0] == 2 && !found && e[1] < CRAFTS && !(craft(e[1])[0x64] & 1) && dist(u, e) < 200)
            found = true;
        if (e[0] != LOC_XBASE || e[1] >= 8)
            continue;
        const uint8_t *b = gs_state[GS_F_BASE].data + e[1] * 292;
        if (get16(b + 0x14) && dist(u, e) < 800) {
            *hyper = true;
            return true;
        }
        if (found)
            continue;
        const int d = dist(u, e);
        int chance = 0;
        if (d < 750)
            chance = get16(b + 0x12);
        if (d < 500)
            chance = get16(b + 0x10);
        if (!chance)
            continue;
        if (seen || gs_rand(100) < chance * (bonus + 100) / 100)
            found = true;
    }
    return found;
}

int gs_ufo_detect(int month, int *seen, int max, int *lost, int *nlost)
{
    *nlost = 0;
    if (!loaded)
        return 0;
    int n = 0;
    for (int l = 0; l < LOCS; ++l) {
        uint8_t *e = loc(l);
        if (e[0] != LOC_UFO || e[1] >= CRAFTS)
            continue;
        uint8_t *p = craft(e[1]);
        const int alt = get16(p + 0x0c);
        int bonus = p[0] < TYPES ? (3 - get16(types + p[0] * TYPE_SIZE + 8)) * 15 : 0;
        if (alt == 0)
            bonus = -30;
        if (alt == 1)
            bonus -= 20;
        if (alt == 2 || alt == 4)
            bonus -= 10;
        bool hyper = false;
        if (radars_see(e, bonus, !(e[0x10] & 1), &hyper)) {
            if (e[0x10] & 1) { /* newly seen */
                e[0x10] &= (uint8_t)~1;
                p[0x64] = (uint8_t)((p[0x64] & ~0x40) | (hyper ? 0x40 : 0));
                bool tell = e[0x10] & 4;
                if (!gs_le16u(e + 0x0a)) {
                    uint8_t *ui = gs_state[GS_F_UIGLOB].data;
                    gs_put16(e + 0x0a, gs_le16u(ui));
                    gs_put16(ui, gs_le16u(ui) + 1u);
                    tell = true;
                }
                if (tell && n < max)
                    seen[n++] = l;
            }
        } else if (!(e[0x10] & 1)) { /* lost */
            if (*nlost < max)
                lost[(*nlost)++] = l;
            e[0x10] |= 1;
        }
        gs_ufo_activity(get16(e + 2), get16(e + 4), alt ? 1 : 2, month);
    }
    return n;
}

/* every 10 minutes, a retaliation UFO's search for an X-COM base (0x42cf0) */
void gs_ufo_find_xbases(void)
{
    if (!loaded)
        return;
    for (int l = 0; l < LOCS; ++l) {
        const uint8_t *e = loc(l);
        if (e[0] != LOC_UFO || e[1] >= CRAFTS)
            continue;
        const uint8_t *p = craft(e[1]);
        const int stage = get16(p + 0x20), plan = get16(p + 0x22);
        if (get16(p + 0x1c) != RETALIATION || stage <= 1 || plan < 0 || plan >= PLANS ||
            get16(plans + plan * PLAN_SIZE + 2 + stage * 2) == 5)
            continue;
        for (int x = 0; x < LOCS; ++x) {
            const uint8_t *k = loc(x);
            if (k[0] != LOC_XBASE || k[1] >= 8 || dist(e, k) >= 80)
                continue;
            const uint8_t *b = gs_state[GS_F_BASE].data + k[1] * 292;
            int built = 0, shields = 0;
            for (int i = 0; i < 36; ++i)
                if (b[0x16 + i] != 0xff && !b[0x3a + i]) {
                    ++built;
                    shields += b[0x16 + i] == 13;
                }
            int chance = built / 6 + 15;
            if (shields)
                chance /= shields + 1;
            if (gs_rand(100) < chance) {
                const int z = get16(p + 0x1e);
                if (z >= 0 && z < ZONES) {
                    uint8_t *xb = gs_state[GS_F_XBASES].data + z * 4;
                    gs_put16(xb, 1);
                    gs_put16(xb + 2, (unsigned)x);
                }
                break;
            }
        }
    }
}

int gs_ufo_country(int lon, int lat)
{
    return loaded ? find(countries, COUNTRIES, lon, lat, -1) : -1;
}

int gs_ufo_zone(int lon, int lat)
{
    return loaded ? region_of(lon, lat) : -1;
}

void gs_ufo_find_bases(void)
{
    if (!loaded)
        return;
    for (int c = 0; c < LOCS; ++c) {
        const uint8_t *e = loc(c);
        if (e[0] != 2 || e[1] >= CRAFTS)
            continue;
        const uint8_t *p = craft(e[1]);
        if ((p[0x64] & 1) || p[4])
            continue;
        for (int l = 0; l < LOCS; ++l) {
            uint8_t *b = loc(l);
            if (b[0] != LOC_ABASE || !(b[0x10] & 1))
                continue;
            const int chance = 50 - dist(e, b) / 20 * 2;
            if (chance > 0 && gs_rand(100) < chance) {
                b[0x10] &= (uint8_t)~1;
                break;
            }
        }
    }
}

/* the UFO's heading to its place: 0 north .. 7 north-west, as the original
 * reckons it (latitude grows southwards) */
int gs_ufo_heading(int l)
{
    const uint8_t *e = loc(l), *p = craft(e[1]);
    int dx = (int16_t)(get16(p + 0x14) - get16(e + 2));
    if (dx < 0)
        dx += 2880;
    int dy = (int16_t)(get16(e + 4) - get16(p + 0x16));
    const bool north = dy > 0;
    if (!north)
        dy = -dy;
    const bool east = dx < 1440;
    int across = dx - (east ? 720 : 2160);
    if (across < 0)
        across = -across;
    across = 720 - across;
    if (dy > across * 2)
        return north ? 0 : 4;
    if (across > dy * 2)
        return east ? 2 : 6;
    return north ? (east ? 1 : 7) : (east ? 3 : 5);
}

int gs_loc_kind(int l)
{
    return l >= 0 && l < LOCS ? loc(l)[0] : 0;
}

void gs_loc_pos(int l, int *lon, int *lat)
{
    *lon = get16(loc(l) + 2);
    *lat = get16(loc(l) + 4);
}

int gs_loc_craft(int l)
{
    return l >= 0 && l < LOCS && loc(l)[0] == 2 && loc(l)[1] < CRAFTS ? loc(l)[1] : -1;
}

bool gs_loc_is_ufo(int l) { return l >= 0 && l < LOCS && loc(l)[0] == LOC_UFO; }

/* a UFO brought down (0x17360): its mission may end (40% and 4% a
 * difficulty step it goes on), then half the times starts again in another
 * zone; and the aliens may answer it (4% and 4% a difficulty step) with a
 * retaliation, in the UFO's zone (50% less 6% a step) or else in the zone of
 * the craft's base, unless one runs there */
void gs_mission_after_battle(const uint8_t *u, const uint8_t *craft_rec)
{
    if (!loaded)
        return;
    const int m = get16(u + 0x1c), z = get16(u + 0x1e);
    if (m < 0 || m >= MISSIONS || z < 0 || z >= ZONES)
        return;
    if (gs_rand(100) > 40 + difficulty * 4 && m != RETALIATION) {
        gs_put16(mission(z, m), 0xffff);
        if (gs_rand(100) > 50)
            for (int i = 0; i < 30; ++i) {
                const int z2 = gs_rand(11);
                if (!gs_state[GS_F_ACTS].data[z2 * MISSIONS + m] || get16(mission(z2, m)) != -1)
                    continue;
                uint8_t *rec = mission(z2, m);
                gs_put16(rec, 0);
                gs_put16(rec + 2, 0);
                gs_put16(rec + 4, (unsigned)wave(m, 0, 3));
                gs_put16(rec + 6, (unsigned)get16(u + 0x24));
                break;
            }
    }
    if (gs_rand(100) <= 96 - difficulty * 4)
        return;
    int zone = z;
    if (gs_rand(100) > 50 - difficulty * 6 && craft_rec) {
        const int b = get16(craft_rec + 0x1a);
        zone = b >= 0 && b < LOCS ? region_of(get16(loc(b) + 2), get16(loc(b) + 4)) : -1;
    }
    if (zone < 0 || zone >= ZONES || get16(mission(zone, RETALIATION)) != -1)
        return;
    uint8_t *rec = mission(zone, RETALIATION);
    gs_put16(rec, 0);
    gs_put16(rec + 2, 0);
    gs_put16(rec + 4, (unsigned)wave(RETALIATION, 0, 3));
    gs_put16(rec + 6, (unsigned)get16(u + 0x24));
}
