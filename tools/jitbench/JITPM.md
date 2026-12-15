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
