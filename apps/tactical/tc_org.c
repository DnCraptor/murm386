/*
 * Native TACTICAL: the original programs' data read at run time.
 *
 * UFO2EXE\TACTICAL.ORG, the original TACTICAL.EXE kept under that name: an
 * LE image whose data object (linear 0x70000) stands at file offset
 * linear - 0x14600 (the Russian release, 401531 bytes). Its pointers are
 * not relocated there: only tables of numbers and names are read so.
 * UFOEXE\GEOSCAPE.ORG likewise (linear - 0x6e00) for the fonts' metrics,
 * which the two programs share.
 */
#include "tc.h"

#include <stdio.h>
#include <stdlib.h>

#define TACTICAL_ORG "UFO2EXE/TACTICAL.ORG"
#define TACTICAL_SIZE 401531L
#define GEOSCAPE_ORG "UFOEXE/GEOSCAPE.ORG"

static bool read_at(const char *path, long expect, long offset, void *dst, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    bool ok = true;
    if (expect > 0) {
        ok = fseek(f, 0, SEEK_END) == 0 && ftell(f) == expect;
    }
    ok = ok && offset >= 0 && fseek(f, offset, SEEK_SET) == 0 && fread(dst, 1, len, f) == len;
    fclose(f);
    return ok;
}

bool tc_org_read(long linear, void *dst, size_t len)
{
    return read_at(TACTICAL_ORG, TACTICAL_SIZE, linear - 0x14600, dst, len);
}

/* gs_res.c's fonts take their metrics from GEOSCAPE.ORG */
bool gs_org_read(long linear, void *dst, size_t len)
{
    return read_at(GEOSCAPE_ORG, 0, linear - 0x6e00, dst, len);
}

uint8_t *tc_load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    uint8_t *data = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        n = ftell(f);
    if (n > 0 && fseek(f, 0, SEEK_SET) == 0) {
        data = malloc((size_t)n);
        if (data && fread(data, 1, (size_t)n, f) != (size_t)n) {
            free(data);
            data = NULL;
        }
    }
    fclose(f);
    if (data && size)
        *size = (size_t)n;
    return data;
}

/* the geoscape's shared code wants these */
static uint32_t rng;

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

/* GEOSCAPE's (gs_menu.c): a key's character for a name, 0 if none */
char gs_key_char(int key, bool shift)
{
    static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";
    char c = 0;
    if (key >= 2 && key <= 10)
        c = (char)('1' + key - 2);
    else if (key == 11)
        c = '0';
    else if (key == 12)
        c = '-';
    else if (key == 57)
        c = ' ';
    else if (key >= 16 && key <= 25)
        c = row1[key - 16];
    else if (key >= 30 && key <= 38)
        c = row2[key - 30];
    else if (key >= 44 && key <= 50)
        c = row3[key - 44];
    if (shift && c >= 'a' && c <= 'z')
        c = (char)(c - 32);
    /* the Russian release's own letters on their keys: [ ], ; ' , . */
    static const struct { uint8_t key, code; } ru[6] = {
        {26, 0x84}, {27, 0x86}, {39, 0x82}, {40, 0x88}, {51, 0x80}, {52, 0x8a},
    };
    for (int i = 0; i < 6; ++i)
        if (key == ru[i].key)
            c = (char)(ru[i].code + (shift ? 1 : 0));
    return c;
}
