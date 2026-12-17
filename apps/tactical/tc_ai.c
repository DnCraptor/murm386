/*
 * Native TACTICAL: the aliens' turn, as the original's 0x156f0.
 *
 * The turn (0x156f0): X-COM's units' sight first, the nodes' danger
 * forgotten (0x76698); late in the battle (after turn 10 with 2 aliens or
 * fewer, after turn 20) every unit known to the aliens (0x71c96). Two
 * rounds over the aliens not done (UNIREF 0x70), each one's AI (0x15a70).
 *
 * A unit's AI (0x15a70): its time units kept (half its most, 2/5 or 1/3 by
 * its aggression, UNIREF 0x2c; 3/4 without a firearm), the enemies that
 * could see it (0x17340), those it knows of (seen within its intelligence's
 * turns, 0x1ca80), the nearest it sees with a line of fire (0x18280), its
 * hiding place (0x40f20); then up to three times its mode's doing (UNIREF
 * 0x4a, chosen again by 0x1c190 when it no longer fits): patrolling from
 * node to node (0x1caf0), ambushing (0x1cf30), fighting (0x1d1b0),
 * escaping (0x1b510).
 *
 * The mode (0x1c190): odds of 30 patrol, 12 ambush, 20 fight, 15 escape,
 * changed by the mode it was in, its health, its aggression, the enemies
 * seen and known; the fight's node (0x1bdc0: of the nodes with a line of
 * fire to its target, the one least seen, nearest it and the target), the
 * patrol's (0x1bb70 the nearest, 0x16230 one of its rank to go to), the
 * ambush's place (0x411c0: by cover, out of the enemies' sight or facing
 * them).
 *
 * The walk (0x16760, through tc_walk.c): the way found, a step at a time
 * while its time units last over those kept, stopped by an X-COM unit seen,
 * a reaction shot, no way on, and before a step by the enemies that would
 * see it there unless it chooses to go on (0x174b0). The node route
 * (0x40a20): a search through the nodes' links (at most 17 deep) for the
 * cheapest, its links fit for the unit, the nodes seen by enemies left out
 * when asked.
 *
 * Before it (0x15f10): a grenade (0x19710), a psionic attack (0x19160),
 * blows (0x1add0).
 * The attack (0x15f10, 0x175c0): turned to the target, the shot by the
 * distance (0x17e20: under 8 auto, else snap, else aimed; from 25 aimed,
 * else snap under 40) while the time units last and the target lives;
 * then to its hiding place, facing back.
 */
#include "tc.h"

#include <stdlib.h>
#include <string.h>

static inline uint8_t *ref_of(int u) { return tc_uniref[tc_unit_ref[u]]; }

static int me = -1;                 /* 0x7240e */
static int mx, my, mz;              /* 0x72408, 0x7240a, 0x7240c */
static int n_spot, n_known, n_vis;  /* 0x769d4, 0x769d2, 0x769dc */
static bool vis_done;               /* 0x769c0 */
static int tgt = -1;                /* 0x7688c / 0x769e8 */
static int tgt_x, tgt_y, tgt_z;     /* 0x769e0, 0x769de, 0x769e2 */
static int min_dist;                /* 0x769da */
static bool rifle, melee;           /* 0x769c4, 0x769c6 */
static bool grenades;               /* 0x769ca */
static bool blasters;               /* 0x769cc */
static void pick_up(void);          /* 0x190b0 */
static void blaster(void);          /* 0x1a000 */
static int launcher_item(void);
static void look_round(void);       /* 0x1de80 */
static bool psionic;                /* 0x769c8 */
static int psi_power;               /* 0x73abe */
static int reserve;                 /* 0x769e4 */
static int why;                     /* 0x72740 */
static int keep;                    /* 0x72748: the hiding place's cost, time units kept */
static int hide_x, hide_y;          /* 0x72742, 0x72744 */
static bool hide_done, amb_done;    /* 0x769ce, 0x769d0 */
static int amb_cost, amb_dir, amb_x, amb_y, amb_z; /* 0x93674 ... */
static int peek_cost, peek_x, peek_y; /* 0x9366e, 0x93672, 0x93670 */
static int round_no;                /* 0x769e6 */
static bool all_known;              /* 0x71c96 */
static bool shown;                  /* 0x7273e: the alien on the screen */
static int16_t danger[250];         /* 0x76698: the nodes' spotters, -1 not yet */
static uint8_t way[21];             /* 0x93644: the node route */
static uint8_t picks[250];          /* 0x76894 */
static int pick_n;                  /* 0x769ea */
static uint8_t a_ranks[8 * 7];      /* 0x72d55 */
static int16_t near8[25][2], round25[25][2]; /* 0x408d0, 0x40974 */
static int8_t covers[8][4];         /* 0x40934 */
static bool tables;

enum { PATROL, AMBUSH, COMBAT, ESCAPE };

static bool load(void)
{
    if (tables)
        return true;
    uint8_t b[100];
    if (!tc_org_read(0x72d55L, a_ranks, sizeof(a_ranks)))
        return false;
    if (!tc_org_read(0x408d0L + 0x1b000L, b, 100))
        return false;
    for (int i = 0; i < 25; ++i)
        near8[i][0] = (int16_t)tc_le16(b + i * 4), near8[i][1] = (int16_t)tc_le16(b + i * 4 + 2);
    if (!tc_org_read(0x40974L + 0x1b000L, b, 100))
        return false;
    for (int i = 0; i < 25; ++i)
        round25[i][0] = (int16_t)tc_le16(b + i * 4), round25[i][1] = (int16_t)tc_le16(b + i * 4 + 2);
    if (!tc_org_read(0x40934L + 0x1b000L, b, 64))
        return false;
    for (int i = 0; i < 8; ++i)
        for (int k = 0; k < 4; ++k)
            covers[i][k] = (int8_t)tc_le16(b + i * 8 + k * 2);
    tables = true;
    return true;
}

static void here(void)
{
    const uint8_t *p = tc_unipos[me];
    mx = (int8_t)p[0], my = (int8_t)p[1], mz = (int8_t)p[2];
}

static bool alive(int u)
{
    const uint8_t *p = tc_unipos[u];
    return (p[0xa] & 2) && !((p[0xa] & 4) && (p[0xa] & 0x18));
}

/* an enemy of the side whose turn it is, known to the unit (UNIPOS 8: the
 * turns since it was seen, against its intelligence) */
static bool known(int u)
{
    const uint8_t *p = tc_unipos[u];
    return alive(u) && p[9] != tc_side && p[8] <= ref_of(me)[0x49];
}

static inline int tile_i(int x, int y, int z) { return (z * tc_w + x) * tc_l + y; }

/* 0x49710: the line of sight from (x, y, z) to the unit's tile */
static bool sees_from(int x, int y, int z, int u)
{
    const uint8_t *p = tc_unipos[u];
    return tc_los(x, y, z, (int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
}

/* 0x184b0: a line of fire from (x, y, z) to the unit */
static bool fire_from(int x, int y, int z, int u)
{
    uint8_t *m = tc_unipos[me];
    const uint8_t s0 = m[0], s1 = m[1], s2 = m[2];
    m[0] = (uint8_t)x, m[1] = (uint8_t)y, m[2] = (uint8_t)z;
    const bool r = tc_ai_line(me, u);
    m[0] = s0, m[1] = s1, m[2] = s2;
    return r;
}

/* 0x17340: the known enemies facing (x, y, z) that would see a unit there;
 * the nearest's distance in min_dist */
static int spotters(int x, int y, int z)
{
    int n = 0;
    min_dist = 100;
    for (int u = 0; u < TC_UNITS; ++u) {
        if (!known(u))
            continue;
        const uint8_t *p = tc_unipos[u];
        const int ux = (int8_t)p[0], uy = (int8_t)p[1];
        if (!tc_ahead_of(ux, uy, x, y, ref_of(u)[0xa]))
            continue;
        if (!sees_from(x, y, z, u))
            continue;
        const int d = tc_distance(x, y, ux, uy);
        if (d < min_dist)
            min_dist = d;
        n++;
    }
    return n;
}

/* 0x1ca80 */
static int known_count(void)
{
    int n = 0;
    for (int u = 0; u < TC_UNITS; ++u)
        if (known(u))
            n++;
    return n;
}

/* 0x164e0: a free tile beside the unit the alien can reach, the cheapest;
 * false none */
static bool beside(int u, int *bx, int *by)
{
    static const int8_t dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const uint8_t *p = tc_unipos[u];
    const int x = (int8_t)p[0], y = (int8_t)p[1], z = (int8_t)p[2];
    int best = 0x7fff;
    here();
    for (int d = 0; d < 8; ++d) {
        const int nx = x + dx[d], ny = y + dy[d];
        if (nx == mx && ny == my && z == mz) {
            best = 0;
            if (bx)
                *bx = nx, *by = ny;
            break;
        }
        const int c = tc_route_cost(me, nx, ny, z);
        if (c && c < best) {
            best = c;
            if (bx)
                *bx = nx, *by = ny;
        }
    }
    return best != 0x7fff;
}

/* 0x18280: the nearest known enemy seen with a line of fire, the count of
 * those seen */
static int targets(void)
{
    int n = 0, best = 100;
    vis_done = true;
    tgt = -1;
    here();
    for (int u = 0; u < TC_UNITS; ++u) {
        if (!known(u))
            continue;
        const uint8_t *p = tc_unipos[u];
        if (!sees_from(mx, my, mz, u))
            continue;
        n++;
        const int d = tc_distance(mx, my, (int8_t)p[0], (int8_t)p[1]);
        if (d >= best)
            continue;
        if (!rifle && melee ? !beside(u, NULL, NULL) : !tc_ai_line(me, u)) /* 0x164e0, 0x44a10 */
            continue;
        best = d;
        tgt = u;
        tgt_x = (int8_t)p[0], tgt_y = (int8_t)p[1], tgt_z = (int8_t)p[2];
    }
    return tgt >= 0 ? n : 0;
}

/* 0x1bab0: the nearest known enemy's distance, 3 a level */
static int enemy_dist(int x, int y, int z)
{
    int best = 0xff;
    for (int u = 0; u < TC_UNITS; ++u) {
        if (!known(u))
            continue;
        const uint8_t *p = tc_unipos[u];
        const int d = tc_distance(x, y, (int8_t)p[0], (int8_t)p[1]) + 3 * abs(z - (int8_t)p[2]);
        if (d < best)
            best = d;
    }
    return best;
}

/* ---- showing it ---- */

/* 0x16924: the alien on the screen while X-COM sees it, else the hidden
 * movement */
static void show(void)
{
    const uint8_t *p = tc_unipos[me];
    const bool seen = (p[0xa] & 1) != 0;
    here();
    if (seen != shown) {
        shown = seen;
        if (!seen)
            tc_hidden_movement();
        else
            tc_view_on(mx, my, mz);
    }
    if (seen) {
        /* 0x283d0: the view on it again when it leaves the screen */
        const int a = mx + my, c = tc_cam_x + tc_cam_y, d = tc_cam_y - tc_cam_x;
        if (a < c || a >= c + 0x16 || my - mx > d + 2 || my - mx <= d - 0x15)
            tc_view_on(mx, my, mz);
        tc_draw_screen();
    }
}

static void frame_ms(int ms)
{
    gs_input in = {0};
    const uint32_t t0 = plat_ms();
    do {
        plat_poll(&in);
        gs_ui_present(&in);
    } while (plat_running() && shown && (uint32_t)(plat_ms() - t0) < (uint32_t)ms);
}

static void frame(void) { frame_ms(20); }

/* ---- the weapon ---- */

/* 0x18a20: the weapon has its rounds (its own, a clip loaded with some) */
static bool loaded(int w)
{
    const uint8_t *d = tc_obdata(tc_obpos[w][0]);
    if (d && (int8_t)d[0x1f] != -1)
        return true;
    for (int i = 0; i < TC_ITEMS; ++i)
        if (tc_obpos[i][0] != 0xff && tc_le16(tc_obpos[i] + 6) == w && tc_obpos[i][8])
            return true;
    return false;
}

static bool ammo_for(const uint8_t *d, int type)
{
    return d[0x1a] == type || d[0x1b] == type || d[0x1c] == type;
}

/* 0x18ae0 (without the target's armour and distance): the unit's weapon
 * that hits hardest, its time units to take it in hand (3) and load it (15)
 * counted; -1 */
static int best_weapon(int u)
{
    const uint8_t *ref = ref_of(u);
    int best = -1, score = 0;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[4] != u || tc_le16(o + 6) != -1)
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        if (!d || !d[0x2e])
            continue;
        int power = 0, rounds = 99;
        bool to_load = false;
        if (d[0x30]) {
            if ((int8_t)d[0x1f] != -1) {
                power = d[0x16];
            } else {
                for (int k = 0; k < TC_ITEMS && !power; ++k) {
                    const uint8_t *c = tc_obpos[k];
                    if (c[0] != 0xff && tc_le16(c + 6) == i && c[8]) {
                        const uint8_t *cd = tc_obdata(c[0]);
                        power = cd ? cd[0x16] : 0;
                        rounds = c[8];
                    }
                }
                for (int k = 0; k < TC_ITEMS && !power; ++k) {
                    const uint8_t *c = tc_obpos[k];
                    if (c[0] != 0xff && (int8_t)c[4] == u && ammo_for(d, c[0]) && c[8] &&
                        tc_le16(c + 6) == -1) {
                        const uint8_t *cd = tc_obdata(c[0]);
                        power = cd ? cd[0x16] : 0;
                        rounds = c[8];
                        to_load = true;
                    }
                }
            }
        } else if (d[0x2f]) {
            power = d[0x26];
        }
        if (!power)
            continue;
        const int tu = ref[0xc];
        if (o[5])
            power = tu > 3 ? power * (tu - 3) / tu : 0;
        if (to_load)
            power = tu > 15 ? power * (tu - 15) / tu : 0;
        if (rounds < 5)
            power = power * 80 / 100;
        if (power > score)
            score = power, best = i;
    }
    return best;
}

