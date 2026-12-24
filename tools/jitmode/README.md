# JITMODE

    JITMODE        show the mode
    JITMODE 0      always run translated code (as before fast16)
    JITMODE 1      never: the interpreter runs everything
    JITMODE 2      only where it is faster than the interpreter

On a `FAST16_STATS=ON` firmware `JITMODE n` also starts counters, and
`JITMODE` shows who ran the guest since: time, instructions, MIPS and
clocks per instruction of fast16, the JIT and XRIP, and the opcodes most
often left to XRIP. So: `JITMODE 1`, the program, `JITMODE`.

INT 2Fh AX=E30Ah (AX=E30Bh for the counters), `xlat_policy` in `src/fdos/xlat/xlat.h`; the mode lasts
until the next reset. Build: `WATCOM=/path/to/ow tools/jitmode/build.sh`.
