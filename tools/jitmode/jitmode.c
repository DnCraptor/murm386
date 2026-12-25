/* JITMODE: when a murm386 firmware runs translated real-mode code (INT 2Fh
 * AX=E30Ah), and who ran the guest since (AX=E30Bh, FAST16_STATS builds).
 *   JITMODE n   0 the older translator (JIT) always, 1 the interpreter
 *               only, 2 the interpreter with the traces it translates;
 *               starts the counters anew
 *   JITMODE     the mode and the counters: of the last program that ran for
 *               3 seconds or more, if there was one */
#include <dos.h>
#include <stdio.h>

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

/* ms of all, thousands of instructions: share, MIPS, clocks (504 MHz) */
static void line(const char *name, unsigned long ms, unsigned long kinsn, unsigned long all)
{
    const unsigned long share = all ? ms * 10ul / (all / 100ul + 1ul) : 0;
    printf("%-8s %7lu.%lu s %3lu.%lu%%", name, ms / 1000, ms / 100 % 10, share / 10, share % 10);
    if (kinsn && ms) {
        const unsigned long tenths = kinsn / (ms / 10 + 1);     /* 0.1 MIPS */
        printf("%9lu.%lu M insns %4lu.%lu MIPS", kinsn / 1000, kinsn / 100 % 10, tenths / 10, tenths % 10);
        if (tenths)
            printf(" %5lu clocks each", 5040ul / tenths);
    }
    printf("\n");
}

int main(int argc, char **argv)
{
    union REGS r;
    int set = argc > 1, traces;
    r.x.bx = 0xFFFF;
    if (set) {
        if (argv[1][0] < '0' || argv[1][0] > '2' || argv[1][1]) {
            puts("JITMODE [0|1|2]\n 0 always the older translator\n 1 never translated code, the interpreter only\n 2 the interpreter with traces (older firmware: 0 where it is faster)");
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
    if (traces)
        printf("mode %s\n", text_traces[r.x.bx]);
    else
        printf("translated code %s; fast16 interpreter: %s\n", text[r.x.bx], r.x.cx == 0x4650 ? "yes" : "no");
    r.x.bx = set ? 0xFFFF : 0;
    r.x.cx = 0;
    if (!call(0xE30B, &r) || r.x.cx != 0x5354)
        return 0;                       /* no FAST16_STATS */
    if (set) {
        puts("counters start now");
        return 0;
    }
    {
        const unsigned long all = number(0), fast = number(1), jit = number(3), xrip = number(5);
        const unsigned long record = traces ? number(13) : 0;
        const unsigned long fast32 = traces ? number(51) : 0, sum = fast + fast32 + jit + xrip + record;
        unsigned i;
        const int more = number(73) == 0x4C;
        char name[13];
        for (i = 0; i < 3; ++i)
            *(unsigned long *)(name + 4 * i) = more ? number(74 + i) : 0;
        name[12] = 0;
        printf("%s%s\n", name[0] ? "the last program: " : "since the start", name);
        line("fast16", fast, number(2), all);
        if (fast32)
            line("fast32", fast32, number(52), all);    /* protected mode */
        line("JIT", jit, number(4), all);
        line("XRIP", xrip, number(6), all);
        if (traces)
            line("traces", record, 0, all);     /* making them */
        line("the rest", all > sum ? all - sum : 0, 0, all);
        if (more) {
            printf("within these:\n");
            line("own stk", number(64), number(65), all);       /* fast32, the stack segment is not flat */
            line("16-bit P", number(66), number(67), all);      /* XRIP, protected mode */
            line("I/O", number(68), 0, all);
            line("DOS+BIOS", number(70), 0, all);
            line("OPL", number(72), 0, all);
            printf("ports %lu, stack segments %lu; INT ms/calls:", number(69), number(71));
            for (i = 0; i < 6; ++i) {
                const unsigned long ms = number(80 + i);
                if (!ms)
                    break;
                printf(" %02X %lu/%lu", code, ms, number(88 + i));
            }
            printf("\n");
        }
        if (traces)
            printf("traces: %lu made, %lu there now; %lu made room, %lu overwritten, %lu times none left\n", number(14),
                   number(15), number(48), number(49), number(50));
        if (number(8))
            printf("compiling %lu ms, %lu regions now, %lu dropped; JIT entries %lu, misses %lu\n",
                   number(7), number(11), number(12), number(8), number(9));
        printf("total %lu.%lu s; IRQs taken %lu\n", all / 1000, all / 100 % 10, number(10));
        printf("left to XRIP (opcode count):");
        for (i = 0; i < 16; ++i) {
            r.x.bx = 16 + i;
            if (!call(0xE30B, &r) || !(r.x.dx | r.x.ax))
                break;
            printf("%s%02X %lu", i % 6 ? "  " : "\n  ", r.x.bx, (unsigned long)r.x.dx << 16 | r.x.ax);
        }
        printf("\n");
    }
    return 0;
}