/* 0x188e0: the weapon to the first hand, what was there to the belt */
static void to_hand(int u, int w)
{
    uint8_t *ref = ref_of(u);
    if (ref[0xc] <= 3)
        return;
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *o = tc_obpos[i];
        if (o[0] != 0xff && (int8_t)o[4] == u && o[5] == 0) {
            o[5] = 2;
            break;
        }
    }
    tc_obpos[w][5] = 0;
    ref[0x36] = tc_obpos[w][0];
    ref[0xc] = (uint8_t)(ref[0xc] - 3);
}

/* 0x18960: a clip of the unit's for it loaded (15 time units) */
static void load_clip(int u, int w)
{
    uint8_t *ref = ref_of(u);
    if (ref[0xc] < 15)
        return;
    const uint8_t *d = tc_obdata(tc_obpos[w][0]);
    if (!d)
        return;
    for (int i = 0; i < TC_ITEMS; ++i) {
        uint8_t *c = tc_obpos[i];
        if (c[0] == 0xff || (int8_t)c[4] != u || !ammo_for(d, c[0]) || tc_le16(c + 6) != -1)
            continue;
        for (int k = 0; k < TC_ITEMS; ++k) /* 0x18a90: the empty one out */
            if (tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == w) {
                tc_obpos[k][0] = 0xff;
                break;
            }
        ref[0xc] = (uint8_t)(ref[0xc] - 15);
        c[6] = (uint8_t)w;
        c[7] = (uint8_t)(w >> 8);
        return;
    }
}

/* 0x3332a / 0x175e5: the best weapon in hand, loaded */
static void arm(int u)
{
    const int w = best_weapon(u);
    if (w < 0)
        return;
    if (tc_obpos[w][5] != 0 && tc_obpos[w][5] != 1)
        to_hand(u, w);
    if (!loaded(w))
        load_clip(u, w);
}

/* ---- the shooting ---- */

/* 0x17e20: the shot for the distance with the time units over keep:
 * 1 auto, 2 snap, 3 aimed, 0 none */
static int fire_mode(int d)
{
    int pct[3];
    if (!tc_ai_weapon(me, pct))
        return 0;
    const uint8_t *ref = ref_of(me);
    const int have = ref[0xc] - keep;
#define CAN(s) (pct[s] && have >= ref[0x19] * pct[s] / 100)
    if (d < 8) {
        if (CAN(0))
            return 1;
        if (CAN(1))
            return 2;
        return CAN(2) ? 3 : 0;
    }
    if (d < 25) {
        if (CAN(1))
            return 2;
        if (CAN(2))
            return 3;
        return CAN(0) ? 1 : 0;
    }
    if (CAN(2))
        return 3;
    return d < 40 && CAN(1) ? 2 : 0;
#undef CAN
}

/* 0x39d50: turned an eighth at a time, a time unit each */
static void turn_to(int dir)
{
    uint8_t *ref = ref_of(me);
    const int cur = ref[0xa] & 7;
    int step;
    if (dir >= cur)
        step = dir - 4 > cur ? -1 : 1;
    else
        step = cur - 4 > dir ? 1 : -1;
    while ((ref[0xa] & 7) != dir && ref[0xc]) {
        ref[0xc]--;
        ref[0xa] = (uint8_t)((ref[0xa] + step) & 7);
        tc_sight(me);
    }
}

/* the other side's reaction to it, the alien shown while one sees it */
static bool react(void)
{
    tc_react_seen = false;
    const bool r = tc_react(me);
    if (!tc_react_seen)
        tc_unipos[me][0xa] &= ~1;
    return r;
}

/* 0x175c0: the attack on the target, true when it shot */
static bool attack(void)
{
    bool shot = false;
    int pct[3];
    if (tgt < 0)
        return false;
    arm(me);
    if (!tc_ai_weapon(me, pct))
        return false;
    uint8_t *ref = ref_of(me);
    react(); /* 0x1767c */
    if (!ref[0xd] || !alive(me)) {
        why = 6;
        return false;
    }
    show();
    here();
    turn_to(tc_facing(mx, my, tgt_x, tgt_y));
    if (!tc_ai_line(me, tgt)) {
        why = 1;
        return false;
    }
    for (;;) {
        here();
        const int mode = fire_mode(tc_distance(mx, my, tgt_x, tgt_y));
        if (!mode)
            break;
        tc_react_seen = false;
        if (!tc_ai_fire(me, tgt, mode)) /* its reaction in the shot's end */
            break;
        if (!tc_react_seen)
            tc_unipos[me][0xa] &= ~1;
        shot = true;
        if (!ref[0xd] || !alive(me)) {
            why = 6;
            break;
        }
        if (!alive(tgt))
            break;
    }
    if (!alive(tgt))
        vis_done = false;
    return shot;
}

/* ---- a base's defence (0x8ddd0 2) ---- */

static int obj_x, obj_y, obj_z; /* 0x769d8, 0x769d6, 0x769c2: its facility shot at */

static bool base_defence(void) { return tc_le16(tc_mission + 0x14) == 2; }

/* 0x175c0 at the facility's place (ecx 1): as at a unit, till its object is gone */
static bool attack_place(int x, int y, int z)
{
    bool shot = false;
    int pct[3];
    arm(me);
    if (!tc_ai_weapon(me, pct))
        return false;
    uint8_t *ref = ref_of(me);
    react();
    if (!ref[0xd] || !alive(me)) {
        why = 6;
        return false;
    }
    show();
    here();
    turn_to(tc_facing(mx, my, x, y));
    for (;;) {
        here();
        const int mode = fire_mode(tc_distance(mx, my, x, y));
        if (!mode)
            break;
        tc_react_seen = false;
        if (!tc_ai_fire_at(me, x, y, z, mode))
            break;
        if (!tc_react_seen)
            tc_unipos[me][0xa] &= ~1;
        shot = true;
        if (!ref[0xd] || !alive(me)) {
            why = 6;
            break;
        }
        if (!tc_map[(size_t)tile_i(x, y, z) * 4 + 3])
            break;
    }
    return shot;
}

/* 0x1d8e0: round the node it went to (16 by 16 from 8 before it), a tile the
 * node sees whose object is a facility's (MCD 0x3c); the original goes on
 * down the next column from where the last ended, as here */
static bool base_target(void)
{
    const uint8_t *n = tc_nodes[ref_of(me)[0x46] < tc_node_count ? ref_of(me)[0x46] : 0];
    int y = n[1] - 8;
    for (int i = 0; i < 16; ++i) {
        const int x = n[0] - 8 + i;
        for (int j = 0; j < 16; ++j, ++y) {
            if (x < 0 || x >= tc_w || y < 0 || y >= tc_l)
                continue;
            if (!tc_los(n[0], n[1], n[2], x, y, n[2]))
                continue;
            const int m = tc_map[(size_t)tile_i(x, y, n[2]) * 4 + 3];
            if (m && m < tc_mcd_count && tc_mcds[m].rec[0x3c]) {
                obj_x = x, obj_y = y, obj_z = n[2];
                return true;
            }
        }
    }
    return false;
}

/* ---- the places ---- */

/* 0x40f20: the nearest place around out of all known enemies' sight that
 * it can reach (keep its cost) */
static void find_hiding(void)
{
    int best = 0xff;
    hide_done = true;
    keep = 0;
    here();
    for (int i = 1; i < 25 && !keep; ++i) {
        const int x = mx + near8[i][0], y = my + near8[i][1];
        if (x <= 0 || x >= tc_w || y <= 0 || y >= tc_l)
            continue;
        const int cost = tc_route_cost(me, x, y, mz);
        if (!cost || cost >= best || ref_of(me)[0xc] < cost)
            continue;
        bool seen = false;
        for (int u = 0; u < TC_UNITS && !seen; ++u)
            seen = known(u) && sees_from(x, y, mz, u);
        if (seen)
            continue;
        hide_x = x, hide_y = y;
        keep = cost;
        best = cost;
    }
}

/* 0x411c0: a place by cover (a piece with 4 or more of its 12 layers solid
 * beside it), reachable, out of the known enemies' sight or with its cover
 * toward them; its facing from the cover's side */
