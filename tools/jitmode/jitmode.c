/* JITMODE: when a murm386 firmware runs translated real-mode code (INT 2Fh
 * AX=E30Ah).  JITMODE 0  always, 1  never, 2  where it is faster than the
 * interpreter; JITMODE alone shows the mode. */
#include <dos.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    static const char *const text[] = { "0: always", "1: never", "2: where it is faster" };
    union REGS r;
    r.x.ax = 0xE30A;
    r.x.bx = 0xFFFF;
    if (argc > 1) {
        if (argv[1][0] < '0' || argv[1][0] > '2' || argv[1][1]) {
            puts("JITMODE [0|1|2]\n 0 always run translated code\n 1 never\n 2 where it is faster than the interpreter");
            return 1;
        }
        r.x.bx = argv[1][0] - '0';
    }
    r.x.cx = 0;
    int86(0x2F, &r, &r);
    if (r.x.cflag || r.x.ax != 0 || r.x.bx > 2) {
        puts("JITMODE: this firmware has no INT 2Fh AX=E30Ah");
        return 1;
    }
    printf("translated code %s; fast16 interpreter: %s\n", text[r.x.bx], r.x.cx == 0x4650 ? "yes" : "no");
    return 0;
}
