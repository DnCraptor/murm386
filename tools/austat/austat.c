/* AUSTAT: print the AUDIO_STATS counters of a murm386 firmware (INT 2Fh
 * AX=E309h) and clear them. AUSTAT /N prints without clearing; AUSTAT /Z
 * only clears. Start the program to check after AUSTAT /Z, and run AUSTAT
 * right after the fault is heard. */
#include <dos.h>
#include <stdio.h>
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

static int query(unsigned idx, unsigned long *value, unsigned *count)
{
    union REGS r;
    r.x.ax = 0xE309;
    r.x.bx = idx;
    r.x.cx = 0;
    int86(0x2F, &r, &r);
    if (r.x.cflag || r.x.bx != 0x4153)   /* 'AS': not another INT 2Fh handler */
        return 0;
    *value = ((unsigned long)r.x.dx << 16) | r.x.ax;
    *count = r.x.cx;
    return 1;
}

int main(int argc, char **argv)
{
    unsigned long v;
    unsigned count, i;
    int clear = 1, print = 1;
    if (argc > 1 && (!strcmp(argv[1], "/N") || !strcmp(argv[1], "/n")))
        clear = 0;
    if (argc > 1 && (!strcmp(argv[1], "/Z") || !strcmp(argv[1], "/z")))
        print = 0;
    if (!query(0, &v, &count)) {
        puts("AUSTAT: this firmware has no AUDIO_STATS (INT 2Fh AX=E309h)");
        return 1;
    }
    if (print) {
        /* two columns: 25 counters in 13 rows, for a 25-line screen with
         * a shell's key bar */
        const unsigned rows = (count + 1u) / 2u;
        for (i = 0; i < rows; ++i) {
            unsigned j;
            for (j = i; j < count; j += rows) {
                if (!query(j, &v, &count))
                    return 1;
                printf("%-19s%10lu%s", j < sizeof(names) / sizeof(names[0]) ? names[j] : "?",
                       v, j + rows < count ? "  " : "\n");
            }
        }
    }
    if (clear) {
        query(0xFFFF, &v, &count);
        puts("cleared");
    }
    return 0;
}
