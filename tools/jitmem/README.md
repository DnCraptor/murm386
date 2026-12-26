# JITMEM: JIT memory sizes at run time

The older translator (JITMODE 0) takes one span of the native PSRAM pool,
the same pool XMS hands out. A game that needs more XMS than is left beside
it refuses to start; JITMEM gives the memory back from DOS, for example in
the game's batch file:

    JITMEM 0
    GAME.EXE
    JITMEM DEFAULT

What it is depends on `JITMODE` (../jitmode):

| JITMODE | JIT memory, KiB |
|---|---|
| 2, the default: interpreter with traces | about 245, a fixed size: the tables of the traces and a copy of 60 KiB of video memory. The traces themselves are in SRAM. Not from XMS: it is where native programs have their stacks, and from XMS only while such a program runs guest code |
| 1: interpreter only | none (245 in `FAST16_STATS` builds, for the counters) |
| 0: the older translator | its state, about 130, and the arena that JITMEM sets: the RM16 ring with the PM32 ring loaned from it |

`JITMEM 0` (or `OFF`) gives all of it back at once and no translated code
runs, in any JITMODE, until `JITMEM DEFAULT`, another size or a reset. The
interpreters fast16 and fast32 need no JIT memory and stay, so the machine
is slower than with traces but far from as slow as XRIP alone.

| Command | Effect |
|---|---|
| `JITMEM` | show whether the JIT is on, all of its memory allocated now, how much of it XMS lacks and the largest free block of the pool; in JITMODE 0 the configured and allocated sizes |
| `JITMEM 0`, `JITMEM OFF` | no JIT memory: everything back to XMS, guest code only interpreted |
| `JITMEM <arena> [<pm32>]` | JIT memory on. arena: 64..8192 KiB; pm32: cap of the PM32 part, KiB, 0..1024 (0: PM32 off); pm32 omitted: unchanged. The sizes matter in JITMODE 0 only |
| `JITMEM DEFAULT` | the firmware build defaults |

The JIT block is returned to the pool at once (if JITMEM itself runs from
translated code, as soon as that native call returns, at the latest at
its exit). The next hot spot, normally the next program's EXEC, allocates
the new sizes (in JITMODE 2 its block is there again right after JITMEM);
if the pool has less, the arena halves down to 32 KiB. PM32 takes at most `pm32` KiB but always leaves 64 KiB of the
arena to RM16. The sizes stay until the machine is reset.

Exit code: 0 done, 1 bad arguments or out of range, 2 no JIT control
(firmware built without XLAT).

## INT 2Fh AH=E3h

| AX | In | Out |
|---|---|---|
| E300h | | AL=FFh, BX=4A54h ('JT'), CX=version (1) |
| E301h | | KiB: BX arena, CX PM32 cap (configured); DX arena, SI PM32 (allocated now); DI largest free block of the native pool; AL bit 0: release deferred |
| E302h | BX arena, CX PM32 cap, KiB | CF=0, or CF=1 AX=0001h out of range |
| E303h | | build defaults restored; BX, CX = them |
| E30Ch | | CF=0, KiB: BX all the JIT memory allocated now, in any JITMODE (E301h: the arena of JITMODE 0 only); SI what XMS lacks for it, if DI=4D58h ('XM'); CX the JITMODE; DX=5452h ('RT') if 2 means the traces. CF=1: older firmware |
| E304h | BX counter number | CF=0, DX:AX unsigned PM32 counter, or CF=1 when unavailable |

E304h is an optional read-only query on JIT32 builds. BX selects successful
translations (0), evictions (1), source invalidations (2), compiler time
in microseconds (3) or guest instructions executed by PM32 JIT (4).
Subtract successive readings modulo 2^32. The request preserves BX,
leaves the counters intact and does not reconfigure the cache.
[JITWARM](../jitbench/JITWARM.md) uses this query between passes.

Firmware: `xlat_set_arenas()`, `xlat_get_arenas()`,
`xlat_default_arenas()` (src/fdos/xlat/xlat.h), handler `jit_2fh()` in
src/fdos/fdos_2fh.c.

Build: `./build.sh` (GNU binutils, x86) produces
`apps/compiled/fdos/JITMEM.COM`.
