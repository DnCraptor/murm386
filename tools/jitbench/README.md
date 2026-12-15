# JITBENCH 1.0

Run JITBENCH.EXE without arguments from real DOS in an unpaged murm386
build with the standard PIT/PIC settings. Use a clean boot without
EMM386, DPMI, or TSRs requiring service. The PMBENCH bootstrap runs PM32
at CPL0, temporarily masks all interrupts except IRQ0 and mirrors timer
ticks in the BIOS data area. It restores the PIC masks, A20 and descriptor
tables on return. Do not run on a multitasking host or inside Windows.

Each row starts at a BIOS tick edge, warms up for 6 ticks, then counts
completed chunks in three consecutive 12-tick windows. All four rows
take 168 ticks (9.23 s nominal) plus initial synchronization per row,
loading, mode transitions and reporting. No DOS output in timed windows.

- RM16 and PM32 run native-width variants of the same integer workload.
- x1 loops over one copy. x64 walks 64 identical copies sequentially
  before looping back. Each copy contains its own call target. The x64
  rows exercise code placement and reuse. They do not measure a specific
  cache miss rate. The ring back edge runs once per lap.
- One chunk resets the registers and a stack local, runs 32 iterations
  with arithmetic, rotates, dependent loads/stores, branches and a near
  call, then checks three results against a Python reference. The cost
  of these checks, the counter update and timer poll is included.
- S1, S2, S3 are counts. Total is their sum. Chunks/s is the integer
  part of Total * 1193182 / (36 * 65536). Compare Total for the same row
  across firmware versions. No combined score. Use only runs ending OK.
  FAIL includes wrong results, an empty sample or an observed tick jump
  (including midnight). A delayed guest IRQ can still affect the timing.

Keep the EXE, boot path, clock, JIT settings and instrumentation unchanged.
Use three launches per build and compare per-row medians and ranges.
Record the first launch separately when investigating reuse across EXEC.
S1..S3 expose ongoing warm-up and variation within a run. One count in
Total is the reporting step, not a guarantee of measurement accuracy.
These loops do not cover PM16, graphics, sound or real game instruction mixes.

## Rebuild and test

From the repository root with Python 3.10+ and GNU x86 binutils:

    python3 tools/jitbench/build.py
    python3 tools/jitbench/test.py

The second command also needs Unicorn 2.1. It executes the MZ body with
stubbed DOS and port I/O and synthetic BIOS tick updates at two load
addresses, checks tick wrap, and injects failures. It tests the code and
accounting only. Measure actual speed and interrupt delivery on RP2350.

## Reference before changing RM16 SRAM admission

[Hardware results](baseline-1.0.csv) from 2026-12-15, JITBENCH 1.0,
three separate launches per shell, all OK. Use FCOM as the primary
reference and compare VC launches separately. Each run exits back to
its launcher. The PM32 arena loan ends at process exit. S1 through S3
belong to one launch. On all six runs PM32 x64 slows down within the
row, so keep the individual samples when comparing firmware builds.
