/*
 * Native GEOSCAPE: a new game, the state the original starts from.
 *
 * The original builds it in code, with its fixed tables kept inside its own
 * executable. Those tables are read here from that executable, kept beside
 * this one as UFOEXE/GEOSCAPE.ORG; none of the game's data is in this
 * repository. Its layout (the file offsets below) is known for the Russian
 * release (414419 bytes); another release is refused until it is added.
 *
 * Before the first base (gs_new_game): the tables RESEARCH, PRODUCT, FACIL,
 * PURCHASE, UP, ZONAL, ACTS, DIPLOM; the empty-slot marks (a craft 0xFF, a
 * soldier's rank 0xFFFF, a base's 0x120 bit 0, a mission 0xFFFF); 1 January
 * 1999, a Friday, noon.
 * The first base (gs_new_base): the base from the original's template with
 * its name, a Skyranger and two Interceptors (Stingray 6, cannon 200) with
 * their LOC entries, eight soldiers in the Skyranger, the countries' first
 * funding and the money: the funding less the crafts' and the soldiers'
 * monthly costs (1 860 000).
 *
 * The soldiers as the original makes them: a nationality (6), a first name
 * of its 20 (15 men, 5 women), a surname of its 20, drawn again (10 times
 * at most) while the name is taken; TU 50+0..10, health 25+0..15, stamina
 * 40+0..30, reactions 30+0..30, strength 20+0..20, firing 40+0..30, throwing
 * 50+0..30, melee 20+0..20, psi strength 0..100, bravery 5+0..5, look 0..3.
 *
 * The countries' first funding as the original's: each one's base plus up
 * to as much again, all then moved by a 16th of what the total lacks to
 * 6000 (thousand). A new game starts an alien mission, the first base a
 * research mission in its zone (gs_ufo.c). Not as in the original: the
 * random numbers.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* where the original keeps what a new game needs (file offsets) */
typedef struct {
    long size;
    long research, product, facil, purchase, up, zonal, acts, diplom;
    long base, craft_items, craft_types, surnames, first_names;
    long craft_weapons, item_kinds, item_names[4];
    long ufo_plans, ufo_zones, regions, countries, ufo_waves, races;
    long types, ufo_shapes, shot_shapes, dogfight_numbers, dogfight_messages;
} org_layout;

static const org_layout layouts[] = {
    {414419, 0x5b4f4, 0x5bd34, 0x5bfac, 0x5c0bc, 0x5ee18, 0x5f4f8, 0x5f504, 0x5e260,
     0x60434, 0x60558, 0x5b324, 0x5f964, 0x5ff04,
     0x5b486, 0x5e4a0, {0x5f3ee, 0x5f3d0, 0x5f418, 0x5f2e8},
     0x5c9d8, 0x5cbe0, 0x61720, 0x61874, 0x5c7d8, 0x5f7b8,
     0x5b31a, 0x60660, 0x60ba8, 0x60bf0, 0x60c1c},
};

#define ORG_PATH "UFOEXE/GEOSCAPE.ORG"
enum {
    BASE_SIZE = 292, CRAFT_SIZE = 104, LOC_SIZE = 20, SOLDIER_SIZE = 68,
    DIPLOM_SIZE = 36, COUNTRIES = 16, CRAFT_TYPE_SIZE = 28, CRAFT_ITEMS = 55,
    NATIONS = 6, NAMES = 20, WOMEN_FROM = 15, FIRST_NAME = 11, SURNAME = 12,
    SOLDIERS = 250, START_SOLDIERS = 8, CRAFTS = 50, BASES = 8,
    SKYRANGER = 0, INTERCEPTOR = 3, STINGRAY = 0, CANNON = 2,
    TOTAL_FUNDING = 6000, START_COSTS = 1860000,
};

static uint32_t rng;

/* 0..n, as the original's random numbers are (not its generator) */
int gs_rand(int n)
{
    if (!rng)
        rng = plat_ms() * 2654435761u | 1u;
    if (n < 0)
        return 0;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (int)(rng % (uint32_t)(n + 1));
}

