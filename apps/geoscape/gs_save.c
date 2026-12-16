/*
 * Native GEOSCAPE: the game's clock and the saved game's files.
 *
 * A saved game is the 27 files of GAME_N (or MISSDAT) as the original
 * writes them; they are held in memory as they are and written back so.
 * IGLOB.DAT (int32 each): month (0..11), weekday (0 = Sunday), day, hour,
 * minute, second, then the counts made again before each writing
 * (iglob_counts); SAVEINFO.DAT: 0x02 the name, 0x1C year, month, day, hour,
 * minute (uint16), 0x26 the battle flag; UIGLOB.DAT 0x16: the year.
 *
 * UP.DAT (12 bytes an entry of the UFOpaedia) is 1356 bytes in this release
 * and 1392 in the later ones; the original reads its own 1356 and writes
 * those, and so does this one.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gs_file gs_state[GS_F_COUNT];

const char *const gs_state_names[GS_F_COUNT] = {
    "ACTS.DAT", "AKNOW.DAT", "ALIEN.DAT", "ASTORE.DAT", "BASE.DAT", "BPROD.DAT",
    "CRAFT.DAT", "DIPLOM.DAT", "FACIL.DAT", "IGLOB.DAT", "INTER.DAT", "LEASE.DAT",
    "LIGLOB.DAT", "LOC.DAT", "MISSIONS.DAT", "PRODUCT.DAT", "PROJECT.DAT",
    "PURCHASE.DAT", "RESEARCH.DAT", "SAVEINFO.DAT", "SOLDIER.DAT", "TRANSFER.DAT",
    "UIGLOB.DAT", "UP.DAT", "XBASES.DAT", "XCOM.DAT", "ZONAL.DAT",
};

/* the sizes the original writes; a file of another size is not this game's */
static const uint16_t state_sizes[GS_F_COUNT] = {
    84, 495, 1488, 600, 2336, 2800, 5200, 576, 272, 60, 568, 180, 148, 1000,
    672, 630, 2304, 1820, 2112, 40, 17000, 800, 48, 1356, 48, 1488, 12,
};

static int month_days(int month, int year)
{
    static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 1 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))
        return 29;
    return days[month];
}

void gs_time_step(gs_time *t, int seconds)
{
    t->second += seconds;
    while (t->second >= 60) {
        t->second -= 60;
        if (++t->minute < 60)
            continue;
        t->minute = 0;
        if (++t->hour < 24)
            continue;
        t->hour = 0;
        t->weekday = (t->weekday + 1) % 7;
        if (++t->day <= month_days(t->month, t->year))
            continue;
        t->day = 1;
        if (++t->month < 12)
            continue;
        t->month = 0;
        ++t->year;
    }
}

static void files_free(gs_file *files)
{
    for (int i = 0; i < GS_F_COUNT; ++i) {
        free(files[i].data);
        files[i] = (gs_file){0};
    }
}

bool gs_state_loaded(void)
{
    return gs_state[GS_F_IGLOB].data != NULL;
}

/* Reads a saved game; the one held before stays if this one is not good. */
bool gs_state_load(const char *dir)
{
    char path[80];
    gs_file files[GS_F_COUNT] = {{0}};
    for (int i = 0; i < GS_F_COUNT; ++i) {
        size_t size = 0;
        snprintf(path, sizeof(path), "%s/%s", dir, gs_state_names[i]);
        files[i].data = gs_load_file(path, &size);
        files[i].size = (uint32_t)size;
        if (i == GS_F_UP && size == 1392) /* a later release's: cut to ours */
            files[i].size = (uint32_t)(size = state_sizes[i]);
        if (!files[i].data || size != state_sizes[i]) {
            files_free(files);
            return false;
        }
    }
    const uint8_t *ig = files[GS_F_IGLOB].data;
    const int32_t month = gs_le32(ig), weekday = gs_le32(ig + 4), day = gs_le32(ig + 8);
    const int32_t hour = gs_le32(ig + 12), minute = gs_le32(ig + 16), second = gs_le32(ig + 20);
    if (month < 0 || month > 11 || weekday < 0 || weekday > 6 || day < 1 || day > 31 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        files_free(files);
        return false;
    }
    files_free(gs_state);
    memcpy(gs_state, files, sizeof(files));
    return true;
}

