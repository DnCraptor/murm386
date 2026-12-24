/* AUSTAT: the AUDIO_STATS counters of a murm386 firmware (INT 2Fh
 * AX=E309h). The firmware clears the counters when a program starts and
 * keeps them when it ends, for the last 4 programs (not AUSTAT itself).
 *   AUSTAT      the list of kept programs, then all counters of the last
 *   AUSTAT n    all counters of program n of the list (0: the live ones)
 *   AUSTAT /Z   forget the list */
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const names[] = {
    "elapsed_ms",
    "irq0_raised", "irq0_lost", "irq0_acked",
    "irq0_lat_max_us", "irq0_lat_over_1ms", "irq0_lat_over_4ms",
    "irq0_lat_over_16ms", "irq0_lat_over_50ms",
    "pit_catchup_extra", "pit0_count",
    "adlib_svc", "adlib_tile_max_us", "adlib_gap_max_us", "adlib_gap_over_1ms",
    "adlib_cmds", "adlib_cmds_max",
    "adlib_under_samples", "adlib_under_bursts",
    "mix_calls", "mix_gap_max_us", "mix_gap_over_100us", "mix_gap_over_1ms",
    "struct_bytes", "layout",
};
#define NNAMES (sizeof(names) / sizeof(names[0]))

static unsigned count, records;

static int query(unsigned rec, unsigned idx, unsigned long *value)
{
    union REGS r;
    r.x.ax = 0xE309;
    r.x.bx = idx;
    r.x.cx = rec;
    r.x.si = 0;
    int86(0x2F, &r, &r);
    if (r.x.cflag || r.x.bx != 0x4153)   /* 'AS': not another INT 2Fh handler */
        return 0;
    *value = ((unsigned long)r.x.dx << 16) | r.x.ax;
    count = r.x.cx;
    records = r.x.si;
    return 1;
}

static unsigned long get(unsigned rec, unsigned idx)
{
    unsigned long v = 0;
    query(rec, idx, &v);
    return v;
}

static void name_of(unsigned rec, char *out)
{
    unsigned k;
    for (k = 0; k < 3; ++k) {
        const unsigned long v = get(rec, count + k);
        out[4 * k] = (char)v;
        out[4 * k + 1] = (char)(v >> 8);
        out[4 * k + 2] = (char)(v >> 16);
        out[4 * k + 3] = (char)(v >> 24);
    }
    out[12] = 0;
}

static void details(unsigned rec)
{
    const unsigned rows = (count + 1u) / 2u;
    unsigned i, j;
    for (i = 0; i < rows; ++i)
        for (j = i; j < count; j += rows)
            printf("%-19s%10lu%s", j < NNAMES ? names[j] : "?", get(rec, j),
                   j + rows < count ? "  " : "\n");
}

int main(int argc, char **argv)
{
    unsigned long v;
    unsigned rec = 1, k;
    char name[13];
    if (!query(0, 0, &v)) {
        puts("AUSTAT: this firmware has no AUDIO_STATS (INT 2Fh AX=E309h)");
        return 1;
    }
    if (argc > 1 && (argv[1][0] == '/' || argv[1][0] == '-') &&
        (argv[1][1] == 'Z' || argv[1][1] == 'z')) {
        query(0, 0xFFFF, &v);
        puts("cleared");
        return 0;
    }
    if (argc > 1) {
        rec = (unsigned)atoi(argv[1]);
        if (rec > records) {
            printf("AUSTAT: %u programs kept\n", records);
            return 1;
        }
    } else {
        if (!records) {
            puts("AUSTAT: no program has ended since the start or /Z");
            return 0;
        }
        for (k = 1; k <= records; ++k) {
            name_of(k, name);
            printf("%u %-12s %7lu ms lost %lu lat>16ms %lu >50ms %lu max %lu us"
                   " ad_under %lu\n", k, name, get(k, 0), get(k, 2), get(k, 7),
                   get(k, 8), get(k, 4), get(k, 18));
        }
    }
    if (rec)
        name_of(rec, name);
    else
        strcpy(name, "(live)");
    printf("-- %u %s\n", rec, name);
    details(rec);
    return 0;
}