static void find_ambush(bool hard)
{
    int best = 0xff;
    amb_done = true;
    amb_cost = 0;
    here();
    for (int i = 0; i < 25 && !amb_cost; ++i) {
        const int x = mx + round25[i][0], y = my + round25[i][1];
        if (x <= 0 || x >= tc_w || y <= 0 || y >= tc_l)
            continue;
        int mask = 0;
        for (int c = 0; c < 8; ++c) {
            const int cx = x + covers[c][1], cy = y + covers[c][0];
            if (cx < 0 || cy < 0 || cx >= tc_w || cy >= tc_l)
                continue;
            const int m = tc_map[tile_i(cx, cy, mz) * 4 + covers[c][2]];
            if (!m)
                continue;
            const uint8_t *r = tc_mcds[m].rec;
            if (hard && (r[0x1f] || r[0x30]))
                continue;
            int solid = 0;
            for (int l = 0; l < 12; ++l)
                if (r[0x08 + l])
                    solid++;
            if (solid < 4)
                continue;
            if (hard) { /* 0x41364: the line to the cover's tile, its own tile's
                         * wall's other side */
                int tx = cx, ty = cy;
                if (!covers[c][0] && !covers[c][1]) {
                    if (covers[c][2] == 1)
                        ty = y + 1;
                    else
                        tx = x + 1;
                }
                if (!tc_cover_line(me, x, y, tx, ty, mz))
                    continue;
            }
            mask |= covers[c][3];
        }
        if (!mask)
            continue;
        const int cost = (x == mx && y == my) ? 1 : tc_route_cost(me, x, y, mz);
        if (!cost || cost >= best || ref_of(me)[0xc] < cost)
            continue;
        int dir = 0;
        if (mask & 1)
            dir = 6;
        if (mask & 2)
            dir = 0;
        if (mask & 4)
            dir = 4;
        if (mask & 8)
            dir = 2;
        bool unseen = true, faced = false;
        for (int u = 0; u < TC_UNITS && !faced; ++u) {
            if (!known(u))
                continue;
            const uint8_t *p = tc_unipos[u];
            const int ux = (int8_t)p[0], uy = (int8_t)p[1];
            if (!tc_ahead_of(x, y, ux, uy, dir))
                continue;
            unseen = false;
            const int f = tc_facing(x, y, ux, uy);
            if (((mask & 1) && f >= 5 && f <= 7) || ((mask & 4) && f >= 3 && f <= 5) ||
                ((mask & 8) && f >= 1 && f <= 3))
                faced = true; /* the north's test never holds in the original (0x41652) */
        }
        if (!unseen && !faced)
            continue;
        amb_x = x, amb_y = y, amb_z = mz;
        amb_cost = cost;
        amb_dir = dir;
        best = cost;
    }
}

/* 0x418a0: a step aside from which a known enemy is seen with a line of
 * fire */
static void find_peek(void)
{
    peek_cost = 0;
    here();
    for (int d = 0; d < 8 && !peek_cost; ++d) {
        static const int8_t dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
        const int x = mx + dx[d], y = my + dy[d];
        if (x < 0 || y < 0 || x >= tc_w || y >= tc_l)
            continue;
        const int cost = tc_route_cost(me, x, y, mz);
        if (!cost)
            continue;
        for (int u = 0; u < TC_UNITS; ++u) {
            if (!alive(u) || tc_unipos[u][9] == tc_side || tc_unipos[u][8] > ref_of(me)[0x49])
                continue;
            if (!sees_from(x, y, mz, u) || !fire_from(x, y, mz, u))
                continue;
            peek_x = x, peek_y = y;
            peek_cost = cost;
            break;
        }
    }
}

/* ---- the nodes ---- */

/* the unit's way of moving against a link's (0x15fd0): 1 flying, 2 small,
 * 4 its movement 2 */
static int move_type(void)
{
    const uint8_t *ref = ref_of(me);
    int t = 0;
    if (ref[0x78] & 2)
        t |= 1;
    if (!(tc_unipos[me][0xa] & 4))
        t |= 2;
    if (ref[0xb] == 2)
        t |= 4;
    return t;
}

/* 0x16230: a node for the unit to go to, of its rank (a scout's, any
 * other's), not taken; the taken marks cleared when there is none */
static int pick_node(int u)
{
    const uint8_t *ref = ref_of(u);
    const uint8_t *p = tc_unipos[u];
    const bool scout = ref[0x2b] != 0;
    const int rank = a_ranks[(ref[0x2a] & 7) * 7];
    bool wide = scout, found = false;
    const bool base = base_defence();
    int tries = 0, c = 0xff;
    pick_n = 0;
    for (;;) {
        if (found || (tries >= 2 && wide))
            break;
        for (int i = 0; i < tc_node_count; ++i) {
            const uint8_t *d = tc_nodes[i];
            if (i == ref[0x46] || i == ref[0x45])
                continue;
            const bool ok = base ? d[0x15] || d[0x16] || tc_turn > 30 /* 0x162e8 */
                                 : (d[0x14] == rank && !scout && !wide) || (d[0x14] > 1 && !scout && wide) ||
                                       (d[0x14] == 0 && scout);
            if (!ok)
                continue;
            const int f = d[0x13];
            if ((f & 0x20) || ((f & 0x10) && tc_side != 2) || ((f & 1) && !(ref[0x78] & 2)) ||
                ((f & 2) && (p[0xa] & 4)) || ((f & 4) && ref[0xb] != 2))
                continue;
            picks[pick_n++] = (uint8_t)i;
            found = true;
        }
        if (found) {
            c = picks[gs_rand(pick_n - 1)];
            continue;
        }
        if (++tries == 2) {
            if (!wide) {
                wide = true;
                tries = 0;
            }
            continue;
        }
        for (int i = 0; i < tc_node_count; ++i) {
            uint8_t *d = tc_nodes[i];
            const bool ok = base ? d[0x15] || d[0x16] || tc_turn > 30 /* 0x162e8 */
                                 : (d[0x14] == rank && !scout && !wide) || (d[0x14] > 1 && !scout && wide) ||
                                       (d[0x14] == 0 && scout);
            if (ok)
                d[0x13] &= (uint8_t)~0x10;
        }
    }
    return found ? c : 0xff;
}

/* 0x1bb70: of the 5 nodes nearest on the level, the cheapest to reach with
 * a link fit for it; -1 */
static int nearest_node(int x, int y, int z)
{
    int idx[5] = {-1, -1, -1, -1, -1}, dist[5] = {100, 100, 100, 100, 100};
    int top = 100;
    for (int i = 0; i < tc_node_count; ++i) {
        const uint8_t *d = tc_nodes[i];
        if (d[2] != z)
            continue;
        const int dd = tc_distance(y, x, d[1], d[0]);
        if (dd >= top)
            continue;
        int slot = 0;
        top = 0;
        for (int k = 0; k < 5; ++k)
            if (dist[k] >= top)
                top = dist[k], slot = k;
        dist[slot] = dd;
        idx[slot] = i;
    }
    if (top == 100)
        return -1;
    int best = -1, cheapest = 100;
    for (int k = 0; k < 5; ++k) {
        if (idx[k] < 0)
            continue;
        const uint8_t *d = tc_nodes[idx[k]];
        if (d[0] == x && d[1] == y)
            return idx[k];
        const int cost = tc_route_cost(me, d[0], d[1], d[2]);
        if (!cost || cost >= cheapest)
            continue;
        bool ok = false;
        for (int l = 0; l < 5 && !ok; ++l) {
            const int t = d[4 + l * 3]; /* the link's node, as the original tests it (0x1bd38) */
            if (t == 0xff)
                break;
            ok = !((t & 1) && !(ref_of(me)[0x78] & 2)) && !((t & 2) && (tc_unipos[me][0xa] & 4));
        }
        if (ok)
            cheapest = cost, best = idx[k];
    }
    return best;
}

/* 0x1c130: no other fighting alien going for the node at the target */
static bool node_free(int node, int target)
{
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[9] != 1)
            continue;
        const uint8_t *r = ref_of(u);
        if (r[0x4a] == COMBAT && r[0x46] == target && r[0x45] == node)
            return false;
    }
    return true;
}

/* 0x1bdc0: a node with a line of fire to the target: least seen, near the
 * unit and the target, free; -1 */
static int node_at(int target)
{
    int list[7], n = 0;
    const uint8_t *t = tc_unipos[target];
    for (int i = 0; i < tc_node_count && n < 7; ++i) {
        const uint8_t *d = tc_nodes[i];
        if (!sees_from(d[0], d[1], d[2], target) || !fire_from(d[0], d[1], d[2], target))
            continue;
        list[n++] = i;
    }
    int best = -1, score = -50;
    here();
    for (int k = 0; k < n; ++k) {
        const uint8_t *d = tc_nodes[list[k]];
        int s = gs_rand(20) - 20 * spotters(d[0], d[1], d[2]);
        int dd = tc_distance(mx, my, d[0], d[1]);
        if (dd < 30)
            s += 30 - dd;
        dd = tc_distance(d[0], d[1], (int8_t)t[0], (int8_t)t[1]);
        if (dd < 30)
            s += 30 - dd;
        if (node_free(list[k], target))
            s += 40 - 5 * ref_of(me)[0x2c];
        if (s > score)
            score = s, best = list[k];
    }
    return best;
}

/* a link's node: a block's exits (0xfb ... 0xfe) taken as linked to the
 * nearest node of another block with the opposite exit (the original reads
 * on past its node table there); 0xff none */
static uint8_t exit_to[250][5];
static int exits_for = -1;

static void link_exits(void)
{
    if (exits_for == tc_node_count)
        return;
    exits_for = tc_node_count;
    for (int i = 0; i < tc_node_count; ++i)
        for (int k = 0; k < 5; ++k) {
            const uint8_t *a = tc_nodes[i];
            const int e = a[4 + k * 3];
            exit_to[i][k] = 0xff;
            if (e < 0xfb || e > 0xfe)
                continue;
            const int want = e >= 0xfd ? e - 2 : e + 2;
            int best = 31;
            for (int j = 0; j < tc_node_count; ++j) {
                const uint8_t *b = tc_nodes[j];
                if (b[3] == a[3] || b[2] != a[2])
                    continue;
                bool has = false;
                for (int l = 0; l < 5 && !has; ++l)
                    has = b[4 + l * 3] == want;
                const int d = tc_distance(a[0], a[1], b[0], b[1]);
                if (has && d < best)
                    best = d, exit_to[i][k] = (uint8_t)j;
            }
        }
}

static int link_node(int node, int k)
{
    const int ln = tc_nodes[node][4 + k * 3];
    if (ln >= 0xfb && ln <= 0xfe)
        return exit_to[node][k];
    return ln < tc_node_count ? ln : 0xff;
}

/* 0x40bb0: the next node from the route's last toward the goal, the
 * nearest to it by its links not tried, fit for the unit, not on the route,
 * within the cheapest found; 0xff */
static int sp;                   /* 0x93678 */
static int cost_now, best_cost;  /* 0x74b40, 0x9367a */
static struct { uint8_t node; int cost; } stack[18]; /* 0x935f0 */

static int route_step(int node, int goal, int mt, int cost, bool safe)
{
    if (node == goal || sp == 17)
        return 0xff;
    uint8_t *n = tc_nodes[node];
    int bestd = 500, pick = 0xff, pk = 0;
    for (int k = 0; k < 5; ++k) {
        uint8_t *l = n + 4 + k * 3;
        const int ln = link_node(node, k);
        if (ln == 0xff || (l[2] & 8))
            continue;
        if (cost + l[1] > best_cost) {
            l[2] |= 8;
            continue;
        }
        bool ok = true;
        if (safe) {
            if (danger[ln] == -1)
                danger[ln] = (int16_t)spotters(tc_nodes[ln][0], tc_nodes[ln][1], tc_nodes[ln][2]);
            if (danger[ln] > 0) {
                l[2] |= 8;
                ok = false;
            }
        }
        const int t = l[2] & 7;
        if (t && (mt & t) != t) {
            ok = false;
            l[2] |= 8;
        }
        for (int i = 0; ok && i <= sp; ++i)
            if (stack[i].node == ln) {
                l[2] |= 8;
                ok = false;
            }
        if (!ok)
            continue;
        const uint8_t *a = tc_nodes[ln], *g = tc_nodes[goal];
        int ax = abs(a[0] - g[0]), ay = abs(a[1] - g[1]);
        int d = ax > ay ? 2 * ax + ay : 2 * ay + ax;
        d = d / 2 + 4 * abs(a[2] - g[2]);
        if (d < bestd)
            bestd = d, pick = ln, pk = k;
    }
    if (pick != 0xff) {
        uint8_t *l = n + 4 + pk * 3;
        l[2] |= 8;
        cost_now = cost + l[1];
    }
    return pick;
}