/* All the files at their sizes, zero-filled (a new game is built in them). */
bool gs_state_blank(void)
{
    gs_file files[GS_F_COUNT] = {{0}};
    for (int i = 0; i < GS_F_COUNT; ++i) {
        files[i].data = calloc(1, state_sizes[i]);
        files[i].size = state_sizes[i];
        if (!files[i].data) {
            files_free(files);
            return false;
        }
    }
    files_free(gs_state);
    memcpy(gs_state, files, sizeof(files));
    return true;
}

/* IGLOB.DAT's counts, made again from LOC.DAT before each writing, as the
 * original's 0x15920 does: crafts out (not in a base) 0x1C, refuelling
 * 0x20, repaired 0x24; those out and the UFOs and landing sites 0x2C; the
 * terror missions' UFOs and sites (mission 6, not a battleship) 0x30; the
 * alien bases with bit 0 of their LOC 0x10 0x34. The two the original
 * keeps as it goes instead, counted here the same: the UFOs not detected
 * (bit 0 of LOC 0x10; 0x15d2f, 0x16500, 0x42c17) 0x18, the crafts
 * rearming (0x2affb, 0x2b620) 0x28 */
static void iglob_counts(void)
{
    const uint8_t *loc = gs_state[GS_F_LOC].data, *crafts = gs_state[GS_F_CRAFT].data;
    uint8_t *ig = gs_state[GS_F_IGLOB].data;
    if (!loc || !crafts || !ig || gs_state[GS_F_IGLOB].size < 0x38)
        return;
    int32_t out = 0, refuel = 0, repair = 0, moving = 0, terror = 0, bases = 0;
    int32_t hidden = 0, rearm = 0;
    for (int l = 0; l < 50; ++l) {
        const uint8_t *e = loc + l * 20;
        const uint8_t *c = crafts + e[1] * 104;
        if (e[0] == 2 && e[1] < 50) {
            const int status = (int16_t)gs_le16u(c + 0x2a);
            if (status == 1 && !(c[0x64] & 1)) {
                ++out;
                ++moving;
            }
            repair += status == 2;
            refuel += status == 3;
            rearm += status == 4;
        }
        hidden += e[0] == 1 && (e[0x10] & 1);
        if ((e[0] == 1 || e[0] == 6) && e[1] < 50) {
            ++moving;
            if ((int16_t)gs_le16u(c + 0x1c) == 6 && c[0] != 0x0b)
                ++terror;
        }
        bases += e[0] == 4 && (e[0x10] & 1);
    }
    gs_put32(ig + 0x18, (uint32_t)hidden);
    gs_put32(ig + 0x1c, (uint32_t)out);
    gs_put32(ig + 0x20, (uint32_t)refuel);
    gs_put32(ig + 0x24, (uint32_t)repair);
    gs_put32(ig + 0x28, (uint32_t)rearm);
    gs_put32(ig + 0x2c, (uint32_t)moving);
    gs_put32(ig + 0x30, (uint32_t)terror);
    gs_put32(ig + 0x34, (uint32_t)bases);
}

bool gs_state_save(const char *dir)
{
    char path[80];
    bool ok = gs_state_loaded();
    if (ok)
        iglob_counts(); /* 0x14818 */
    for (int i = 0; ok && i < GS_F_COUNT; ++i) {
        snprintf(path, sizeof(path), "%s/%s", dir, gs_state_names[i]);
        FILE *f = fopen(path, "wb");
        ok = f && fwrite(gs_state[i].data, 1, gs_state[i].size, f) == gs_state[i].size;
        if (f)
            ok = fclose(f) == 0 && ok;
    }
    return ok;
}

void gs_state_time(gs_time *t)
{
    const uint8_t *ig = gs_state[GS_F_IGLOB].data, *si = gs_state[GS_F_SAVEINFO].data;
    *t = (gs_time){
        .year = gs_le16u(si + 0x1c),
        .month = gs_le32(ig + 0x00),
        .weekday = gs_le32(ig + 0x04),
        .day = gs_le32(ig + 0x08),
        .hour = gs_le32(ig + 0x0c),
        .minute = gs_le32(ig + 0x10),
        .second = gs_le32(ig + 0x14),
    };
}

