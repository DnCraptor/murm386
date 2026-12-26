/* JITMODE: when a murm386 firmware runs translated real-mode code (INT 2Fh
 * AX=E30Ah), and who ran the guest since (AX=E30Bh, FAST16_STATS builds).
 *   JITMODE n   0 the older translator (JIT) always, 1 the interpreter
 *               only, 2 the interpreter with the traces it translates;
 *               starts the counters anew
 *   JITMODE /M  what accesses to PSRAM and flash cost (AX=E30Eh)
 *   JITMODE     the mode, the clocks (AX=E30Fh) and the counters: of the last program that ran for
 *               3 seconds or more, if there was one */
#include <dos.h>
#include <stdio.h>
#include <string.h>

static const char *const text[] = { "0: always", "1: never", "2: where it is faster" };
static const char *const text_traces[] = { "0: the older translator", "1: interpreter only", "2: interpreter with traces" };

static int call(unsigned ax, union REGS *r)
{
    r->x.ax = ax;
    int86(0x2F, r, r);
    return !r->x.cflag;
}

static unsigned code;                   /* the opcode or INT that number() was of */
static unsigned long number(unsigned idx)
{
    union REGS r;
    r.x.bx = idx;
    r.x.cx = 0;
    if (!call(0xE30B, &r) || r.x.cx != 0x5354)
        return 0;
    code = r.x.bx;
    return (unsigned long)r.x.dx << 16 | r.x.ax;
}

static void clocks(const char *before, const char *after)
{
    union REGS r;
    r.x.dx = 0;
    if (call(0xE30F, &r) && r.x.dx == 0x5153)
        printf("%sCPU %u MHz, PSRAM %u, flash %u%s", before, r.x.ax, r.x.bx, r.x.cx, after);
}

/* Time, share, instructions, clocks of each (504 MHz): 38 characters. All of
 * it has to fit below what the program wrote last. */
static void cell(char *to, const char *name, unsigned long ms, unsigned long kinsn, unsigned long all)
{
    const unsigned long share = all ? ms * 10ul / (all / 100ul + 1ul) : 0;
    to += sprintf(to, "%-8s%4lu.%lu s%3lu.%lu%%", name, ms / 1000, ms / 100 % 10, share / 10, share % 10);
    if (kinsn && ms) {
        const unsigned long tenths = kinsn / (ms / 10 + 1);     /* 0.1 MIPS */
        to += sprintf(to, "%5lu.%luM", kinsn / 1000, kinsn / 100 % 10);
        if (tenths)
            sprintf(to, "%5luclk", 5040ul / tenths);
    }
}

/* In the order of test[] in src/mem_cost.c */
static const char *const costs[] = {
    "read, cached", "read, random", "read, random, wait", "read, in a row", "read, in a row, wait",
    "write, random", "write, random, wait", "write, in a row", "write, backwards", "write 8 bytes, random",
    "past: read, random", "past: write, random", "past: write, random, wait", "past: write, in a row",
    "past: write, backwards", "past: write bytes", "drop a line", "drop, past: random, wait",
    "drop, past: in a row", "flash, random", "flash, in a row", "CS off: read, random", "CS off: in a row, wait",
    "past: in a row, wait 24", "past: in a row, wait",
    "past: WRONG words (0 = ok)",
    "16-bit instruction", "32-bit instruction", "32-bit, not aligned",
    "SRAM read, 32-bit ins.", "SRAM read, both 16-bit", "SRAM write, 32-bit ins.",
    "cached read, 32-bit ins.", "cached read, used", "cached write, 32-bit ins.",
    "jump, 32-bit", "jump, not aligned", "jump not taken", "table jump", "flags out and in",
    "interrupts, % of the time", "read after 2 others"
};
static int memory(void)
{
    union REGS r;
    unsigned segment, i;
    if (_dos_allocmem(0x1000, &segment)) {
        puts("JITMODE /M needs 64 KB of free memory");
        return 1;
    }
    clocks("", "\n");
    puts("clocks of an access to PSRAM; past: past the cache; wait: 96 clocks between; from 26: of the CPU");
    for (i = 0; i < sizeof(costs) / sizeof(costs[0]); ++i) {
        unsigned long tenths;
        r.x.bx = i;
        r.x.cx = segment;
        if (!call(0xE30E, &r)) {
            puts("this firmware cannot tell (cmake -DFAST16_STATS=ON)");
            return 1;
        }
        tenths = (unsigned long)r.x.dx << 16 | r.x.ax;
        printf("%2u %-26s%5lu.%lu%s", i, costs[i], tenths / 10, tenths % 10, i & 1 ? "\n" : "   ");
        fflush(stdout);
    }
    puts("");
    _dos_freemem(segment);
    return 0;
}

