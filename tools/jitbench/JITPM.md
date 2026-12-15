# JITPM 1.0

Build with `python3 tools/jitbench/build.py --pm`. Run JITPM.EXE once
from real-mode FCOM on an unpaged murm386 JIT32 build. The same boot
requirements as JITBENCH apply. The JITMEM utility is not required.
Keep the complete screen including the final restoration message.

This diagnostic isolates the PM32 x64 workload after the first RM16 SRAM
change. The three FCOM runs of the unmodified JITBENCH 1.0 with that
change are in [rm16-sram-1.0.csv](rm16-sram-1.0.csv).

Each row starts with a fresh cache via INT 2Fh AX=E302h. The DOS image
stays loaded at the same segment. Only x64 runs, with no preceding x1.
Compare rows within this diagnostic separately from JITBENCH 1.0.
There are 6 warm-up ticks plus 3 consecutive 12-tick samples in each row.
Timed work totals about 11.53 s. Synchronization and setup are extra.

| Arena KiB | PM32 cap KiB | Purpose |
|---:|---:|---|
| 512 | 384 | First reference |
| 512 | 0 | XRIP interpreter in PM32 |
| 512 | 64 | Small PM32 cache |
| 1280 | 1024 | Larger arena to accommodate the cap and metadata |
| 512 | 384 | Repeat reference |

Actual is the PM32 allocation reported after the row by AX=E301h, in
whole KiB. It may be below the cap. S1, S2 and S3 count chunks. Total
is their sum. Compare Total and the trend across the three windows.
This tests sensitivity to cache size and JIT availability. It does not
count evictions or separate code generation from execution costs.

The program saves both JITMEM limits, restores them on normal and
handled error exits and reads them back. It cannot restore the previous
compiled code. A hard stop can leave temporary limits until reset.
The Unicorn tests stub the firmware API and timer and verify the original
kernel offsets, reporting, error exits and restoration.

## FCOM reference before the PM32 cut change

[One run of JITPM 1.0](jitpm-1.0.csv) completed with JITMEM restored.
The two 336 KiB rows averaged 4402 chunks in 36 ticks, 28.3% below the
6139 chunks with PM32 JIT disabled. Both reference rows improved from
S1 to S3. The 1024 KiB row also improved but finished below either
reference. These short samples include ongoing compilation.

A translated loop may call a function still running in XRIP. Every RET
can then interrupt XRIP to execute just 12 or 13 guest instructions
before the next CALL misses in this kernel. The previous threshold of
eight reset the consecutive miss counter each time. The experiment
counts branch exits after at most 16 instructions towards the existing
limit of four. XRIP still checks for translated code every 128 instructions
and early entry is available again on a new burst or a productive run.

Repeat the same JITPM.EXE from FCOM. Compare both 336 KiB totals and
their S1 to S3 trends. Use the zero-cap row as the interpreter control.

## FCOM reference after the PM32 cut change

[One run with the short-branch change](jitpm-short-branches-1.0.csv)
completed with JITMEM restored. The two 336 KiB rows averaged 4288
chunks in 36 ticks, down 2.6% from 4402. The 64 KiB row gained 40.9%
and the 1024 KiB row gained 8.1%. The zero-cap control gained 0.4%.
One run per version cannot establish a stable ranking of the cache sizes.

The next experiment compiles one nearby short function together with
its caller. The generated RET still reads the guest stack and compares
the actual EIP with the expected continuation before taking the local
branch. Repeat the same JITPM.EXE with unchanged settings. Compare the
two 336 KiB rows first and retain the zero-cap row as a timing control.
