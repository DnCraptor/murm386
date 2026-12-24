# JITMODE

    JITMODE        show the mode
    JITMODE 0      always run translated code (as before fast16)
    JITMODE 1      never: the interpreter runs everything
    JITMODE 2      only where it is faster than the interpreter

INT 2Fh AX=E30Ah, `xlat_policy` in `src/fdos/xlat/xlat.h`; the mode lasts
until the next reset. Build: `WATCOM=/path/to/ow tools/jitmode/build.sh`.
