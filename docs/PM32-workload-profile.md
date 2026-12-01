# Reference PM32 workload capture (PWB1)

This is a diagnostic capture, not a speed benchmark or a complete replay.
Enable `XLAT_WORKLOAD_PROFILE=ON` with `XLAT_LOG=ON`, `XLAT_PM32=ON` and
`NO_PAGING=ON`. PM32 native entry is bypassed in this build; RM16 JIT,
real-time PIT and normal peripheral handling remain unchanged. The extra
172444 bytes of capture state live in the existing PSRAM xlat allocation;
this can change the available arena or prevent allocation on a tight build.
No capture code or memory is present when the option is off.

Delete the old `pm32-profile.bin` beside `xlat.log` before a fresh session.
Boot, launch UFO, use a short representative sequence of mouse movements,
menu transitions and clicks, then quit normally. Record a short description
of the actions. Submit the binary file plus `xlat.log`. Repeat the same
scenario with ordinary firmware for performance comparisons only after a
fixed-work benchmark has been constructed. Do not use capture-build MIPS.

The capture records pre-dispatch EIP, retired-counter marker, available
instruction bytes (up to 15) and flat/nonflat data addressing mode only for
the direct unpaged 32-bit CS/SS case admitted by PM32. Each interval of 65536 eligible
dispatches contains one 128-dispatch window at a deterministic jittered offset; a bounded reservoir retains up to
32 such windows across the DOS exit interval. `retired` gaps flag potential
discontinuities, including REP bulk work. The samples are NOT complete
basic blocks; offline decoding and consecutive addresses are needed to
identify block boundaries, with truncation and interrupt gaps excluded.
Unsupported or faulting instructions may appear because capture is before
execution. No claim is made about dynamic operand addresses or exact
instruction retirement. Input records are keyboard and enabled mouse events
at the PS/2 interface, not proof of guest consumption. Input storage retains
up to 2048 records and explicitly reports additional lost events.

At normal DOS exit the collector appends a PWB1 frame in `pm32-profile.bin`
using the same safe logging context as xlat.log. Frames represent intervals
between log exits, not exclusive PSP attribution for nested programs. The
counter and input buffer reset on exit. A failed write is reported; remove a
partially written capture before retrying. Captures are sampled from eligible
execution only and may miss phases; timestamps use the 32-bit microsecond
clock and must be compared modulo 2^32. No real-time disk writes on the hot
path. On xlat state release/reset of the whole allocation the profile is
lost, just like the resident xlat log.

PC validation and JSONL extraction (Python standard library only):

    python tools/xlat_test/read_pm32_workload.py pm32-profile.bin --jsonl pm32-profile.jsonl

Host capture and format test (from a temporary working directory):

    cc -std=c11 -O2 -I/path/to/murm386/src/fdos/xlat /path/to/murm386/tools/xlat_test/pm32_workload_test.c -o pwb_test
    ./pwb_test
    python /path/to/murm386/tools/xlat_test/read_pm32_workload.py test.bin

The next benchmark must execute a fixed amount of PM32 work with an identical
checksum and fixed input schedule, with cold and warm measurements separate.
The reference samples determine candidate instruction mixes, control-flow
patterns and reuse; they cannot reconstruct all GEOSCAPE state or cache reuse
from a sampled stream. Do not infer actual working-set size from these samples.
