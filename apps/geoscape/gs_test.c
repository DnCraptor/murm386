/*
 * Native GEOSCAPE: host tests of the saved game's files.
 *
 *   cc -O2 -o gs_test gs_test.c gs_save.c gs_res.c
 *   gs_test GAME_1 GAME_2 ...   (run from a directory holding them)
 *
 * Each saved game is read and written to gs_test.out/, which must then be
 * the same byte for byte (a later release's UP.DAT: its first 1356 bytes,
 * as the original keeps them); the clock is set from the state and back
 * before, which must change nothing either.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>


static bool same_files(const char *a, const char *b, bool up)
{
    size_t na = 0, nb = 0;
    uint8_t *da = gs_load_file(a, &na), *db = gs_load_file(b, &nb);
    if (up && na == 1392)
        na = 1356;
    const bool same = da && db && na == nb && !memcmp(da, db, na);
    free(da);
    free(db);
    return same;
}

int main(int argc, char **argv)
{
    int failed = 0;
    mkdir("gs_test.out", 0777);
    for (int i = 1; i < argc; ++i) {
        if (!gs_state_load(argv[i])) {
            printf("%s: cannot be read\n", argv[i]);
            ++failed;
            continue;
        }
        gs_time t;
        gs_state_time(&t);
        gs_state_set_time(&t);
        if (!gs_state_save("gs_test.out")) {
            printf("%s: cannot be written\n", argv[i]);
            ++failed;
            continue;
        }
        int diff = 0;
        for (int f = 0; f < GS_F_COUNT; ++f) {
            char a[64], b[64];
            snprintf(a, sizeof(a), "%s/%s", argv[i], gs_state_names[f]);
            snprintf(b, sizeof(b), "gs_test.out/%s", gs_state_names[f]);
            if (!same_files(a, b, f == GS_F_UP)) {
                printf("%s: %s differs\n", argv[i], gs_state_names[f]);
                ++diff;
            }
        }
        printf("%s: %d-%02d-%02d %02d:%02d:%02d, %s\n", argv[i], t.year, t.month + 1, t.day,
               t.hour, t.minute, t.second, diff ? "DIFFERS" : "the same byte for byte");
        failed += diff != 0;
    }
    return failed != 0;
}
