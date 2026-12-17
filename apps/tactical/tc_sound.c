/*
 * Native TACTICAL: its sound effects, as the original's driver (0x4b2db)
 * picks them, played by GEOSCAPE's (gs_sound.c) from SOUND/SOUND1.CAT.
 *
 * An effect is looked up in the table 0x74d6b (7-byte records: its number,
 * 4 bytes, the sample; -1 ends it); effect 3 is 0's. Some are picked
 * otherwise: 0, a footstep, by the floor's sound (MCD 0x34, 0x72d9a) from
 * 0x74edb, the next of its two by turns (above 7 the sample 24); 0Dh, a
 * UFO's door, 20 or 21; 20h a man's death, 41 ... 43; 32h a woman's, 44 ...
 * 46. A footstep and the effects 7 ... 9 wait 25 ticks of the timer since
 * the last of these, 4 and 5 80 (its 72.8 Hz: 0x125b8 at 4 times the BIOS's).
 * At most 8 samples are kept (0x9485c).
 *
 * The callers (the original's numbers): a shot's sound at its start and
 * its hit's (0x73ade's record of the weapon: words 2 and 3, 0x26fc0), a
 * throw 31h and the item down 1Eh (0x25300), an explosion 18h, 19h over
 * 80 (0x20a10), a death (0x71fac by the kind, a woman soldier's 32h,
 * 0x24110; not for the battle's starting explosions), the alien's blow
 * (stun rod 1Ah, silacoid 2Fh, chryssalid 2Eh, reaper and zombie 2Dh,
 * 0x1add0), psionics 1Bh (0x19160, 0x37283), the stun rod 1Ah (0x34f00),
 * the mind probe 1Ch (0x38170), a door 0Ch + its kind (0x39600), the walk's
 * (0x3d080: 0x73a14 by the kind, a hovertank 0Ah, a flying suit 4, else the
 * footsteps each 3 of its pictures), the inventory's item put 1Eh and clip
 * loaded 1Dh (0x2ff50).
 */
#include "tc.h"

#include <string.h>

static int8_t sample_of[64];
static uint8_t floors[8];      /* 0x74edb */
static int16_t walk_fx[18];    /* 0x73a14: a word in each 4 bytes */
static int16_t cries[18];      /* 0x71fac */
static bool ready;
static uint32_t last_at;       /* 0x74ed6 counted from */
static int turn;               /* 0x74ed8 */
int tc_floor_sound;            /* 0x72d9a */

bool tc_sound_load(void)
{
    uint8_t t[7 * 60], w[18 * 4], c[18 * 2];
    memset(sample_of, -1, sizeof(sample_of));
    if (!tc_org_read(0x74d6bL, t, sizeof(t)) || !tc_org_read(0x74edbL, floors, sizeof(floors)) ||
        !tc_org_read(0x73a14L, w, sizeof(w)) || !tc_org_read(0x71facL, c, sizeof(c)))
        return true; /* no sound */
    for (int i = 0; i < 60; ++i) {
        const int n = tc_le16(t + i * 7);
        if (n == -1)
            break;
        if (n >= 0 && n < 64 && sample_of[n] == -1)
            sample_of[n] = (int8_t)t[i * 7 + 6];
    }
    for (int i = 0; i < 18; ++i) {
        walk_fx[i] = (int16_t)tc_le16(w + i * 4);
        cries[i] = (int16_t)tc_le16(c + i * 2);
    }
    gs_sound_init();
    gs_sound_catalog("SOUND/SOUND1.CAT", 8);
    ready = true;
    last_at = plat_ms();
    return true;
}

/* the ticks since the last effect that waits, reset when it is played */
static bool waited(int ticks)
{
    const uint32_t now = plat_ms();
    if ((now - last_at) * 728u / 10000u < (uint32_t)ticks)
        return false;
    last_at = now;
    return true;
}

void tc_sound(int e)
{
    if (!ready || e < 0 || e >= 64)
        return;
    if (e == 3)
        e = 0;
    int n = sample_of[e];
    if (e == 0) {
        if (!waited(25))
            return;
        turn ^= 1;
        n = tc_floor_sound <= 7 && tc_floor_sound >= 0 ? floors[tc_floor_sound] + turn : 0x18;
    } else if (e == 4 || e == 5) {
        if (!waited(80))
            return;
    } else if (e >= 7 && e <= 9) {
        if (!waited(25))
            return;
    } else if (e == 0xd) {
        n = 0x14 + gs_rand(1);
    } else if (e == 0x20) {
        n = 0x29 + gs_rand(2);
    } else if (e == 0x32) {
        n = 0x2c + gs_rand(2);
    }
    if (n >= 0)
        gs_sound_sample(n);
}

/* 0x24157: a unit's death's cry by its kind, a woman soldier's her own */
int tc_death_sound(int u)
{
    const uint8_t *ref = tc_uniref[tc_unit_ref[u]];
    const int type = (int8_t)ref[0];
    if (type < 0 || type >= 18)
        return -1;
    return type < 3 && ref[0x73] ? 0x32 : cries[type];
}

/* 0x3d080: the walk's own effect for the unit, 0 the footsteps (the floor
 * under it, or its object, set for them) */
int tc_walk_sound(int u)
{
    const uint8_t *p = tc_unipos[u], *ref = tc_uniref[tc_unit_ref[u]];
    const int type = (int8_t)ref[0];
    int e = type >= 0 && type < 18 ? walk_fx[type] : 0;
    if (!e) {
        const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
        if (x >= 0 && y >= 0 && z >= 0 && x < tc_w && y < tc_l && z < tc_h) {
            const uint8_t *t = tc_map + ((z * tc_w + x) * tc_l + y) * 4;
            if (t[0] < tc_mcd_count)
                tc_floor_sound = tc_mcds[t[0]].rec[0x34];
            if (t[3] && t[3] < tc_mcd_count)
                tc_floor_sound = tc_mcds[t[3]].rec[0x34];
        }
    }
    if (type == 3 && ref[0x2a])
        e = 0xa;
    if (type == 2 && (ref[0x78] & 4))
        e = 4;
    return e;
}
