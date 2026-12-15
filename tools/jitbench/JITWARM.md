# JITWARM 1.0

Build with `python3 tools/jitbench/build.py --warm`. Run JITWARM.EXE
once from FCOM under the same [conditions as JITPM](JITPM.md). Keep
the whole screen, including `OK  JITMEM restored`. A reset interrupts
the test and discards the result.

[One FCOM run of JITPM after the local CALL change](jitpm-local-call-1.0.csv)
gave 4400 and 5154 chunks for the two 336 KiB rows. Each started with
a fresh cache. The 1024 KiB row reached 2170 in S3 versus 2053 with the
interpreter, but its total was 5533 versus 6161. Longer samples help
distinguish a short peak from sustained throughput.

## Sequence

| Arena KiB | PM32 cap KiB | Passes |
|---:|---:|---:|
| 512 | 384 | 1, 2, 3 |
| 512 | 0 | 1 (interpreter control) |
| 1280 | 1024 | 1, 2, 3 |

The test issues E302h only before each group and on restoration.
It keeps the same DOS process and code addresses across all passes.
It returns to real mode between passes to read counters and print the
row. The firmware remains free to compile, invalidate or evict code.
Each pass runs the original PM32 x64 kernel with six warm-up ticks and
three consecutive 12-tick samples. Seven passes take about 16.15 s plus
synchronization, configuration and output. The normal and handled error
paths restore both configured limits. Previously compiled code is lost.

## Reading the screen

KiB is the actual PM32 allocation. S1, S2 and S3 count completed chunks.
The /s column uses only their combined 36 ticks. Compare the speed of
passes 2 and 3 within each group with the zero-cap control.

Firmware with INT 2Fh E304h adds five columns. All are per-pass deltas
and include synchronization, warm-up and timer handling in PM32.

| Column | Meaning |
|---|---|
| New | Successfully compiled regions, including recompilation |
| Evict | Regions displaced from the cache |
| Inv | Regions invalidated by source validation |
| CompMS | Whole milliseconds in compilation attempts |
| Nat/ch | Guest instructions executed by PM32 JIT per completed chunk, including warm-up chunks |

Nat/ch is an average, not a percentage. It includes PM32 overhead outside
the kernel. A flat speed with low New and CompMS suggests steady execution.
Continued compilation or eviction means the later passes still include
cache maintenance. Without E304h only the six timing columns appear.

The initial BIOS tick wait in `bench.s` repeats MOV, CMP and JE without
completing a chunk. When translated, these instructions add to the E304h
delta. Nat/ch can therefore exceed the instruction count of a single
chunk. Use /s for speed comparisons.

## Reference before the local CALL entry optimization

In [one JITWARM run](jitwarm-1.0.csv), pass 3 reached 6474 chunks/s at
336 KiB and 6919 at 1024 KiB, versus 3198 with PM32 disabled. Each last
pass added two regions and reported 3 ms of compilation. Both Evict and
Inv stayed zero across all passes. This run does not establish a cache
capacity bottleneck. The [following JITPM run](jitpm-pre-leaf-1.0.csv)
started each row with an empty cache and measured 2624 and 2685 chunks/s
at 336 KiB. Compare those rows separately from the warm passes.

Run `python3 tools/jitbench/test.py` with Unicorn installed to exercise
both display modes, counter wraparound, configuration order and recovery.
