# PMBENCH — fixed-work PM32 surrogate from PWB1

Input: a PWB1 `pm32-profile.bin` or a PWB2 `workload.bin` (its PM32 view;
see docs/PM32-workload-profile.md).

This is an **experimental synthetic CPU/JIT benchmark**, not a replay of the
original game or a substitute for end-to-end game tests. The generator reads
one GEOSCAPE frame from the workload-profile capture using the existing
`tools/xlat_test/read_pm32_workload.py` parser. It disassembles the sampled
instruction bytes with GNU x86 objdump, splits windows at observed entries,
control transfers, retired-counter discontinuities and segment-model changes,
then coalesces identical fragments within each window. It validates the
complete recorded fragment path before generating code.

Each synthetic fragment uses bounded scratch-memory operations with related
x86 mnemonics/operand widths. No original game code, addresses or register
values are executed. Conditional destinations follow a predetermined edge
stream; calls/returns in the capture are represented by edges. Stack samples
use a separate bounded stack. String lengths, memory offsets, cursor surface
and input-to-work mapping are synthetic. Port reads/writes are replaced by RAM
operations. The recorded input events are delivered in their original order to
a synthetic cursor/key workload, at fixed positions in each phase, not at
real-time deadlines. There is no actual VGA rendering, SB/AdLib sound or DOS
file I/O during the timed phase. Segment-model transitions use flat CS and
flat SS, with flat or relative DS/ES. These choices intentionally isolate
PM32 CPU, linking, compilation and code-cache behavior.

## Build on x86-64 Linux / WSL

Requires Python 3 and GNU x86 binutils (`as`, `ld`, `objdump`, `objcopy`, `nm`).
The script runs a native x86-64 verification executable using the same
synthetic workload, with 32-bit guest stack operations emulated explicitly
and segmentation omitted. This validates route consumption, exact window
count, termination and deterministic checksums; it does not validate the
DOS bootstrap, actual segment transitions or protected-mode IRQ handling.

    python3 tools/pmbench/generate_pmbench.py pm32-profile.bin --out build/pmbench

The output consists of PMB1.EXE and PMB4.EXE, assembler listings and JSON
manifests with input and executable SHA-256 values. Both executables use
identical workload counts, events and checksum; PMB4 clones each window's
code four times and alternates the copies in a fixed order. PMB4 therefore
has a larger code footprint; whether it causes eviction must be measured,
not assumed. This is a sensitivity test, not a measured game working set.

## Run on murm386

The supplied MZ bootstrap is intended only for real-mode DOS in murm386 with
NO_PAGING. It enters CPL0 32-bit protected mode using its own GDT/IDT and a
flat code segment, enables A20, masks IRQs except IRQ0 and keeps the existing
PIT divisor and PIC vector bases. It uses the target's default IRQ0 vector 8
and mirrors BIOS tick/motor-counter updates. It does not invoke real-mode
INT 1Ch hooks while in protected mode. Avoid EMM386/DPMI, custom PIC/PIT
settings, TSRs requiring interrupt service, and physical input during the
benchmark. Normal completion restores saved PIC masks, A20 port value,
GDTR/IDTR, and real-mode segments. The original bootstrap completed both five-pass tests on murm386/RP2350
with matching checksums. The v2 reporting and layout changes have not yet
been tested on the device; if it fails or hangs, reboot the emulator.

Use the ordinary JIT build (`XLAT_WORKLOAD_PROFILE=OFF`,
`XLAT_PM32=ON`, `NO_PAGING=ON`, `XLAT_TRACES=OFF`, `PC_SAMPLE=OFF`).
`XLAT_LOG` is optional: disable it for performance-only comparisons and
use it for a separate diagnostic run. Keep the other settings fixed.
Copy the supplied EXEs to the DOS disk and run each without input. Each
performs five passes; only after all five does it report the results.
The title identifies the version, bank count and exact windows/pass.
Each result includes decimal PIT/BIOS ticks, elapsed seconds (rounded to
hundredths), completed windows/second (integer floor), and checksum.
All five must report OK. A zero tick count is invalid, and a failed pass
suppresses the aggregate score. Time includes the scenario and final
checksum, excludes initial data preparation and printing.

    seconds = ticks * 65536 / 1193182
    windows/s = windows_per_pass * 1193182 / (ticks * 65536)

The final line gives the aggregate throughput of passes 2–5 (four times
windows/pass divided by their total elapsed time), not the arithmetic mean
of individual rates. Compare pass 1 separately. The timer resolution is
approximately 55 ms; printed decimal precision does not increase accuracy.
Never treat sampled positions as actual x86 retired-instruction counts.
Use xlat.log only to inspect JIT coverage, compilation, eviction and exits;
no per-pass JIT counters are required or provided.

## Version 2: independent reporting and page isolation

The first hardware logs showed 405,101 code-page exits in PMB1 versus
48,685 in PMB4 (delta between program exits). The original PMB1 layout
placed writable checksum/scratch data next to the end of executable code.
For example, at the observed image load base 0xD740, checksum was at
0x178F4 and the generated code occupied the same 4 KiB page. This was a
benchmark-specific source of page-level write guards, not evidence of
actual self-modifying code. Version 2 inserts full 4096-byte gaps between
bootstrap code and its writable state, the real/PM stack and generated
code, and generated code and mutable workload state. A full page of
separation works for arbitrary DOS paragraph-aligned load bases; merely
aligning the image-relative offset would not. The workload, edge streams,
event sequence, rounds, and expected checksum are unchanged. The code
layout has changed, so establish a new baseline with v2 and do not mix
scores from v1 and v2.

## First capture (2026-12-01)

GEOSCAPE: 100,930,071 recorded instruction-entry events; 32 retained windows
with 4,096 samples, 473 input events. The graph contains 1,120 observed
fragment occurrences after splitting at all observed entry points, 319
unique fragments counted separately within windows, and 371 multi-edge
selector bytes. Each pass executes 4,096 synthetic invocations of each of
32 windows, i.e. 131,072 invocations and 16,777,216 source sample positions
before substitutions/overhead. These are fixed workload counts, not exact
retired instructions. Host validation produced 72B3F597 for both bank counts,
five passes each. Reproduction requires the original PWB1 capture identified
by the manifest, not another capture of GEOSCAPE.