/* 0x40a20: the cheapest node route from to goal (way[]), its cost, 0 */
static int node_route(int from, int goal, int mt, bool safe)
{
    if (from >= tc_node_count || goal >= tc_node_count)
        return 0;
    bool found = false;
    best_cost = 100;
    sp = 0;
    stack[0].node = (uint8_t)from;
    stack[0].cost = 0;
    cost_now = 0;
    for (int i = 0; i < tc_node_count; ++i)
        for (int k = 0; k < 5; ++k)
            tc_nodes[i][6 + k * 3] &= (uint8_t)~8;
    while (sp >= 0) {
        const int next = route_step(stack[sp].node, goal, mt, stack[sp].cost, safe);
        if (next == 0xff) {
            uint8_t *n = tc_nodes[stack[sp].node];
            for (int k = 0; k < 5; ++k)
                n[6 + k * 3] &= (uint8_t)~8;
            --sp;
            if (sp >= 0)
                cost_now = stack[sp].cost;
            continue;
        }
        ++sp;
        stack[sp].node = (uint8_t)next;
        stack[sp].cost = cost_now;
        if (next == goal && cost_now < best_cost) { /* 0x40eb0 */
            memset(way, 0, sizeof(way));
            for (int i = 0; i <= sp && i < 21; ++i)
                way[i] = stack[i].node;
            best_cost = cost_now;
            found = true;
        }
    }
    return found ? best_cost : 0;
}

/* ---- the walk ---- */

/* 0x174b0: going on toward n enemies that would see it (the nearest at
 * dist): by its aggression, the shot it could take, its mode */
static bool go_on(int n, int dist)
{
    uint8_t *ref = ref_of(me);
    if (!tc_can_react(me) && ref[0x4a] != ESCAPE && !melee) /* 0x25b10 */
        return false;
    keep = 12;
    const int v = melee ? ref[0x2c] : fire_mode(dist);
    if (!v && ref[0x4a] != ESCAPE)
        return false;
    int c = 20 + 10 * v + 15 * ref[0x2c];
    if (ref[0x4a] == ESCAPE) {
        here();
        n_spot = spotters(mx, my, mz);
        c += n_spot ? 60 : -30;
    }
    if (ref[0x4a] == COMBAT)
        c += 40;
    c -= 10 * (n - 1);
    c += 10 * (n_spot - 1);
    return gs_rand(100) < c;
}

static bool walk_ahead(int x, int y, int z)
{
    if (keep)
        return true;
    const int n = spotters(x, y, z);
    return !n || go_on(n, min_dist);
}

static bool no_stop; /* 0x7274a: a walk not stopped by an enemy in sight */

/* 0x1e290: an enemy known to the unit in its sight, its line of fire open */
static bool enemy_in_sight(void)
{
    here();
    for (int u = 0; u < TC_UNITS; ++u)
        if (known(u) && sees_from(mx, my, mz, u) && fire_from(mx, my, mz, u))
            return true;
    return false;
}

/* 0x16760: the walk to (x, y, z), why it stopped in why */
static void walk(int x, int y, int z)
{
    here();
    if (x == mx && y == my && z == mz)
        return;
    why = 0;
    tc_walk_why = 0;
    tc_walk_keep = reserve;
    tc_walk_ahead = walk_ahead;
    tc_walk_stop = no_stop ? NULL : enemy_in_sight;
    bool ok = tc_walk_to(me, x, y, z);
    int bx, by;
    if (!ok && tc_way_beside(me, x, y, z, &bx, &by)) /* 0x167f3: beside it instead */
        ok = tc_walk_to(me, x = bx, y = by, z);
    if (!ok) {
        why = 5;
    } else {
        ref_of(me)[0x78] |= 1;
        while (tc_walking() && plat_running()) {
            tc_walk_frame();
            show();
            frame_ms(tc_walk_ms()); /* 0x3a446 */
        }
        why = tc_walk_why;
        here();
        if (!why && (x != mx || y != my || z != mz))
            why = 5;
    }
    tc_walk_ahead = NULL;
    tc_walk_stop = NULL;
    tc_walk_keep = 0;
    ref_of(me)[0x78] &= (uint8_t)~1;
    if (!ref_of(me)[0xd] || !alive(me))
        why = 6;
    vis_done = false;
    hide_done = amb_done = false;
}

static void walk_node(int n)
{
    walk(tc_nodes[n][0], tc_nodes[n][1], tc_nodes[n][2]);
}

/* a walk with 0x7274a set: to a hiding place, an ambush, beside a target */
static void walk_on(int x, int y, int z)
{
    const bool s = no_stop;
    no_stop = true;
    walk(x, y, z);
    no_stop = s;
}

/* back to the hiding place, facing back (0x1cba5 ...) */
static void hide(void)
{
    reserve = 0;
    walk_on(hide_x, hide_y, mz);
    uint8_t *ref = ref_of(me);
    ref[0xa] = (uint8_t)((ref[0xa] + 4) & 7);
}

static void to_ambush(void)
{
    walk_on(amb_x, amb_y, amb_z);
    ref_of(me)[0xa] = (uint8_t)amb_dir;
    tc_sight(me);
}

/* ---- the modes ---- */

/* 0x19a00: a grenade of the alien's, -1 */
static int grenade_item(void)
{
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || (int8_t)o[4] != me)
            continue;
        const uint8_t *d = tc_obdata(o[0]);
        if (d && d[0x2c] == 1)
            return i;
    }
    return -1;
}

/* 0x19a70: the node to throw at, seen by the alien and seeing a known
 * enemy, nearest it (the power less 5 the distance); -1 */
static int throw_node(int power)
{
    int best = -1, score = 0;
    here();
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[8] > ref_of(me)[0x49] || p[9] == 1)
            continue;
        for (int i = 0; i < tc_node_count; ++i) {
            const uint8_t *d = tc_nodes[i];
            if (!sees_from(d[0], d[1], d[2], u) || !sees_from(d[0], d[1], d[2], me))
                continue;
            const int dist = tc_distance(d[0], d[1], (int8_t)p[0], (int8_t)p[1]);
            if (power - 5 * dist > score)
                score = power - 5 * dist, best = i;
        }
    }
    return best;
}

/* 0x19ca0: the units a blast at (x, y, z) of the power would reach on its
 * level within power / 5: an enemy known 1, an alien -2 */
static int blast_worth(int x, int y, int z, int power)
{
    int n = 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || (p[8] > ref_of(me)[0x49] && p[9] != 1) || (int8_t)p[2] != z)
            continue;
        const int ux = (int8_t)p[0], uy = (int8_t)p[1];
        const bool hit = (ux == x && uy == y) ||
                         (tc_distance(x, y, ux, uy) <= power / 5 && sees_from(x, y, z, u));
        if (hit)
            n += p[9] == 1 ? -2 : 1;
    }
    return n;
}

/* 0x19710: a grenade primed and thrown at the target or a node near the
 * enemies, by the units it would reach */
static void grenade(void)
{
    const int g = grenade_item();
    if (g < 0)
        return;
    uint8_t *ref = ref_of(me);
    const uint8_t *d = tc_obdata(tc_obpos[g][0]);
    const int power = d ? d[0x16] : 0;
    if (ref[0xc] < ref[0x19] / 2 + keep)
        return;
    int x, y, z;
    if (tgt >= 0) {
        x = tgt_x, y = tgt_y, z = tgt_z;
    } else {
        const int n = throw_node(power);
        if (n < 0)
            return;
        x = tc_nodes[n][0], y = tc_nodes[n][1], z = tc_nodes[n][2];
    }
    if (!tc_ai_throw_aim(me, g, x, y, z))
        return;
    int c = 10 * blast_worth(x, y, z, power);
    if (c <= 0)
        return;
    if (best_weapon(me) < 0)
        c += 35;
    if (ref[0xd] < ref[0x1a] * 2 / 3)
        c += 25;
    if (gs_rand(100) >= c)
        return;
    if (tc_obpos[g][5])
        to_hand(me, g);
    tc_obpos[g][8] = (uint8_t)tc_halfturn; /* goes off at this turn's end */
    ref[0xc] = (uint8_t)(ref[0xc] - ref[0x19] / 4);
    here();
    turn_to(tc_facing(mx, my, x, y));
    react();
    if (!ref[0xd] || !alive(me)) {
        why = 6;
        return;
    }
    tc_ai_throw(me, g, x, y, z);
    if (!ref[0xd] || !alive(me))
        why = 6;
}

/* 0x1add0: the blows at the target beside it, its own (by its strength)
 * or a weapon's, by the damage they would do against its armour */
static void blows(void)
{
    if (tgt < 0)
        return;
    uint8_t *ref = ref_of(me);
    const int w = best_weapon(me);
    const uint8_t *d = w >= 0 ? tc_obdata(tc_obpos[w][0]) : NULL;
    if ((!d || !d[0x2f] || d[0x30]) && !melee)
        return;
    int power, dtype;
    if (!d) {
        power = ref[0x11];
        dtype = 6;
    } else { /* the weapon's blow, whatever it is (0x1aea2) */
        power = d[0x26];
        dtype = d[0x27];
    }
    int c = 10;
    const int eff = power * tc_damage_mod(dtype, ref_of(tgt)[0x37]) / 100;
    if (eff > 50)
        c += (eff - 50) / 2;
    if (tc_spotted_count > 1)
        c -= (tc_spotted_count - 1) * (rifle ? 20 : 5);
    if (ref[0xd] < ref[0x1a] * 2 / 3 && rifle)
        c = 0;
    if (c <= 0)
        return;
    if (ref[0x2c] == 2)
        c += 20;
    if (ref[0x2c] == 0)
        c -= 20;
    if (!rifle)
        c += 25;
    if (gs_rand(100) >= c)
        return;
    if (w >= 0 && !(tc_unipos[me][0xa] & 4) && tc_obpos[w][5])
        to_hand(me, w);
    here();
    const uint8_t *t = tc_unipos[tgt];
    bool next_to = false;
    const int parts = (tc_unipos[me][0xa] & 4) ? 4 : 1;
    for (int q = 0; q < parts && !next_to; ++q) {
        const uint8_t *m = tc_unipos[me + q];
        next_to = tc_distance((int8_t)m[0], (int8_t)m[1], (int8_t)t[0], (int8_t)t[1]) < 4 &&
                  m[2] == t[2];
    }
    if (next_to) {
        why = 0;
    } else {
        const bool kept = keep != 0;
        if (!kept)
            keep = 1;
        reserve = 0;
        walk_on((int8_t)t[0], (int8_t)t[1], (int8_t)t[2]); /* 0x1b107: beside it (0x164e0) */
        if (!kept)
            keep = 0;
    }
    if (why)
        return;
    int chance = ref[0x1a] ? ref[0x38] * ref[0xd] / ref[0x1a] : 0;
    if (d)
        chance = chance * d[0x28] / 100;
    here();
    turn_to(tc_facing(mx, my, (int8_t)t[0], (int8_t)t[1]));
    const int rel = (((ref_of(tgt)[0xa] & 7) - (ref[0xa] & 7)) & 7) / 2;
    static const int8_t sides[4] = {3, 2, 0, 1};
    if (!tc_sees(me, tgt))
        return;
    if (t[9] == 0)
        tc_unipos[me][0xa] |= 1;
    /* 0x1b2d5: a chryssalid's victim, not a big one nor under control, its
     * zombie after the blows (whatever they did, as the original) */
    const bool zombie = ref[0] == 0xb && !(t[0xa] & 4) && !(t[0xa] & 0x40);
    const int tx = (int8_t)t[0], ty = (int8_t)t[1], tz = (int8_t)t[2];
    show();
    /* 0x1ae5e: the blow's sound by the kind, a weapon's the stun rod's */
    int fx = 0x1a;
    if (!d)
        fx = ref[0] == 0xa ? 0x2f : ref[0] == 0xb ? 0x2e : ref[0] == 0xc || ref[0] == 0x11 ? 0x2d : 0x1a;
    tc_zombie_blow = zombie;
    while (ref[0xc] >= 15 && ref[0xd] && alive(tgt) && plat_running()) {
        tc_sound(fx);
        ref[0xc] = (uint8_t)(ref[0xc] - 15);
        if (gs_rand(100) <= chance)
            tc_hurt(tgt, sides[rel], 1, power, dtype, me);
        if (shown)
            tc_draw_screen();
        frame();
    }
    if (ref[0] == 0xa) /* 0x1b45b: the silacoid sets the target's tile on fire */
        tc_ignite(tx, ty, tz, 15);
    tc_zombie_blow = false;
    if (zombie) { /* 0x1b4c3 */
        tc_chryssalid(tgt, true);
        if (shown)
            tc_draw_screen();
    }
    ref[0x70] = 1;
}