int main(int argc, char **argv)
{
    union REGS r;
    int set = argc > 1, traces;
    if (set && (argv[1][0] == '/' || argv[1][0] == '-') && (argv[1][1] | 0x20) == 'm')
        return memory();
    r.x.bx = 0xFFFF;
    if (set) {
        if (argv[1][0] < '0' || argv[1][0] > '2' || argv[1][1]) {
            puts("JITMODE [0|1|2|/M]\n 0 always the older translator\n 1 never translated code, the interpreter only\n 2 the interpreter with traces (older firmware: 0 where it is faster)");
            return 1;
        }
        r.x.bx = argv[1][0] - '0';
    }
    r.x.cx = r.x.dx = 0;
    if (!call(0xE30A, &r) || r.x.ax != 0 || r.x.bx > 2) {
        puts("JITMODE: this firmware has no INT 2Fh AX=E30Ah");
        return 1;
    }
    traces = r.x.dx == 0x5452;
    if (traces) {
        const unsigned mode = r.x.bx;
        r.x.bx = 1;
        printf("mode %s%s", text_traces[mode],
               mode != 1 && call(0xE301, &r) && !r.x.bx ? "; off now (JITMEM 0): interpreter only" : "");
        clocks("; ", "");
        puts("");
    }
    else
        printf("translated code %s; fast16 interpreter: %s\n", text[r.x.bx], r.x.cx == 0x4650 ? "yes" : "no");
    r.x.bx = set ? 0xFFFF : 0;
    r.x.cx = 0;
    if (!call(0xE30B, &r) || r.x.cx != 0x5354) {
        puts("no counters: the firmware is built without them (cmake -DFAST16_STATS=ON)");
        return 0;
    }
    if (set) {
        puts("counters start now");
        return 0;
    }
    {
        const unsigned long all = number(0), fast = number(1), jit = number(3), xrip = number(5);
        const unsigned long record = traces ? number(13) : 0;
        const unsigned long fast32 = traces ? number(51) : 0, sum = fast + fast32 + jit + xrip + record;
        static char left[6][40], right[6][48];
        unsigned i, n = 0;
        const int more = number(73) == 0x4C;
        char name[13];
        for (i = 0; i < 3; ++i)
            *(unsigned long *)(name + 4 * i) = more ? number(74 + i) : 0;
        name[12] = 0;
        printf("%s%s: %lu.%lu s, %lu IRQs\n", name[0] ? "the last program, " : "since the start", name,
               all / 1000, all / 100 % 10, number(10));
        memset(left, 0, sizeof(left));
        memset(right, 0, sizeof(right));
        cell(left[n++], "fast16", fast, number(2), all);
        if (fast32)
            cell(left[n++], "fast32", fast32, number(52), all);     /* protected mode */
        if (jit)
            cell(left[n++], "JIT", jit, number(4), all);
        cell(left[n++], "XRIP", xrip, number(6), all);
        if (traces)
            cell(left[n++], "traces", record, 0, all);      /* making them */
        cell(left[n++], "the rest", all > sum ? all - sum : 0, 0, all);
        if (more) {                                         /* parts of the ones on the left */
            cell(right[0], "own stk", number(64), number(65), all);     /* fast32, the stack segment is not flat */
            cell(right[1], "16-bit P", number(66), number(67), all);    /* XRIP, protected mode */
            cell(right[2], "I/O", number(68), 0, all);
            cell(right[3], "DOS+BIOS", number(70), 0, all);
            cell(right[4], "OPL", number(72), 0, all);
            if (number(78)) {                               /* 0: an older firmware */
                cell(right[5], "devices", number(77), 0, all);
                sprintf(right[5] + strlen(right[5]), " poll %lu ms", number(79));
            }
            if (n < 6) n = 6;
        }
        for (i = 0; i < n; ++i)
            printf(right[i][0] ? "%-38s| %s\n" : "%s\n", left[i], right[i]);
        if (more) {
            printf("ports %lu, services %lu; INT", number(69), number(78));     /* ms/calls */
            for (i = 0; i < 3; ++i) {
                const unsigned long ms = number(80 + i);
                const unsigned vector = code;
                if (!ms)
                    break;
                printf(" %02X %lu/%lu", vector, ms, number(88 + i));
            }
            printf("\n");
        }
        if (number(99))                     /* clocks that somebody waited, and accesses */
            printf("fast32: PSRAM+flash %lu.%lu s, SRAM %lu.%lu+%lu.%lu s; %lu M, %lu+%lu M\n",
                   number(96) / 1000, number(96) / 100 % 10, number(97) / 1000, number(97) / 100 % 10,
                   number(98) / 1000, number(98) / 100 % 10, number(99), number(100), number(101));
        if (number(55))
            printf("PSRAM and flash: %lu M accesses, %lu M not in the cache\n", number(55) / 1000, number(56) / 1000);
        if (traces)
            printf("traces: %lu made, %lu now, %lu made room, %lu overwritten; VRAM %lu s, %lu times\n", number(14),
                   number(15), number(48), number(49), number(53) / 1000, number(54));
        if (number(59)) {                   /* memory that is mostly written: Quake's screen */
            printf("past the cache: %lu KB, %lu s; chosen %lu times, spoilt %lu, touched %lu;", number(57) * 4,
                   number(58) / 1000, number(59), number(61), number(60) >> 16);
            for (i = 62; i < 64; ++i)
                if (number(i))
                    printf(" %lX000-%lXFFF", number(i) >> 16, (number(i) & 0xFFFF) - 1);
            if (number(60) >> 16)
                printf(" (at %lX000)", number(60) & 0xFFFF);
            printf("\n");
        }
        if (number(8))
            printf("compiling %lu ms, %lu regions now, %lu dropped; JIT entries %lu, misses %lu\n",
                   number(7), number(11), number(12), number(8), number(9));
        printf("XRIP:");
        for (i = 0; i < 14; ++i) {
            r.x.bx = 16 + i;
            if (!call(0xE30B, &r) || !(r.x.dx | r.x.ax))
                break;
            printf("%s%02X %lu", i == 7 ? "\n      " : " ", r.x.bx, (unsigned long)r.x.dx << 16 | r.x.ax);
        }
        printf("\n");
    }
    return 0;
}