static FILE *org_open(const org_layout **layout)
{
    FILE *f = fopen(ORG_PATH, "rb");
    if (!f) {
        puts("GEOSCAPE: a new game needs the original GEOSCAPE.EXE as " ORG_PATH ".");
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    for (size_t i = 0; i < sizeof(layouts) / sizeof(layouts[0]); ++i)
        if (layouts[i].size == size) {
            *layout = &layouts[i];
            return f;
        }
    printf("GEOSCAPE: " ORG_PATH " is of a release not known (%ld bytes).\n", size);
    fclose(f);
    return NULL;
}

static bool org_read(FILE *f, long offset, void *dst, size_t len)
{
    return fseek(f, offset, SEEK_SET) == 0 && fread(dst, 1, len, f) == len;
}

static uint8_t *file(int i) { return gs_state[i].data; }

bool gs_org_craft_types(uint8_t *dst, size_t size)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    /* craft_types points at the records' fuel, 4 bytes in */
    const bool ok = org_read(f, l->craft_types - 4, dst, size);
    fclose(f);
    return ok;
}

/* the original's data at its linear address (its data object less 0x6e00) */
bool gs_org_read(long linear, void *dst, size_t len)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    const bool ok = org_read(f, linear - 0x6e00, dst, len);
    fclose(f);
    return ok;
}

bool gs_org_craft_weapons(uint8_t *dst, size_t size)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    const bool ok = org_read(f, l->craft_weapons, dst, size);
    fclose(f);
    return ok;
}

bool gs_org_ufo_tables(uint8_t *plans, uint8_t *zones, uint8_t *regions, uint8_t *countries,
                       uint8_t *waves, uint8_t *races)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    const bool ok = org_read(f, l->ufo_plans, plans, 10 * 52) &&
                    org_read(f, l->ufo_zones, zones, 12 * 480) &&
                    org_read(f, l->regions, regions, 34 * 10) &&
                    org_read(f, l->countries, countries, 37 * 10) &&
                    org_read(f, l->ufo_waves, waves, 8 * 64) &&
                    org_read(f, l->races, races, 5 * 70);
    fclose(f);
    return ok;
}

bool gs_org_dogfight(uint8_t *types, uint8_t *weapons, uint8_t *ufos, uint8_t *shots,
                     int16_t *numbers, int16_t *messages)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    uint8_t n[27 * 2], m[14 * 2];
    const bool ok = org_read(f, l->types, types, 13 * 28) &&
                    org_read(f, l->craft_weapons, weapons, 6 * 18) &&
                    org_read(f, l->ufo_shapes, ufos, 9 * 169) &&
                    org_read(f, l->shot_shapes, shots, 6 * 18) &&
                    org_read(f, l->dogfight_numbers, n, sizeof(n)) &&
                    org_read(f, l->dogfight_messages, m, sizeof(m));
    fclose(f);
    for (int i = 0; ok && i < 27; ++i)
        numbers[i] = (int16_t)gs_le16u(n + i * 2);
    for (int i = 0; ok && i < 14; ++i)
        messages[i] = (int16_t)gs_le16u(m + i * 2);
    return ok;
}

/* an item's name in ENGLISH.DAT, as the original finds it: by the item's
 * kind (kinds 0-1, 2, 3-6, 7 and up have a table each), -1 if unknown */
int gs_org_item_name(int item)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return -1;
    uint8_t kind = 0, id[2] = {0, 0};
    int r = -1;
    if (org_read(f, l->item_kinds + item, &kind, 1)) {
        const int t = kind < 2 ? 0 : kind == 2 ? 1 : kind < 7 ? 2 : 3;
        if (org_read(f, l->item_names[t] + item * 2, id, 2))
            r = (int)gs_le16u(id) - 1; /* the original counts its strings from 1 */
    }
    fclose(f);
    return r;
}