/* 0x371b0: a psionic alien, its attack's strength */
static bool psi_able(void)
{
    const uint8_t *ref = ref_of(me);
    psi_power = ref[0x39] * ref[0x25] / 50;
    return ref[0x25] != 0;
}

/* 0x17ba0's 0x73a62: the power of the alien's weapon */
static int weapon_power(void)
{
    const uint8_t *ref = ref_of(me);
    if (ref[0x75] != 0xff)
        return tc_ai_own_power(me);
    const int w = best_weapon(me);
    if (w < 0)
        return 0;
    const uint8_t *d = tc_obdata(tc_obpos[w][0]);
    if (!d)
        return 0;
    if ((int8_t)d[0x1f] != -1 || !d[0x30])
        return d[0x16];
    for (int i = 0; i < TC_ITEMS; ++i)
        if (tc_obpos[i][0] != 0xff && tc_le16(tc_obpos[i] + 6) == w) {
            const uint8_t *c = tc_obdata(tc_obpos[i][0]);
            return c ? c[0x16] : 0;
        }
    return 0;
}

/* the view on the target a while (0x1945a ...) */
static void psi_view(int t)
{
    const uint8_t *p = tc_unipos[t];
    tc_view_on((int8_t)p[0], (int8_t)p[1], (int8_t)p[2]);
    for (int k = 0; k < 5 && plat_running(); ++k) {
        tc_draw_screen();
        gs_input in = {0};
        const uint32_t t0 = plat_ms();
        do {
            plat_poll(&in);
            gs_ui_present(&in);
        } while (plat_running() && (uint32_t)(plat_ms() - t0) < 55);
    }
    shown = false;
}

/* the attack's strength against the target's (0x193d9 / 0x195e9) */
static bool psi_beats(int t, int base)
{
    const uint8_t *p = tc_unipos[t], *r = ref_of(t);
    uint8_t *ref = ref_of(me);
    ref[0xc] = (uint8_t)(ref[0xc] - 25);
    here();
    const int a = psi_power + gs_rand(55) - tc_distance(mx, my, (int8_t)p[0], (int8_t)p[1]) / 2;
    int d = r[0x39] + base;
    if (r[0x25] >= 5)
        d += r[0x25] / 5;
    return d < a;
}

/* 0x195a0: panic: the target's morale down by 10 its bravery, its panic's
 * chance (0x377c0) */
static void psi_panic(int t)
{
    if (psi_beats(t, 10)) {
        uint8_t *r = ref_of(t);
        r[0x3a] = (uint8_t)(r[0x3b] * 10 > r[0x3a] ? 0 : r[0x3a] - r[0x3b] * 10);
        if (!r[0x3c] && r[0x3a] < 50) { /* 0x377c0 */
            if (gs_rand(50) > r[0x3a])
                r[0x3c] = (uint8_t)(gs_rand(2) + 1);
            else if (tc_unipos[t][9] == 0)
                r[0x55]++;
        }
        n_vis = 0;
    }
    psi_view(t);
}

/* 0x19390: mind control: the target the aliens' for its turn (0x37510),
 * full of time units, ambushing, told in a box */
static void psi_control(int t)
{
    const bool won = psi_beats(t, 30);
    psi_view(t);
    if (!won)
        return;
    uint8_t *p = tc_unipos[t], *r = ref_of(t);
    p[0xa] |= 0x40; /* 0x37510 */
    p[9] = (uint8_t)tc_side;
    r[0xc] = r[0x19];
    r[0xf] = (uint8_t)(r[0xf] + r[0x23] > r[0x1b] ? r[0x1b] : r[0xf] + r[0x23]);
    r[0x70] = 0;
    r[0x4a] = AMBUSH;
    r[0x49] = 2;
    r[0x2c] = 2;
    n_vis = 0;
    p[0xa] |= 1;
    tc_draw_screen();
    tc_box(12, 30, 120, 260, 0);
    char name[26];
    memcpy(name, r + 0x56, 25);
    name[25] = 0;
    tc_text_center(160, 0x3c, 1, name, true);
    tc_text_center(160, 0x50, 1, tc_str(75), true);
    gs_input in = {0};
    unsigned held = ~0u;
    const uint32_t t0 = plat_ms();
    while (plat_running() && (uint32_t)(plat_ms() - t0) < 150 * 1000 / 18) {
        plat_poll(&in);
        gs_ui_present(&in);
        if ((in.buttons & ~held) || in.pressed_count)
            break;
        held = in.buttons;
    }
}

/* 0x19160: a psionic attack on the X-COM unit it beats best, when it is
 * worth more than its weapon; panic or mind control by the target's
 * bravery and morale */
static void psi(void)
{
    uint8_t *ref = ref_of(me);
    if (!psi_able() || ref[0xc] <= keep + 25)
        return;
    int best = -1, score = 0;
    here();
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[9] != 0 || (p[0xa] & 4) || (p[0xa] & 0x40) || p[8] > ref[0x49])
            continue;
        const uint8_t *r = ref_of(u);
        const int d = tc_distance(mx, my, (int8_t)p[0], (int8_t)p[1]);
        const int s = psi_power - d / 2 + 55 - r[0x39] - r[0x25] / 5 + gs_rand(50);
        if (s > score)
            score = s, best = u;
    }
    if (!score)
        return;
    const bool go = tgt >= 0 ? score > weapon_power() : gs_rand(120) + 35 < score;
    if (!go)
        return;
    tc_sound(0x1b); /* 0x192d4 */
    if (score < 30) {
        psi_panic(best);
        return;
    }
    const uint8_t *r = ref_of(best);
    int c = r[0x3b] > 6 ? 75 : 60;
    if (r[0x3b] < 4)
        c -= 15;
    if (r[0x3a] < 40)
        c -= 15;
    else if (r[0x3a] - 10 * r[0x3b] < 50)
        c += 15;
    if (!r[0x3a])
        c = 0;
    if (gs_rand(100) < c)
        psi_panic(best);
    else
        psi_control(best);
}

/* 0x15f10: the attack on the target seen, if any */
static bool attack_seen(void)
{
    if (!vis_done)
        n_vis = targets();
    if (blasters) /* 0x1a000 */
        blaster();
    if (grenades && why != 6)
        grenade();
    if (psionic && why != 6)
        psi();
    if (melee && why != 6)
        blows();
    if (!n_vis || !rifle || why == 6)
        return false;
    if (!hide_done)
        find_hiding();
    const bool r = attack();
    if (why == 6)
        ref_of(me)[0x70] = 1;
    return r;
}

static int decide(void);

/* 0x15fd0: from node to node toward the target node while nothing stops it */
static void patrol_walk(bool safe)
{
    uint8_t *ref = ref_of(me);
    const int mt = move_type();
    if (ref[0x46] == 0xff) {
        why = 5;
        return;
    }
    why = 0;
    for (int hops = 0; !why && hops < 40; ++hops) {
        int goal = ref[0x46];
        int cost = node_route(ref[0x45], goal, mt, safe);
        if (!cost) {
            bool s2 = safe;
            ref[0x46] = (uint8_t)pick_node(me);
            for (int k = 0; k < 3; ++k) {
                if (s2 && gs_rand(3) <= ref[0x2c])
                    s2 = false;
                goal = ref[0x46];
                cost = node_route(ref[0x45], goal, mt, s2);
                if (cost)
                    break;
                if (tc_side == 1 && goal < tc_node_count)
                    tc_nodes[goal][0x13] |= 0x10;
                ref[0x46] = pick_n ? picks[gs_rand(pick_n - 1)] : 0xff;
                if (ref[0x46] == 0xff)
                    break;
            }
        }
        if (!cost) {
            why = 5;
            return;
        }
        for (int i = 1; !why && ref[0x45] != goal && i < 21; ++i) {
            const int n = way[i];
            walk_node(n);
            if (!why)
                ref[0x45] = (uint8_t)n;
        }
        if (ref[0x45] != goal)
            return;
        if (tc_side == 1)
            tc_nodes[goal][0x13] |= 0x10;
        if (base_defence() && tc_nodes[goal][0x16]) /* 0x161d3: it stays */
            return;
        ref[0x46] = (uint8_t)pick_node(me);
    }
}

/* to the hiding place (0x72742) or the ambush's (0x9367e), with its time
 * units, the alien's doing done */
static void take_cover(void)
{
    if (tc_side != 1 || why == 6)
        return;
    if (!hide_done)
        find_hiding();
    if (!keep) {
        if (!amb_done)
            find_ambush(false);
        keep = amb_cost;
        attack_seen();
        keep = 0;
    } else {
        attack_seen();
    }
    if ((keep || amb_cost) && why != 6) {
        reserve = 0;
        if (keep)
            hide();
        else
            to_ambush();
    }
    ref_of(me)[0x70] = 1;
}

/* 0x1caf0 */
static void patrol(void)
{
    uint8_t *ref = ref_of(me);
    const bool base = base_defence();
    if (n_spot || n_vis) {
        if (base && ref[0x46] == ref[0x45]) { /* 0x1cb0c: at its node in a base */
            if (!vis_done)
                n_vis = targets();
            if (n_vis)
                attack_place(obj_x, obj_y, obj_z); /* the last facility, as the original */
            else
                ref[0x46] = (uint8_t)pick_node(me);
        }
        if (tc_side == 1 && n_vis && why != 6)
            attack_seen();
        if (keep && why != 6)
            hide();
        if (!(base && ref[0x46] == ref[0x45]) && why != 6)
            patrol_walk(true);
        return;
    }
    if (base && ref[0x46] == ref[0x45]) { /* 0x1cc39: its facility shot at */
        if (base_target()) {
            if (!attack_place(obj_x, obj_y, obj_z)) {
                walk(obj_x, obj_y, obj_z);
                if (why != 6)
                    attack_place(obj_x, obj_y, obj_z);
            }
        } else {
            ref[0x46] = (uint8_t)pick_node(me);
        }
    } else {
        if (tc_side == 1)
            attack_seen();
        if (tc_side == 1)
            pick_up(); /* 0x1cd08 */
        if (why == 0 || why == 5) {
            patrol_walk(false);
            if (why == 3) {
                patrol_walk(true);
                if (why == 3 && tc_side == 1)
                    ref[0x4a] = (uint8_t)decide();
            }
            if (why == 5 && round_no && tc_side == 1)
                ref[0x4a] = (uint8_t)decide();
        }
    }
    if (why == 3 && tc_side == 1 && !vis_done)
        n_vis = targets();
    if (why != 4 && !n_spot && !n_vis)
        return;
    take_cover();
}

