# DHRY16

Dhrystone 2.1 (Weicker's C version) for real-mode DOS, built as a 16-bit
large-model EXE like CheckIt's (far data, far calls), with its own timing.
It replaces CheckIt where a measurement needs a precise number or an exact
log window.

    DHRY16.EXE

Three passes of at least 91 BIOS ticks (5 s) each, every pass starting at a
tick edge: a warm-up (the JIT compiles here), the measured pass and a repeat.
Each line gives the runs, the ticks, Dhrystones per second (runs * 18.2065 /
ticks) and DMIPS (/1757). The end state is checked as in Weicker's dhry_1.c
and the program prints FAIL and exits with code 2 if it is wrong.

On an XLAT_LOG firmware the measured pass is bracketed by INT 2Fh AX=E308h
(BX=1 opens the xlat.log window, BX=0 closes it, as Win+F9 does); the line
then says "(logged)". Elsewhere the call is refused (CF=1, or no 'LG'
signature in BX) and nothing changes.

The numbers are not CheckIt's Dhrystones: different compiler and timing.
Compare DHRY16 with DHRY16 only.

## Build

Open Watcom 2 (the GitHub "Current-build" snapshot for Linux):

    WATCOM=/path/to/open-watcom tools/dhry16/build.sh

It writes `apps/compiled/fdos/DHRY16.EXE`.