bool gs_new_game(void)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    rng = plat_ms() * 2654435761u | 1u;
    bool ok = gs_state_blank();
    static const struct { int file; size_t ofs; } tables[] = {
        {GS_F_RESEARCH, offsetof(org_layout, research)},
        {GS_F_PRODUCT, offsetof(org_layout, product)},
        {GS_F_FACIL, offsetof(org_layout, facil)},
        {GS_F_PURCHASE, offsetof(org_layout, purchase)},
        {GS_F_UP, offsetof(org_layout, up)},
        {GS_F_ZONAL, offsetof(org_layout, zonal)},
        {GS_F_ACTS, offsetof(org_layout, acts)},
        {GS_F_DIPLOM, offsetof(org_layout, diplom)},
    };
    for (size_t i = 0; ok && i < sizeof(tables) / sizeof(tables[0]); ++i) {
        const long at = *(const long *)((const char *)l + tables[i].ofs);
        ok = org_read(f, at, file(tables[i].file), gs_state[tables[i].file].size);
    }
    fclose(f);
    if (!ok) {
        puts("GEOSCAPE: " ORG_PATH " cannot be read.");
        return false;
    }

    for (int i = 0; i < CRAFTS; ++i)
        file(GS_F_CRAFT)[i * CRAFT_SIZE] = 0xff;
    for (int i = 0; i < SOLDIERS; ++i)
        gs_put16(file(GS_F_SOLDIER) + i * SOLDIER_SIZE, 0xffff);
    for (int i = 0; i < BASES; ++i)
        file(GS_F_BASE)[i * BASE_SIZE + 0x120] = 1; /* not built */
    for (uint32_t i = 0; i < gs_state[GS_F_MISSIONS].size; i += 8)
        gs_put16(file(GS_F_MISSIONS) + i, 0xffff);
    for (int i = 0; i < 4; ++i)
        file(GS_F_INTER)[i * 142] = 1;
    /* the next number of each kind of marker (UFO, terror site, alien base),
     * a count the original keeps 0 here, the months played (0 until the
     * new game's mission starts), then the waypoint's, Skyranger's,
     * Lightning's, Avenger's, Interceptor's, Firestorm's numbers */
    static const uint8_t ids[11] = {1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1};
    for (int i = 0; i < 11; ++i)
        gs_put16(file(GS_F_UIGLOB) + i * 2, ids[i]);
    file(GS_F_SAVEINFO)[0] = 1;

    const gs_time start = {1999, 0, 1, 5, 12, 0, 0};
    gs_state_set_time(&start);
    gs_missions_month(0, 1999); /* as the original: one mission, 1 month played */
    return true;
}

static int add_loc(int type, int dat, int lon, int lat, int id)
{
    for (int i = 0; i < 50; ++i) {
        uint8_t *e = file(GS_F_LOC) + i * LOC_SIZE;
        if (e[0])
            continue;
        memset(e, 0, LOC_SIZE);
        e[0] = (uint8_t)type;
        e[1] = (uint8_t)dat;
        gs_put16(e + 2, (unsigned)lon);
        gs_put16(e + 4, (unsigned)lat);
        gs_put16(e + 0x0a, (unsigned)id);
        return i;
    }
    return -1;
}

/* the next number of a kind of craft (UIGLOB) */
static int next_id(int type)
{
    uint8_t *p = file(GS_F_UIGLOB) + (6 + type) * 2;
    const int id = (int)gs_le16u(p);
    gs_put16(p, (unsigned)id + 1);
    return id;
}

static int add_craft(int type, int fuel, int base_loc, int lon, int lat)
{
    for (int i = 0; i < CRAFTS; ++i) {
        uint8_t *c = file(GS_F_CRAFT) + i * CRAFT_SIZE;
        if (c[0] != 0xff)
            continue;
        memset(c, 0, CRAFT_SIZE);
        c[0] = (uint8_t)type;
        c[1] = c[5] = 0xff; /* no weapons */
        gs_put16(c + 0x08, 0xffff);
        gs_put16(c + 0x10, 0xffff); /* no destination */
        gs_put16(c + 0x12, 0xffff);
        gs_put16(c + 0x18, (unsigned)fuel);
        gs_put16(c + 0x1a, (unsigned)base_loc);
        gs_put32(c + 0x64, 1);
        if (add_loc(2, i, lon, lat, next_id(type)) < 0)
            return -1;
        return i;
    }
    return -1;
}