/* the step aside (0x418a0) to shoot and back, true when it shot */
static bool peek_shot(void)
{
    uint8_t *ref = ref_of(me);
    bool shot = false;
    find_peek();
    if (!peek_cost)
        return false;
    here();
    const int x0 = mx, y0 = my, z0 = mz;
    keep = peek_cost;
    if (why != 6)
        walk(peek_x, peek_y, z0);
    if (why != 6)
        shot = attack_seen();
    const int dir = ref[0xa];
    if (why != 6)
        walk(x0, y0, z0);
    keep = 0;
    ref[0xa] = (uint8_t)dir;
    return shot;
}

/* 0x1cf30: looking round for a target, else a step aside to shoot and back,
 * then to the ambush's place */
static void ambush(void)
{
    uint8_t *ref = ref_of(me);
    bool shot = false;
    if (n_vis) {
        shot = attack_seen();
        ref[0x46] = 0;
        ref[0x70] = 1;
    }
    if (!shot) {
        for (int k = 0; k < 8; ++k) {
            turn_to((ref[0xa] + 1) & 7);
            if (!vis_done)
                n_vis = targets();
            if (n_vis)
                break;
        }
        if (n_vis) {
            shot = attack_seen();
            ref[0x46] = 0;
            ref[0x70] = 1;
        } else {
            shot = peek_shot();
            if (!shot)
                ref[0x70] = 1;
            if (++ref[0x46] >= 4)
                ref[0x4a] = (uint8_t)decide();
        }
    }
    if (!shot) {
        attack_seen();
        find_ambush(true);
        here();
        if (amb_cost && (amb_x != mx || amb_y != my || amb_z != mz)) {
            walk_on(amb_x, amb_y, amb_z);
            ref[0xa] = (uint8_t)amb_dir;
            if (why == 4)
                attack_seen();
        }
    }
    if (n_spot > 2 || ref[0xd] < ref[0x1a] * 2 / 3 || (n_known && gs_rand(100) < 10) ||
        (tc_unipos[me][0xa] & 0x40)) {
        ref[0x4a] = (uint8_t)decide();
        if (tc_unipos[me][0xa] & 0x40)
            ref[0x70] = 0;
    }
}

/* hiding after being seen or shot at (0x1d7d3 ...) */
static void cover_after(void)
{
    if (keep) {
        if (why != 6)
            hide();
    } else {
        if (!amb_done)
            find_ambush(false);
        if (amb_cost && why != 6)
            to_ambush();
    }
}

/* the fight's node again by its aggression (0x1d322) */
static void renode(int target)
{
    uint8_t *ref = ref_of(me);
    if (gs_rand(3) > ref[0x2c]) {
        const int n = node_at(target);
        if (n >= 0)
            ref[0x45] = (uint8_t)n;
    }
}

/* 0x1d1b0: at the target from a node with a line of fire to it */
static void combat(void)
{
    uint8_t *ref = ref_of(me);
    int target = ref[0x46];
    bool shot = false;
    if (target >= TC_UNITS || !(tc_unipos[target][0xa] & 2) || tc_unipos[target][8] > ref[0x49]) {
        ref[0x4a] = (uint8_t)decide();
        if (ref[0x4a] == COMBAT)
            target = ref[0x46];
    }
    if (ref[0x4a] != COMBAT || target >= TC_UNITS)
        return;
    reserve = 0;
    if (n_vis) {
        shot = attack_seen();
        cover_after();
        renode(target);
        ref[0x70] = 1;
    }
    if (!shot && why != 6) {
        if (n_spot && !n_vis) {
            shot = peek_shot();
            if (peek_cost)
                ref[0x70] = 1;
        }
        if (why != 6)
            attack_seen();
        if (!shot && why != 6) { /* 0x1d47c: to the node at the target */
            const int at = ref[0x45] < tc_node_count ? ref[0x45] : 0;
            const uint8_t *d = tc_nodes[at];
            if (!(sees_from(d[0], d[1], d[2], target) && fire_from(d[0], d[1], d[2], target))) {
                const int n = node_at(target);
                if (n < 0)
                    ref[0x4a] = (uint8_t)decide();
                else
                    ref[0x45] = (uint8_t)n;
            }
            if (ref[0x4a] == COMBAT) {
                const int goal = ref[0x45];
                here();
                const int from = nearest_node(mx, my, mz);
                int cost = 0;
                if (from >= 0) {
                    const int mt = move_type();
                    if (ref[0x2c] < 2) {
                        cost = node_route(from, goal, mt, true);
                        if (!cost)
                            cost = node_route(from, goal, mt, false);
                    } else {
                        cost = node_route(from, goal, mt, false);
                    }
                }
                if (cost) {
                    why = 0;
                    int cur = from;
                    for (int i = 1; cur != goal && i < 21; ++i) {
                        cur = way[i];
                        walk_node(cur);
                        if (why)
                            break;
                    }
                }
                if (!vis_done)
                    n_vis = targets();
                if (n_vis) {
                    bool s2 = false;
                    if (why != 6)
                        s2 = attack_seen();
                    if (!s2)
                        ref[0x70] = 1;
                    renode(target);
                } else if (peek_shot() || peek_cost) {
                    ref[0x70] = 1;
                }
            }
        }
    }
    if (why == 4) {
        if (!hide_done)
            find_hiding();
        cover_after();
        ref[0x70] = 1;
    }
    if (why == 5)
        ref[0x4a] = (uint8_t)decide();
}

/* 0x1b510: away from the enemies from node to node, hiding (its walks with
 * 0x7274a set) */
static void escape_walks(void)
{
    uint8_t *ref = ref_of(me);
    if ((!n_spot || !n_known) && tc_side == 1)
        pick_up(); /* 0x1b536 */
    here();
    n_spot = spotters(mx, my, mz);
    if (n_spot || n_vis) {
        const int kept = reserve;
        reserve = 0;
        if (!hide_done)
            find_hiding();
        if (keep)
            hide();
        reserve = kept < ref[0xc] ? kept : ref[0xc];
    }
    if (why && !(why == 3 && n_spot))
        return;
    here();
    if (nearest_node(mx, my, mz) < 0)
        return;
    n_spot = spotters(mx, my, mz);
    if (n_spot)
        reserve = 0;
    int best = -1, last = -1;
    for (int hops = 0; hops < 40; ++hops) {
        if (why && !(why == 3 && n_spot && last == -1))
            break;
        last = best;
        here();
        const int from = nearest_node(mx, my, mz);
        if (from < 0)
            break;
        best = from;
        const uint8_t *fn = tc_nodes[from];
        int far = enemy_dist(fn[0], fn[1], fn[2]);
        const int far_me = enemy_dist(mx, my, mz);
        for (int k = 0; k < 5; ++k) {
            const int ln = link_node(from, k);
            if (ln == 0xff)
                continue;
            const uint8_t *d = tc_nodes[ln];
            if (!tc_route_cost(me, d[0], d[1], d[2]))
                continue;
            int fx, fy, fz;
            tc_route_first(&fx, &fy, &fz);
            if (spotters(d[0], d[1], d[2]) && !n_spot)
                continue;
            const int e = enemy_dist(d[0], d[1], d[2]);
            if (e <= far || ln == last)
                continue;
            if (enemy_dist(fx, fy, fz) < far_me) /* its way's first step nearer them */
                continue;
            best = ln, far = e;
        }
        const uint8_t *d = tc_nodes[best];
        if (d[0] == mx && d[1] == my && d[2] == mz) {
            ref[0x70] = 1;
            break;
        }
        walk_node(best);
        if (why == 5) {
            if (tc_side == 1)
                ref[0x4a] = (uint8_t)decide();
            break;
        }
    }
    if (why == 3 && tc_side == 1 && !vis_done)
        n_vis = targets();
    if (why != 4 && !n_vis)
        return;
    take_cover();
}

static void escape(void)
{
    no_stop = true;
    escape_walks();
    no_stop = false;
}

/* 0x1c9d0: a known enemy, the nearest give or take 20; -1 */
static int any_enemy(void)
{
    int t = -1, score = -100;
    here();
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!alive(u) || p[9] == 1 || p[8] > ref_of(me)[0x49])
            continue;
        const int s = gs_rand(20) - tc_distance(mx, my, (int8_t)p[0], (int8_t)p[1]);
        if (s > score)
            score = s, t = u;
    }
    return t;
}

/* 0x1c190: the mode by the odds */
static int decide(void)
{
    uint8_t *ref = ref_of(me);
    int patrol_o = 30, ambush_o = 12, combat_o = 20, escape_o = 15;
    const int was = ref[0x4a];
    here();
    n_spot = spotters(mx, my, mz);
    if (!vis_done)
        n_vis = targets();
    n_known = known_count();
    if (n_spot && !hide_done)
        find_hiding();
    if (rifle)
        find_ambush(true);
    else
        amb_cost = 0;
    if (!rifle) {
        ambush_o = 0;
        if (melee) {
            combat_o = combat_o * 130 / 100;
            escape_o = escape_o * 80 / 100;
        }
    }
    if (!n_known)
        escape_o = combat_o = 0;
    if (n_known == 1)
        combat_o = combat_o * 120 / 100;
    if (was == PATROL)
        patrol_o = patrol_o * (why == 5 ? 50 : 110) / 100;
    if (was == AMBUSH)
        ambush_o = ambush_o * 110 / 100;
    if (was == COMBAT)
        combat_o = combat_o * 110 / 100;
    if (was == ESCAPE)
        escape_o = escape_o * 110 / 100;
    const int hp = ref[0xd], hpmax = ref[0x1a];
    if (hpmax / 3 > hp) {
        escape_o = escape_o * 170 / 100;
        combat_o = combat_o * 60 / 100;
        ambush_o = ambush_o * 75 / 100;
    } else if (hpmax * 2 / 3 > hp) {
        escape_o = escape_o * 140 / 100;
        combat_o = combat_o * 80 / 100;
        ambush_o = ambush_o * 80 / 100;
    } else if (hp < hpmax) {
        escape_o = escape_o * 110 / 100;
    }
    if (ref[0x2c] == 0) {
        escape_o = escape_o * 140 / 100;
        combat_o = combat_o * 70 / 100;
    }
    if (ref[0x2c] == 1)
        ambush_o = ambush_o * 110 / 100;
    if (ref[0x2c] == 2) {
        combat_o = combat_o * 140 / 100;
        escape_o = escape_o * 70 / 100;
    }
    if (was == COMBAT) {
        const int t = ref[0x46];
        if (t >= TC_UNITS || !(tc_unipos[t][0xa] & 2))
            ambush_o = ambush_o * 150 / 100;
    }
    if (n_spot) {
        escape_o = escape_o * (10 * n_spot + 100) / 100;
        combat_o = combat_o * (5 * n_spot + 100) / 100;
    } else {
        escape_o /= 2;
    }
    if (n_vis)
        combat_o = combat_o * (10 * n_vis + 100) / 100;
    if (amb_cost)
        ambush_o = ambush_o * 170 / 100;
    if (base_defence()) { /* 0x1c634 */
        escape_o = escape_o * 75 / 100;
        ambush_o = ambush_o * 60 / 100;
    }
    int mode;
    const int r = gs_rand(patrol_o + combat_o + ambush_o + escape_o) + 1;
    if (r <= escape_o)
        mode = ESCAPE;
    else if (r <= escape_o + ambush_o)
        mode = AMBUSH;
    else if (r <= escape_o + ambush_o + combat_o)
        mode = COMBAT;
    else
        mode = PATROL;
    if (all_known)
        mode = COMBAT;
    if (mode == COMBAT) {
        const int t = tgt >= 0 ? tgt : any_enemy();
        const int n = t >= 0 ? node_at(t) : -1;
        if (n < 0) {
            mode = PATROL;
        } else {
            ref[0x45] = (uint8_t)n;
            ref[0x46] = (uint8_t)t;
        }
    }
    if (mode == PATROL) {
        here();
        const int n = nearest_node(mx, my, mz);
        if (n < 0) {
            mode = AMBUSH;
        } else {
            ref[0x45] = (uint8_t)n;
            ref[0x46] = (uint8_t)pick_node(me);
        }
    }
    if (mode == AMBUSH) {
        here();
        const uint8_t *t = tc_map + (size_t)tile_i(mx, my, mz) * 4;
        if (tc_mcds[t[0]].rec[0x22]) { /* not on a lift */
            mode = PATROL;
        } else {
            ref[0x46] = 0;
            if (amb_cost)
                to_ambush();
        }
    }
    return mode;
}