void gs_state_set_time(const gs_time *t)
{
    uint8_t *ig = gs_state[GS_F_IGLOB].data, *si = gs_state[GS_F_SAVEINFO].data;
    gs_put32(ig + 0x00, (uint32_t)t->month);
    gs_put32(ig + 0x04, (uint32_t)t->weekday);
    gs_put32(ig + 0x08, (uint32_t)t->day);
    gs_put32(ig + 0x0c, (uint32_t)t->hour);
    gs_put32(ig + 0x10, (uint32_t)t->minute);
    gs_put32(ig + 0x14, (uint32_t)t->second);
    gs_put16(si + 0x1c, (unsigned)t->year);
    gs_put16(si + 0x1e, (unsigned)t->month);
    gs_put16(si + 0x20, (unsigned)t->day);
    gs_put16(si + 0x22, (unsigned)t->hour);
    gs_put16(si + 0x24, (unsigned)t->minute);
    gs_put16(gs_state[GS_F_UIGLOB].data + 0x16, (unsigned)t->year);
}

bool gs_state_in_battle(void)
{
    return gs_state[GS_F_SAVEINFO].data[0x26] != 0;
}

/*
 * A saved game made in a battle, as the original hands it to TACTICAL: its
 * files into MISSDAT, MISSDAT/DIRECT.DAT the saved game's directory (9 bytes,
 * lower case, NUL-padded), MISSDAT/CODE.DAT 1 (0: a new battle); then
 * errorlevel 2.
 */
bool gs_state_to_tactical(const char *dir)
{
    char direct[9] = {0};
    const uint8_t code[2] = {1, 0};
    for (int i = 0; i < 8 && dir[i]; ++i)
        direct[i] = (char)(dir[i] >= 'A' && dir[i] <= 'Z' ? dir[i] + 32 : dir[i]);
    if (!gs_state_save("MISSDAT"))
        return false;
    FILE *f = fopen("MISSDAT/DIRECT.DAT", "wb");
    bool ok = f && fwrite(direct, 1, sizeof(direct), f) == sizeof(direct);
    if (f)
        ok = fclose(f) == 0 && ok;
    f = ok ? fopen("MISSDAT/CODE.DAT", "wb") : NULL;
    ok = f && fwrite(code, 1, sizeof(code), f) == sizeof(code);
    if (f)
        ok = fclose(f) == 0 && ok;
    return ok;
}

/*
 * A new battle, as the original leaves for it (0x13d40): the state into
 * MISSDAT, SAVEINFO.DAT with no name, the date and the time, CODE.DAT 1;
 * then errorlevel 2. The battle's own files are written before
 * (gs_battle.c).
 */
bool gs_state_to_battle(const gs_time *t)
{
    static const uint8_t code[2] = {1, 0};
    gs_state_set_time(t);
    uint8_t *si = gs_state[GS_F_SAVEINFO].data;
    memset(si, 0, 0x1c);
    si[0x26] = 0;
    si[0x27] = 0;
    if (!gs_state_save("MISSDAT"))
        return false;
    FILE *f = fopen("MISSDAT/CODE.DAT", "wb");
    bool ok = f && fwrite(code, 1, sizeof(code), f) == sizeof(code);
    if (f)
        ok = fclose(f) == 0 && ok;
    return ok;
}

void gs_state_quit(void)
{
    static const uint8_t code[2] = {0, 0};
    FILE *f = fopen("MISSDAT/CODE.DAT", "wb");
    if (!f)
        return;
    fwrite(code, 1, sizeof(code), f);
    fclose(f);
}

/* A saved game's name and its battle flag cleared, as the original saves. */
void gs_state_set_name(const char *name)
{
    uint8_t *si = gs_state[GS_F_SAVEINFO].data;
    memset(si + 0x02, 0, 26);
    for (int i = 0; i < 25 && name[i]; ++i)
        si[0x02 + i] = (uint8_t)name[i];
    si[0x26] = 0;
    si[0x27] = 0;
}