static bool name_taken(const char *name)
{
    for (int i = 0; i < SOLDIERS; ++i) {
        const uint8_t *s = file(GS_F_SOLDIER) + i * SOLDIER_SIZE;
        if (gs_le16u(s) != 0xffff && !strncmp((const char *)s + 0x10, name, 25))
            return true;
    }
    return false;
}

static int add_soldier(const char *first_names, const char *surnames, int base_loc,
                       int craft_loc)
{
    for (int i = 0; i < SOLDIERS; ++i) {
        uint8_t *s = file(GS_F_SOLDIER) + i * SOLDIER_SIZE;
        if (gs_le16u(s) != 0xffff)
            continue;
        char name[26];
        int first = 0;
        for (int tries = 0; tries < 10; ++tries) {
            const int nation = gs_rand(NATIONS - 1) * NAMES;
            first = gs_rand(NAMES - 1);
            snprintf(name, sizeof(name), "%.*s %.*s", FIRST_NAME - 1,
                     first_names + (nation + first) * FIRST_NAME, SURNAME - 1,
                     surnames + (nation + gs_rand(NAMES - 1)) * SURNAME);
            if (!name_taken(name))
                break;
        }
        memset(s, 0, SOLDIER_SIZE);
        gs_put16(s + 0x02, (unsigned)base_loc);
        gs_put16(s + 0x04, (unsigned)craft_loc);
        gs_put16(s + 0x06, 0xffff);
        gs_put16(s + 0x0e, 30); /* its value */
        memcpy(s + 0x10, name, strlen(name));
        s[0x2a] = (uint8_t)(50 + gs_rand(10));
        s[0x2b] = (uint8_t)(25 + gs_rand(15));
        s[0x2c] = (uint8_t)(40 + gs_rand(30));
        s[0x2d] = (uint8_t)(30 + gs_rand(30));
        s[0x2e] = (uint8_t)(20 + gs_rand(20));
        s[0x2f] = (uint8_t)(40 + gs_rand(30));
        s[0x30] = (uint8_t)(50 + gs_rand(30));
        s[0x31] = (uint8_t)(20 + gs_rand(20));
        s[0x32] = (uint8_t)gs_rand(100);
        s[0x34] = (uint8_t)(5 + gs_rand(5));
        s[0x42] = first >= WOMEN_FROM;
        s[0x43] = (uint8_t)gs_rand(3);
        return i;
    }
    return -1;
}

/* a soldier hired (0x1cc20): its name and abilities as for the first
 * base's, on its way (no base, no craft); its index, -1 when all are used */
int gs_new_soldier(void)
{
    char *names = malloc((size_t)NATIONS * NAMES * (FIRST_NAME + SURNAME));
    if (!names)
        return -1;
    char *first_names = names, *surnames = names + NATIONS * NAMES * FIRST_NAME;
    int i = -1;
    if (gs_org_read(0x66d04, first_names, (size_t)NATIONS * NAMES * FIRST_NAME) &&
        gs_org_read(0x66764, surnames, (size_t)NATIONS * NAMES * SURNAME))
        i = add_soldier(first_names, surnames, 0xffff, 0xffff);
    free(names);
    return i;
}

/* each country's funding for its first month, as the original makes it:
 * its base plus up to as much again, then all moved by the same amount
 * (a 16th of what the total lacks to TOTAL_FUNDING, towards zero) */
