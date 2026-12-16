# JITWARM 1.1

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
| 512 | 384 | 1, 2, 3, 4, 5 |
| 512 | 0 | 1 (interpreter control) |
| 1280 | 1024 | 1, 2, 3, 4, 5 |

The test issues E302h only before each group and on restoration.
It keeps the same DOS process and code addresses across all passes.
It returns to real mode between passes to read counters and print the
row. The firmware remains free to compile, invalidate or evict code.
Each pass runs the original PM32 x64 kernel with six warm-up ticks and
three consecutive 12-tick samples. Eleven passes take about 25.38 s plus
synchronization, configuration and output. The normal and handled error
paths restore both configured limits. Previously compiled code is lost.

## Reading the screen

KiB is the actual PM32 allocation. S1, S2 and S3 count completed chunks.
The /s column uses only their combined 36 ticks. Version 1.1 adds two passes to
each enabled group. It preserves the PM32 kernel, its offsets, the
measurement intervals and the interpreter control.

In [two 1.0 runs after local CALL loop discovery](jitwarm-call-loop-1.0.csv),
pass 3 still compiled 34 to 40 regions. Throughput increased from S1 to
S3 by 18% to 44%. Compare passes 4 and 5 at the same allocation. Check
New, Evict, Inv and CompMS alongside the three samples. A rising last
row with continuing compilation still includes warm-up. Keep the entire
run when reporting results.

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

## JITWARM 1.1 reference before the loop probe

[One run with local CALL loop discovery](jitwarm-pre-loop-probe-1.1.csv)
reached 9813 chunks/s at 336 KiB and 10058 at 1024 KiB on pass 5.
The interpreter control measured 3117 chunks/s. Both groups added one
region on pass 4 and none on pass 5. Neither group reported evictions
or invalidations. For this run, use pass 5 for steady throughput and
compare the sums of CompMS separately (394 ms and 373 ms respectively).

## JITWARM 1.1 reference for the PM32 block entry change

[The next run in the loop probe series](jitwarm-loop-probe-1.1.csv)
measured 10263 chunks/s at 336 KiB and 10646 at 1024 KiB on pass 5.
Both rows reported zero New, Evict, Inv and CompMS. The interpreter
measured 3121 chunks/s. Across all five passes the two groups added
151 and 153 regions and reported 344 and 351 ms of compilation.
The two runs compiled different numbers of regions. A single pair
of runs cannot isolate the effect of the probe on steady throughput.

## Paired PM32 entry experiment

[One JITWARM run with the new block entry](jitwarm-block-entry-1.1.csv)
measured 9987 and 10188 chunks/s on pass 5, down 2.7% and 4.3% from
the preceding run. The 336 KiB group still added two regions in that
pass. The 1024 KiB group reported zero New and CompMS. The two launches
used different working directories. Neither screen recorded the load
address. They do not establish the cause of the slowdown.

Build the unpaged PM32 firmware with `-DXLAT_PM32_POLL_AB=ON` (off by
default) and build the DOS program with
`python3 tools/jitbench/build.py --ab`. Run `JITAB` once from FCOM under
the JITWARM boot conditions. The test takes about 46 seconds plus
synchronization and setup. Keep the final screen including the CS value
in decimal and `OK  JITMEM restored`.

* A emits the two LDR instructions and clock load order of b9d604f6.
* B emits LDRD and the clock load order of b85fdc45.
* A1, B1, B2 and A2 each start with an empty cache, 512 KiB arena and
  384 KiB cap. The KiB column reports the actual allocation. Each group
  runs five passes at the original PM32 x64 offsets in the same process.
* Compare the last passes of A1 with B1 and A2 with B2 at equal actual
  sizes. Check for ongoing compilation, evictions and invalidations.
  The order of compilation can still vary. This compares the entire
  entry change, including its effect on code placement.

Only the diagnostic build accepts INT 2Fh AX=E305h. BX and CX are the
E302h limits, DX=4142h and DI=0 (A) or 1 (B). Success returns CF clear
and AX=4142h. Selection affects code generation only. E302h and E303h
restore B. JITAB restores the saved limits via E302h on completion and
handled failures after selection. A forced stop can leave the test
configuration active until reset.

## JITPRE 1.0 with fixed compilation order

In the [JITAB run at CS 1756](jitab-1.0.csv), A1/A2 ended at 9788/9782
chunks/s and B1/B2 at 10462/8138. All four groups had 336 KiB, no
evictions and no invalidations. Both B groups had already reached
their respective plateaus by pass four. Their spread exceeds the
difference between the two templates in either pair.

Build the diagnostic firmware as for JITAB above, including the E306h
and E307h support in this revision. Run `python3 tools/jitbench/build.py --pre`
and start `JITPRE` once from FCOM. The same four groups run three passes
each (about 28 seconds plus setup). Keep the complete screen.

* Before timing, each fresh group requests the start of each of 64 banks
  and its loop exit in address order. Existing entries need no new region.
  The addresses come from assembler labels outside the timed byte stream.
* A preset cache accepts no new translations on misses. Normal validation,
  SRAM promotion, interrupts and fallback to the interpreter remain active.
  The two templates still differ in size and clock load order.
* Pre replaces CompMS and counts regions built at setup. Compare equal Pre
  and KiB with New, Evict and Inv all zero. A lost preset aborts the run.
  JITPRE measures prepared code. It does not measure normal warm-up speed.
* In an AB diagnostic build, INT 2Fh with DX=5052h and AX=E306h requests
  one flat PM32 entry at real-mode DS:SI in direct conventional RAM before
  the first native pass. E307h returns the preset count in BX. Both return
  AX=5052h with CF clear on success. The test restores JITMEM as in JITAB.

## JITPRE result and ordinary PM32 compilation

[The first JITPRE run](jitpre-1.0.csv) at CS 1756 used 336 KiB and
65 preset regions throughout. New, Evict and Inv stayed zero. Averaging
the six printed rates for each template gives 13,827.5 chunks/s for A
and 13,988.8 for B (+1.17%). All six B rates exceed all six A rates.
This compares the complete templates, including code placement.

Prepared B averaged 33.7% above the faster final B pass of JITAB
(10,462). JITPRE also disables new translations and changes the set of
compiled regions. This difference cannot be attributed to compilation
order alone or used as a speedup estimate for regular applications.

To test deferred PM32 branch compilation, run JITWARM 1.1 (JITWRM11.EXE)
on regular unpaged JIT32 with the diagnostic option off. Compare passes
4 and 5 at both arena sizes with the [ordinary baseline](jitwarm-block-entry-1.1.csv).
Sum New across each group to see how many regions were compiled. JITPRE
bypasses the admission decision under test.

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