/* 0x15a70: the unit's doing this turn */
static void unit_ai(int u)
{
    uint8_t *ref = ref_of(u);
    me = u;
    here();
    shown = !(tc_unipos[me][0xa] & 1);
    show();
    if (ref[0x2c] == 0)
        reserve = ref[0x19] / 2;
    else if (ref[0x2c] == 1)
        reserve = ref[0x19] * 2 / 5;
    else
        reserve = ref[0x19] / 3;
    hide_done = amb_done = vis_done = false;
    keep = 0;
    why = 0;
    n_spot = spotters(mx, my, mz);
    n_known = known_count();
    int pct[3];
    rifle = best_weapon(me) >= 0 || tc_ai_weapon(me, pct);
    melee = false;
    if (!rifle)
        reserve = ref[0x19] / 4;
    if ((ref[0] >= 10 && ref[0] <= 12) || ref[0] == 0x11) { /* the fighting ones */
        melee = true;
        rifle = false;
    }
    if (ref[0x75] != 0xff)
        rifle = true;
    grenades = grenade_item() >= 0;
    blasters = launcher_item() >= 0;
    psionic = psi_able();
    n_vis = targets(); /* the original's 0x18280 before these, with the last unit's */
    if (n_spot)
        find_hiding();
    const int mode = ref[0x4a];
    bool again = false;
    if (mode == ESCAPE)
        again = (!n_spot || !n_known) && tc_side == 1;
    else if (mode == PATROL)
        again = n_spot || n_vis || (n_known && gs_rand(100) < 10);
    else if (mode == COMBAT && !all_known) {
        const int t = ref[0x46];
        again = n_spot > 2 || ref[0x1a] * 2 / 3 > ref[0xd] || t >= TC_UNITS ||
                !(tc_unipos[t][0xa] & 2) || tc_unipos[t][8] > ref[0x49];
    } else if (mode == AMBUSH)
        again = !rifle;
    if (again)
        ref[0x4a] = (uint8_t)decide();
    if (all_known && ref[0x4a] != COMBAT)
        ref[0x4a] = (uint8_t)decide();
    bool done = false;
    for (int k = 0; !done && k < 3 && plat_running(); ++k) {
        switch (ref[0x4a]) {
        case PATROL: patrol(); break;
        case AMBUSH: ambush(); break;
        case COMBAT: combat(); break;
        case ESCAPE: escape(); break;
        default: ref[0x4a] = (uint8_t)decide(); break;
        }
        if (why == 1 || why == 2 || why == 6)
            ref[0x70] = 1;
        if (ref[0x70] || why == 3 || why == 4 || why == 5)
            done = true;
        if (!ref[0xd] || !(tc_unipos[me][0xa] & 2))
            done = true;
    }
    keep = 0;
    if ((ref[0x70] || round_no == 1) && alive(me)) /* 0x15ec6 */
        look_round();
}

/* 0x33309: an alien placed at its node, the node it goes to */
void tc_ai_start(int u, int node)
{
    uint8_t *ref = ref_of(u);
    if (!load())
        return;
    ref[0x46] = 0xff;
    ref[0x45] = (uint8_t)node;
    me = u;
    link_exits();
    ref[0x46] = (uint8_t)pick_node(u);
    arm(u);
}

/* ---- weapons on the ground (0x190b0) ---- */

/* the cells of the alien's 25 its items leave free */
static int cells_free(void)
{
    int n = 25;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        const uint8_t *d = o[0] != 0xff && (int8_t)o[4] == me ? tc_obdata(o[0]) : NULL;
        if (d)
            n -= d[0x18] * d[0x19];
    }
    return n;
}

/* 0x185f0, 0x18650: of the first 50 items on the ground the aliens have
 * seen, the one of most value (OBDATA 0x2d) over its distance + 1; -1 */
static int ground_best(void)
{
    int best = -1, score = 0, n = 0;
    for (int i = 0; i < TC_ITEMS && n < 50; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff || o[4] != 0xff || !(o[0xc] & 2))
            continue;
        n++;
        const uint8_t *d = tc_obdata(o[0]);
        if (!d)
            continue;
        const int v = d[0x2d] / (tc_distance(mx, my, (int8_t)o[1], (int8_t)o[2]) + 1);
        if (v > score)
            score = v, best = i;
    }
    return best;
}

/* 0x18e60: worth the walk with no target: a weapon with rounds (its own,
 * loaded or a clip of the alien's), a clip for its weapon, room for it;
 * its value less the distance over 5 */
static bool worth_taking(int i)
{
    const uint8_t *o = tc_obpos[i], *d = tc_obdata(o[0]);
    if (!d)
        return false;
    int v = 0;
    if (tgt < 0) {
        v = d[0x2d];
        if (d[0x30]) {
            bool ok = (int8_t)d[0x1f] != -1;
            for (int k = 0; k < TC_ITEMS && !ok; ++k)
                ok = tc_obpos[k][0] != 0xff && tc_le16(tc_obpos[k] + 6) == i && tc_obpos[k][8];
            for (int k = 0; k < TC_ITEMS && !ok; ++k)
                ok = tc_obpos[k][0] != 0xff && (int8_t)tc_obpos[k][4] == me &&
                     ammo_for(d, tc_obpos[k][0]);
            if (!ok)
                v = 0;
        }
        if (d[0x31]) {
            bool ok = false;
            for (int k = 0; k < TC_ITEMS && !ok; ++k) {
                const uint8_t *c = tc_obpos[k];
                const uint8_t *cd = c[0] != 0xff && (int8_t)c[4] == me ? tc_obdata(c[0]) : NULL;
                ok = cd && ammo_for(cd, o[0]);
            }
            if (!ok)
                v = 0;
        }
        if (v && cells_free() < d[0x18] * d[0x19])
            v = 0;
    }
    return v - tc_distance(mx, my, (int8_t)o[1], (int8_t)o[2]) > 5;
}

/* 0x18710: the item at the alien's feet taken to its belt (6 time units) */
static bool take(int i)
{
    uint8_t *o = tc_obpos[i], *ref = ref_of(me);
    const uint8_t *d = tc_obdata(o[0]);
    here();
    if ((int8_t)o[1] != mx || (int8_t)o[2] != my || (int8_t)o[3] != mz || o[4] != 0xff || !d)
        return false;
    if (ref[0xc] < 6 || cells_free() < d[0x18] * d[0x19])
        return false;
    o[4] = (uint8_t)me;
    o[5] = 2;
    ref[0xc] = (uint8_t)(ref[0xc] - 6);
    return true;
}

/* 0x190b0: an alien (not of the fighting kinds) to a weapon or clip on the
 * ground worth it, taken, its best weapon in hand and loaded */
static void pick_up(void)
{
    if (ref_of(me)[0] >= 9)
        return;
    here();
    const int i = ground_best();
    if (i < 0 || !worth_taking(i))
        return;
    const bool s = no_stop;
    no_stop = false;
    walk((int8_t)tc_obpos[i][1], (int8_t)tc_obpos[i][2], (int8_t)tc_obpos[i][3]);
    no_stop = s;
    if (why || !take(i))
        return;
    const int w = best_weapon(me);
    if (w < 0)
        return;
    if (tc_obpos[w][5])
        to_hand(me, w);
    if (!loaded(w))
        load_clip(me, w);
}

/* ---- the blaster launcher (0x1a000) ---- */

static int pts[11][3], pts_n;  /* 0x935b6 ...: the waypoints after the eye, 0x74864 */

/* 0x1a3d0: the alien's launcher (OBDATA 0x33 1), -1 */
static int launcher_item(void)
{
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        const uint8_t *d = o[0] != 0xff && (int8_t)o[4] == me ? tc_obdata(o[0]) : NULL;
        if (d && d[0x33] == 1)
            return i;
    }
    return -1;
}

/* 0x1a440: the bomb loaded in it, else (the last of) the alien's own; -1 */
static int launcher_ammo(int l)
{
    const uint8_t *d = tc_obdata(tc_obpos[l][0]);
    int a = -1;
    for (int i = 0; i < TC_ITEMS; ++i) {
        const uint8_t *o = tc_obpos[i];
        if (o[0] == 0xff)
            continue;
        if (tc_le16(o + 6) == l)
            return i;
        if ((int8_t)o[4] == me && d && ammo_for(d, o[0]))
            a = i;
    }
    return a;
}

/* a waypoint at a tile's middle, 8 voxels under its top */
static void pt_add(int x, int y, int z)
{
    if (pts_n < 10) {
        pts[pts_n][0] = y * 16 + 8;
        pts[pts_n][1] = x * 16 + 8;
        pts[pts_n][2] = z * 24 + 8;
    }
    pts_n++;
}

/* 0x1a800: the waypoints from the node nearest the alien it sees, along the
 * route to goal (0x40a20) till a node seeing the unit, then the unit's
 * place; 100 less 10 a waypoint when the missile would get there, 0 */
static int blaster_way(int goal, int u)
{
    here();
    int s = -1, bd = 100;
    for (int i = 0; i < tc_node_count; ++i) {
        const uint8_t *n = tc_nodes[i];
        const int d = tc_distance(mx, my, n[0], n[1]);
        if (d < bd && tc_los(mx, my, mz, n[0], n[1], n[2]))
            bd = d, s = i;
    }
    if (s < 0)
        return 0;
    pts_n = 0;
    int last = goal;
    if (s != goal) {
        if (!node_route(s, goal, move_type(), false))
            return 0;
        const uint8_t *w1 = tc_nodes[way[1]];
        int i = tc_los(mx, my, mz, w1[0], w1[1], w1[2]) ? 1 : 0;
        for (; i < 21; ++i) {
            const int n = way[i];
            const uint8_t *d = tc_nodes[n];
            pt_add(d[0], d[1], d[2]);
            last = n;
            if (n == goal || sees_from(d[0], d[1], d[2], u) || pts_n >= 8)
                break;
        }
    } else {
        pt_add(tc_nodes[goal][0], tc_nodes[goal][1], tc_nodes[goal][2]);
    }
    const uint8_t *p = tc_unipos[u], *ln = tc_nodes[last];
    const int tx = (int8_t)p[0], ty = (int8_t)p[1], tz = (int8_t)p[2];
    if (ln[0] != tx || ln[1] != ty || ln[2] != tz)
        pt_add(tx, ty, tz);
    if (pts_n > 8)
        return 0;
    return tc_ai_blaster_way(me, (const int (*)[3])pts, pts_n, tx, ty, tz) ? 100 - pts_n * 10 : 0;
}

