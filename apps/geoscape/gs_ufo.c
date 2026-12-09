/*
 * Native GEOSCAPE: the UFOs' flight, as the original's GEOSCAPE.EXE does it.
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
 * Not yet: a craft following a UFO told it is lost (the original asks for
 * its orders), a mission 5 battleship building its alien base on landing.
 */
#include "gs.h"

#include <string.h>

enum {
    LOC_SIZE = 20, CRAFT_SIZE = 104, TYPE_SIZE = 28, TYPES = 13,
    PLANS = 10, PLAN_SIZE = 52, ZONES = 12, ZONE_SIZE = 480, KINDS = 6, PLACES = 10,
    REGIONS = 34, COUNTRIES = 37, BOX_SIZE = 10,
    MONTH_SIZE = 124, COUNTRY_SLOTS = 16, REGION_SLOTS = 15,
};

static uint8_t plans[PLANS * PLAN_SIZE];
static uint8_t zones[ZONES * ZONE_SIZE];
static uint8_t regions[REGIONS * BOX_SIZE], countries[COUNTRIES * BOX_SIZE];
static uint8_t types[TYPE_SIZE * TYPES];
static bool loaded;

static int16_t get16(const uint8_t *p) { return (int16_t)gs_le16(p); }
static uint8_t *loc(int i) { return gs_state[GS_F_LOC].data + i * LOC_SIZE; }
static uint8_t *craft(int i) { return gs_state[GS_F_CRAFT].data + i * CRAFT_SIZE; }

bool gs_ufo_init(void)
{
    loaded = gs_org_ufo_tables(plans, zones, regions, countries) &&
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

void gs_ufo_next_stage(int l)
{
    if (!loaded)
        return;
    uint8_t *e = loc(l), *p = craft(e[1]);
    const int stage = get16(p + 0x20) + 1, plan = get16(p + 0x22);
    if (plan < 0 || plan >= PLANS || p[0] >= TYPES)
        return;
    const uint8_t *pl = plans + plan * PLAN_SIZE;
    if (stage == get16(pl)) { /* gone */
        e[0] = 0;
        p[0] = 0xff;
        return;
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
    if (!get16(p + 0x0c)) { /* landing: its time on the ground */
        gs_put16(e + 6, (unsigned)get16(pl + 0x32));
        return;
    }
    if (speed) {
        gs_put16(e + 6, 5400u / speed);
        gs_put16(e + 8, 5400u % speed);
    }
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

void gs_ufo_activity(int lon, int lat, int points, int month)
{
    if (!loaded || month < 0 || month > 11)
        return;
    uint8_t *m = gs_state[GS_F_ALIEN].data + month * MONTH_SIZE;
    const int c = find(countries, COUNTRIES, lon, lat, -1);
    if (c >= 0 && c < COUNTRY_SLOTS)
        add32(m + c * 4, points);
    const int r = find(regions, REGIONS, lon, lat, 0);
    if (r >= 0 && r < REGION_SLOTS)
        add32(m + COUNTRY_SLOTS * 4 + r * 4, points);
}
