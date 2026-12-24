/* JITMODE: when a murm386 firmware runs translated real-mode code (INT 2Fh
 * AX=E30Ah), and who ran the guest since (AX=E30Bh, FAST16_STATS builds).
 *   JITMODE n   0 always, 1 never, 2 where it is faster than the
 *               interpreter; starts the counters anew
 *   JITMODE     the mode and the counters */
#include <dos.h>
#include <stdio.h>

static const char *const text[] = { "0: always", "1: never", "2: where it is faster" };

static int call(unsigned ax, union REGS *r)
{
    r->x.ax = ax;
    int86(0x2F, r, r);
    return !r->x.cflag;
}

static unsigned long number(unsigned idx)
{
    union REGS r;
    r.x.bx = idx;
    r.x.cx = 0;
    if (!call(0xE30B, &r) || r.x.cx != 0x5354)
        return 0;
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
    int set = argc > 1;
    r.x.bx = 0xFFFF;
    if (set) {
        if (argv[1][0] < '0' || argv[1][0] > '2' || argv[1][1]) {
            puts("JITMODE [0|1|2]\n 0 always run translated code\n 1 never\n 2 where it is faster than the interpreter");
            return 1;
        }
        r.x.bx = argv[1][0] - '0';
    }
    r.x.cx = 0;
    if (!call(0xE30A, &r) || r.x.ax != 0 || r.x.bx > 2) {
        puts("JITMODE: this firmware has no INT 2Fh AX=E30Ah");
        return 1;
    }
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
        const unsigned long sum = fast + jit + xrip;
        unsigned i;
        line("fast16", fast, number(2), all);
        line("JIT", jit, number(4), all);
        line("XRIP", xrip, number(6), all);
        line("the rest", all > sum ? all - sum : 0, 0, all);
        printf("total %lu.%lu s; compiling %lu ms, %lu regions now, %lu dropped\n",
               all / 1000, all / 100 % 10, number(7), number(11), number(12));
        printf("JIT entries %lu, misses %lu; IRQs taken %lu\n", number(8), number(9), number(10));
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