/* 0x1a630: of the enemies known, by the node nearest each that sees it,
 * the one the missile gets to with the fewest waypoints; its waypoints
 * kept (the original keeps the last one tried's) */
static int blaster_target(void)
{
    int best = -1, bv = 0, keep_pts[11][3], keep_n = 0;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[8] > ref_of(me)[0x49] || p[9] == 1)
            continue;
        int n = -1, nd = 100;
        for (int i = 0; i < tc_node_count; ++i) {
            const uint8_t *d = tc_nodes[i];
            const int dd = tc_distance(d[0], d[1], (int8_t)p[0], (int8_t)p[1]);
            if (dd < nd && sees_from(d[0], d[1], d[2], u))
                nd = dd, n = i;
        }
        if (n < 0)
            continue;
        const int v = blaster_way(n, u);
        if (v > bv) {
            bv = v, best = u;
            memcpy(keep_pts, pts, sizeof(keep_pts));
            keep_n = pts_n;
        }
    }
    memcpy(pts, keep_pts, sizeof(pts));
    pts_n = keep_n;
    return best;
}

/* 0x1a000: a blaster bomb at the target seen, else by waypoints at an
 * enemy known, by the units its blast would reach */
static void blaster(void)
{
    const int l = launcher_item();
    if (l < 0)
        return;
    const int a = launcher_ammo(l);
    if (a < 0)
        return;
    uint8_t *ref = ref_of(me);
    const uint8_t *ad = tc_obdata(tc_obpos[a][0]);
    if (!ad)
        return;
    const int power = ad[0x16];
    int cost = ref[0x19] * ad[0x24] / 100;
    if (tc_obpos[l][5])
        cost += 3;
    if (tc_le16(tc_obpos[a] + 6) == -1)
        cost += 15;
    if (ref[0xc] < cost + keep)
        return;
    int tx, ty, tz;
    if (tgt >= 0) {
        const uint8_t *p = tc_unipos[tgt], *r = ref_of(tgt);
        tx = (int8_t)p[0], ty = (int8_t)p[1], tz = (int8_t)p[2];
        pts[0][0] = ty * 16 + 8;
        pts[0][1] = tx * 16 + 8;
        pts[0][2] = tz * 24 + (int8_t)r[0x2f] - ((r[0x78] & 0x40) ? r[0x32] : r[0x31]) + 0x19 - r[0x33];
        pts_n = 1;
        if (!tc_ai_blaster_way(me, (const int (*)[3])pts, 1, tx, ty, tz))
            return;
    } else {
        const int u = blaster_target();
        if (u < 0)
            return;
        tx = (int8_t)tc_unipos[u][0], ty = (int8_t)tc_unipos[u][1], tz = (int8_t)tc_unipos[u][2];
    }
    int c = 10 * blast_worth(tx, ty, tz, power);
    if (c <= 0)
        return;
    const int w = best_weapon(me);
    if (w < 0 || w == l)
        c += 35;
    if (ref[0xd] < ref[0x1a] * 2 / 3)
        c += 25;
    if (gs_rand(100) >= c)
        return;
    if (tc_obpos[l][5])
        to_hand(me, l);
    if (tc_le16(tc_obpos[a] + 6) == -1)
        load_clip(me, l);
    here();
    turn_to(tc_facing(mx, my, tx, ty));
    if (tc_le16(tc_obpos[a] + 6) == -1 || !alive(me))
        return;
    const bool seen = (tc_unipos[me][0xa] & 1) != 0;
    if (seen)
        tc_view_on(mx, my, mz);
    else
        tc_view_on(tx, ty, tz);
    ref[0xc] = (uint8_t)(ref[0xc] - ref[0x19] * ad[0x24] / 100);
    tc_obpos[a][0] = 0xff; /* the bomb gone */
    tc_ai_blaster(me, tc_obpos[l][0], power, (const int (*)[3])pts, pts_n, seen);
    if (!seen && !shown)
        tc_hidden_movement();
    if (!ref[0xd] || !alive(me))
        why = 6;
}

/* ---- the civilians' turn on a terror site (0x1da80) ---- */

/* 0x1dc40: a civilian away to hiding or from node to node */
static void civilian(int u)
{
    uint8_t *ref = ref_of(u);
    me = u;
    here();
    const int s_why = why;
    reserve = 0, why = 0, keep = 0;
    hide_done = amb_done = vis_done = false;
    rifle = melee = grenades = psionic = blasters = false;
    n_spot = spotters(mx, my, mz);
    n_vis = targets();
    if (n_spot || n_vis)
        find_hiding();
    ref[0x4a] = PATROL;
    if (n_spot) {
        if (keep)
            walk_on(hide_x, hide_y, mz);
        else
            no_stop = true;
    }
    int prev = why;
    bool done = false;
    for (int k = 0; !done && k < 2 && plat_running(); ++k) {
        why = prev;
        patrol();
        prev = why;
        no_stop = false;
        if (why && why != 4)
            done = true;
        if (why == 4 || why == 3) {
            if (!hide_done)
                find_hiding();
            if (keep) {
                walk_on(hide_x, hide_y, mz);
                done = true;
            }
        }
        if (ref[0x70])
            done = true;
        if (!ref[0xd] || !(tc_unipos[me][0xa] & 2))
            break;
    }
    no_stop = false;
    why = s_why;
}

static void civilians(void)
{
    for (int u = 0; u < TC_UNITS; ++u)
        if (tc_unipos[u][9] != 0)
            tc_unipos[u][0xa] &= ~1;
    for (int u = 0; u < TC_UNITS; ++u)
        if (tc_unipos[u][9] == 0 && (tc_unipos[u][0xa] & 2))
            tc_sight(u);
    tc_side = 2;
    tc_bodies_turn(2); /* 0x29880 */
    for (int u = 0; u < TC_UNITS; ++u) { /* their figures as at a turn's start */
        uint8_t *p = tc_unipos[u], *r = ref_of(u);
        if (p[9] != 2 || !(p[0xa] & 2))
            continue;
        if (p[8] != 0xff)
            p[8]++;
        int wounds = 0;
        for (int k = 0; k < 6; ++k)
            wounds += r[0x3f + k];
        if (wounds >= r[0xd])
            tc_unit_down(u, true);
        else
            r[0xd] = (uint8_t)(r[0xd] - wounds);
        if ((p[0xa] & 2) && r[0xe] >= r[0xd])
            tc_unit_down(u, false);
        if (r[0xe])
            r[0xe]--;
        r[0xc] = (uint8_t)(r[0x19] * (100 - 10 * (r[0x43] + r[0x44])) / 100);
        const int e = r[0xf] + (100 - 10 * r[0x42]) * r[0x23] / 100;
        r[0xf] = (uint8_t)(e > r[0x1b] ? r[0x1b] : e);
        r[0x3e] = 0;
        tc_sight(u);
    }
    for (int u = 0; u < TC_UNITS && plat_running(); ++u) {
        if (tc_unipos[u][9] != 2 || !(tc_unipos[u][0xa] & 2))
            continue;
        tc_sight(u);
        tc_acting = u;
        civilian(u);
        tc_acting = -1;
        if (shown) {
            tc_hidden_movement();
            shown = false;
        }
    }
    tc_side = 1;
}

/* 0x1de80: at its turn's end the alien faces the nearest X-COM unit it
 * knows (its distance, 3 a level), when it sees it; else the way it would
 * come: by the node route between the nodes nearest each (0x1bb70, 0x40a20)
 * the node before the first the alien sees, the steps toward it (0x3a610)
 * the alien sees, the last of them */
static void look_round(void)
{
    uint8_t *ref = ref_of(me);
    here();
    int best = -1, bd = 0xff;
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        if (!(p[0xa] & 2) || p[9] != 0 || p[8] > ref[0x49])
            continue;
        const int d = tc_distance(mx, my, (int8_t)p[0], (int8_t)p[1]) + 3 * abs(mz - (int8_t)p[2]);
        if (d < bd)
            bd = d, best = u;
    }
    if (best < 0)
        return;
    const uint8_t *t = tc_unipos[best];
    int fx = (int8_t)t[0], fy = (int8_t)t[1];
    if (!sees_from(mx, my, mz, best)) {
        const int from = nearest_node(mx, my, mz);
        const int s_me = me;
        me = best;
        const int goal = nearest_node((int8_t)t[0], (int8_t)t[1], (int8_t)t[2]);
        me = s_me;
        here();
        if (from < 0 || goal < 0 || !node_route(from, goal, move_type(), false))
            return;
        int i = 0;
        for (; i < 21; ++i) {
            const uint8_t *d = tc_nodes[way[i]];
            if (tc_los(mx, my, mz, d[0], d[1], d[2]) || way[i] == goal)
                break;
        }
        if (i == 0)
            i = 1;
        const uint8_t *d = tc_nodes[way[i - 1]];
        if (!tc_route_cost(me, d[0], d[1], d[2]))
            return;
        bool any = false;
        int x, y, z;
        for (int k = 0; tc_route_at(k, &x, &y, &z); ++k) {
            if (!tc_los(mx, my, mz, x, y, z))
                break;
            fx = x, fy = y, any = true;
        }
        if (!any)
            return;
    }
    if (fx != mx || fy != my)
        ref[0xa] = (uint8_t)tc_facing(mx, my, fx, fy);
}

/* 0x156f0: the aliens' turn */
void tc_ai_turn(void)
{
    if (!load()) {
        tc_hidden_movement();
        return;
    }
    const int s_reserve = tc_reserve;
    tc_reserve = 0;
    tc_cursor_on = 0;
    tc_hidden_movement();
    shown = false;
    for (int i = 0; i < 250; ++i)
        danger[i] = -1;
    link_exits();
    int aliens = 0;
    tc_side = 0; /* 0x723ec 0: X-COM's units' sight */
    for (int u = 0; u < TC_UNITS; ++u) {
        const uint8_t *p = tc_unipos[u];
        ref_of(u)[0x70] = 0;
        if (p[9] == 0 && alive(u))
            tc_sight(u);
        if (p[9] == 1 && alive(u))
            aliens++;
    }
    tc_side = 1;
    if ((tc_turn > 10 && aliens <= 2) || tc_turn > 20) {
        all_known = true;
        for (int u = 0; u < TC_UNITS; ++u) {
            tc_unipos[u][8] = 0;
            tc_unipos[u][0xa] |= 1;
        }
    }
    for (round_no = 0; round_no < 2 && plat_running(); ++round_no) {
        for (int u = 0; u < TC_UNITS && plat_running(); ++u) {
            const uint8_t *p = tc_unipos[u];
            if (!(p[0xa] & 2) || p[9] != 1 || ((p[0xa] & 4) && (p[0xa] & 0x18)))
                continue;
            if (ref_of(u)[0x70])
                continue;
            for (int k = 0; k < TC_UNITS; ++k) /* 0x2b820 */
                tc_unipos[k][0xa] &= 0x7f;
            tc_sight(u);
            tc_acting = u;
            unit_ai(u);
            tc_acting = -1;
            if (shown) {
                tc_hidden_movement();
                shown = false;
            }
        }
    }
    if (tc_le16(tc_mission + 0x14) == 1) /* 0x159e8: a terror site */
        civilians();
    me = -1;
    tc_reserve = s_reserve;
    tc_cursor_on = 1;
    tc_selected = -1;
}
