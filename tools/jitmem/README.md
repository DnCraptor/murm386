# JITMEM: JIT memory sizes at run time

The JIT (RM16 ring and the PM32 ring loaned from it) lives in one span of
the native PSRAM pool, the same pool XMS hands out. Its size used to be
fixed at build time (`XLAT_ARENA_KB`, `XLAT_PM32_ARENA_KB`), so a game
that needs more XMS than is left beside it refused to start. JITMEM sets
the sizes from DOS, for example in the game's batch file:

    JITMEM 256 128
    GAME.EXE
    JITMEM DEFAULT

| Command | Effect |
|---|---|
| `JITMEM` | show the configured and allocated sizes and the largest free block of the pool |
| `JITMEM <arena> [<pm32>]` | arena: JIT memory, KiB, 0 or 64..8192; pm32: cap of the PM32 part, KiB, 0..1024 (0: PM32 off); pm32 omitted: unchanged |
| `JITMEM OFF` | no JIT memory: everything back to XMS, guest code only interpreted |
| `JITMEM DEFAULT` | the firmware build defaults |

The JIT block is returned to the pool at once (if JITMEM itself runs from
translated code, as soon as that native call returns, at the latest at
its exit). The next hot spot, normally the next program's EXEC, allocates
the new sizes; if the pool has less, the arena halves down to 32 KiB as
before. PM32 takes at most `pm32` KiB but always leaves 64 KiB of the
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

Build: `./build.sh` (GNU binutils, x86) produces JITMEM.COM.
