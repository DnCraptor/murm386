# JITMODE

    JITMODE        show the mode
    JITMODE 0      the older translator (as before fast16; now from flash, slower)
    JITMODE 1      the interpreter fast16 only
    JITMODE 2      fast16 with the traces it translates (the default)
    JITMODE /M     what an access to PSRAM and flash costs (below)

Firmware without `FAST16_JIT` has other meanings: 0 always run translated
code, 1 never, 2 only where it is faster than the interpreter.

`JITMEM 0` (../jitmem) turns translated code off in modes 0 and 2 as well; `JITMODE` says so. Each mode
takes only the PSRAM it needs, and a change of the mode gives back what the other one had.

Counters are in firmware built with `cmake -DFAST16_STATS=ON` (the default is OFF; `JITMODE` says so then).
There `JITMODE n` also starts them, and
`JITMODE` shows who ran the guest since: time, instructions, MIPS and
clocks per instruction of fast16, the JIT and XRIP, and the opcodes most
often left to XRIP. So: `JITMODE 1`, the program, `JITMODE`.

INT 2Fh AX=E30Ah (AX=E30Bh for the counters), `xlat_policy` in `src/fdos/xlat/xlat.h`; the mode lasts
until the next reset. Build: `WATCOM=/path/to/ow tools/jitmode/build.sh`
(writes `apps/compiled/fdos/JITMODE.COM`).

The counters are those of the last program that ran for 3 seconds or more, so the time at the prompt
does not count and `JITMODE` can be run any time later; without such a program they run since the start
or `JITMODE n`. The programs that run in WINN count as one, WINN, from the first Windows program it
starts. On the left who ran the guest, with clocks per instruction. On the right parts of that:
a stack segment that is not flat, protected-mode code left to XRIP because neither interpreter takes it,
ports, native DOS and BIOS calls, the OPL synthesis (it interrupts all others; 0 when core 1 does it) and
the service of the devices between two bursts, with the poll of keyboards, mice and USB in it. Below
that the most expensive INTs with ms/calls. `VRAM` in the line of the traces: how long, and how many
times, a part of the display memory was lent to the 32-bit traces (156 KB in mode 13h, else 60 KB).
`past the cache` (only for programs with paging, as Quake): memory that is mostly written, a screen or a
z-buffer, goes past the cache of the PSRAM; how much of it and how long, how many times it was chosen,
how many times that was no good any more (`spoilt`) or somebody used that memory by its usual addresses
(`touched`, the last place behind `at`), and the pages. All of it takes 15 lines, so what the program
wrote last stays on the screen.

`PSRAM and flash` are the counters of the XIP cache, of both cores: what a miss costs times how many
there were is the time that the guest waited for memory.

`fast32:` in front of it is what the bus did while fast32 ran (the counters of BUSCTRL; both cores and the
DMA): how long somebody waited for PSRAM and flash, and for SRAM that another one was using, below 256 KB
and above; then millions of accesses to the same three. What is left of fast32's time are the instructions
themselves. Every other run is counted for the waits and the others for the accesses, of the SRAM one bank
of four, so these are estimates.

`JITMODE /M` measures that (INT 2Fh AX=E30Eh, `src/mem_cost.c`; only with the counters): clocks of the
CPU for one access, without the loop around it, of 8192 with the interrupts off, the best of three.
It overwrites 64 KB of memory that it gets from DOS. `random` never finds the line in the cache, `in a row`
goes through memory 8 bytes (reads) or 4 bytes (writes) at a time, `backwards` down 4 bytes at a time;
with `wait` there are 96 clocks of other work between two accesses, which shows how much of the time a write
goes on without the CPU. `past` is the alias of PSRAM that does not use the cache, `drop` writes a line
back and forgets it. `CS off` has the PSRAM deselected at once after each access (COOLDOWN 0).
Number 25 is no time: 2000 blocks are filled and copied past the cache (`src/xrip386/past_cache.h`), and
it is how many words were wrong then. Anything but 0.0 means that this must be switched off (`F32_PAST_CACHE`).

From 26 on it is the CPU itself, on code in SRAM as the traces are: clocks of an instruction, of a pair
(`SRAM read, 32-bit ins.`: a read and a 32-bit instruction after it that does not need it), of a taken
jump. The Cortex-M33 has one bus for SRAM, so code there waits for its own data. Number 40 is how many
per cent of the time the interrupts of core 0 take at the prompt. Number 41 is a read of a line of the cache
after lines A, B, A, C of the same set, which has room for two: 1 clock when the cache drops the one that was
not used for the longest time, about 67 when any of them.