static int32_t first_funding(void)
{
    int raw[COUNTRIES], total = 0;
    for (int i = 0; i < COUNTRIES; ++i) {
        const int base = (int16_t)gs_le16u(file(GS_F_DIPLOM) + i * DIPLOM_SIZE + 0x20);
        raw[i] = base + gs_rand(base);
        total += raw[i];
    }
    const int shift = (TOTAL_FUNDING - total) / COUNTRIES;
    int sum = 0;
    for (int i = 0; i < COUNTRIES; ++i) {
        uint8_t *d = file(GS_F_DIPLOM) + i * DIPLOM_SIZE;
        const int funding = raw[i] + shift;
        gs_put16(d + 0x04, (unsigned)funding);
        gs_put16(d + 0x04 + 11 * 2, (unsigned)funding);
        if (funding < 0)
            gs_put16(d + 0x1c, 0); /* as the original does */
        sum += funding;
    }
    return (int32_t)sum * 1000;
}

bool gs_new_base(int lon, int lat, const char *name)
{
    const org_layout *l;
    FILE *f = org_open(&l);
    if (!f)
        return false;
    uint8_t type_rec[CRAFT_TYPE_SIZE * 4], items[CRAFT_ITEMS];
    char *names = malloc((size_t)NATIONS * NAMES * (FIRST_NAME + SURNAME));
    char *first_names = names, *surnames = names ? names + NATIONS * NAMES * FIRST_NAME : NULL;
    uint8_t *base = file(GS_F_BASE);
    bool ok = names && org_read(f, l->base, base, BASE_SIZE) &&
              org_read(f, l->craft_items, items, sizeof(items)) &&
              org_read(f, l->craft_types, type_rec, sizeof(type_rec)) &&
              org_read(f, l->first_names, first_names, (size_t)NATIONS * NAMES * FIRST_NAME) &&
              org_read(f, l->surnames, surnames, (size_t)NATIONS * NAMES * SURNAME);
    fclose(f);
    if (!ok) {
        free(names);
        puts("GEOSCAPE: " ORG_PATH " cannot be read.");
        return false;
    }

    size_t len = strlen(name);
    if (len > GS_BASE_NAME_MAX)
        len = GS_BASE_NAME_MAX;
    memset(base, 0, 16);
    memcpy(base, name, len);
    base[0x10] = 10;   /* as the original sets it for the first base */
    base[0x120] = 0;   /* built */
    const int base_loc = add_loc(3, 0, lon, lat, 0);
    gs_mission_first_base(lon, lat);

    const int sky = add_craft(SKYRANGER, gs_le16u(type_rec + SKYRANGER * CRAFT_TYPE_SIZE),
                              base_loc, lon, lat);
    const int fuel = (int)gs_le16u(type_rec + INTERCEPTOR * CRAFT_TYPE_SIZE);
    for (int i = 0; i < 2; ++i) {
        const int c = add_craft(INTERCEPTOR, fuel, base_loc, lon, lat);
        if (c < 0)
            break;
        uint8_t *p = file(GS_F_CRAFT) + c * CRAFT_SIZE;
        p[1] = STINGRAY;
        gs_put16(p + 2, 6);
        p[5] = CANNON;
        gs_put16(p + 6, 200);
    }
    if (sky >= 0)
        memcpy(file(GS_F_CRAFT) + sky * CRAFT_SIZE + 0x2c, items, sizeof(items));

    /* the Skyranger's LOC entry is the one after the base's */
    for (int i = 0; i < START_SOLDIERS; ++i)
        add_soldier(first_names, surnames, base_loc, base_loc + 1);
    free(names);

    const int32_t funds = first_funding() - START_COSTS;
    uint8_t *lg = file(GS_F_LIGLOB);
    gs_put32(lg + 0x00, (uint32_t)funds);
    gs_put32(lg + 0x04 + 11 * 4, START_COSTS); /* expenditure */
    gs_put32(lg + 0x34 + 11 * 4, START_COSTS); /* maintenance */
    gs_put32(lg + 0x64, (uint32_t)funds);      /* balance */
    return base_loc >= 0 && sky >= 0;
}
