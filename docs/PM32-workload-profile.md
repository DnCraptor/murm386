# Reference workload capture (PWB2)

A diagnostic capture of what the guest executes, in all modes, as input
for fixed-work synthetic tests (PMBENCH and its RM16/PM16 successors). It is
not a speed measurement and not a replay.

Enable `XLAT_WORKLOAD_PROFILE=ON` with `XLAT_LOG=ON`, `XLAT_PM32=ON` and
`NO_PAGING=ON` (not together with `XLAT_STREAM_TRACE`). In this build the
JIT is not entered at all, neither PM32 nor RM16: XRIP executes every guest
instruction and each dispatch passes through `wl_dispatch()` (cpu.c).
Real-time IRQs, the PIT, device emulation and native BIOS hooks are
unchanged. Everything runs slower, so per wall-clock second the main
program gets fewer instructions than usual while IRQs keep their rate:
take instruction mixes and per-handler costs from the capture, the
time split between main code and IRQs from a normal build (stream trace).

## Memory

The state is one PSRAM span of its own (owner 0xfffc), taken in
`reset_umb()` like the stream trace ring: 343 KiB plus 49 KiB per IRQ
trace slot, at most 4 slots (441 KiB). If PSRAM is short it takes fewer
slots, down to none; the boot console prints `[PWB2] ... N IRQ trace
slots` or `[PWB2] no PSRAM span: capture off`. Nothing exists when the
option is off.

## What is recorded (per interval between two DOS exits)

* Exact counters: dispatches by mode (RM, V86, PM16, PM32) and context
  (main, inside a hardware IRQ); retired-counter gaps after an
  instruction (REP iterations and bulk paths) as log2 histograms with
  sums; software INTs by vector and mode; hardware IRQs by vector, served
  by a native hook or by a guest handler, handlers given up (no IRET in
  200 ms), dispatches and microseconds per depth-0 handler (nested IRQs
  included) with a log2 histogram; CR0.PE switches by context; port reads
  and writes by port (0-3FF, others summed).
* Background windows: 128 consecutive dispatches at a jittered offset in
  every 65536, reservoir-sampled down to 48, in all modes and contexts.
* Whole IRQ traces: every dispatch of a sampled depth-0 hardware IRQ
  handler, from delivery to the IRET whose stack frame matches (a
  real-mode IRET of a reflected interrupt does not close it), up to 6144
  steps; reservoir-sampled over all guest-handled IRQs. Flags: done,
  truncated, lost.
* A dictionary of instruction bytes: each recorded step refers to an
  entry (linear address, CS:EIP, mode, up to 15 bytes). Bytes are read
  only where memory is directly addressable (never the VGA aperture or a
  device); self-modified code gets a new entry. 8192 entries (4096 in
  the first captures: GEOSCAPE filled them and lost the bytes of about
  10% of window steps and half of a long IRQ trace); overflow is counted
  and such steps have no bytes.
* Keyboard and mouse input with the dispatch ordinal (up to 1024).

Steps are taken before dispatch: an instruction that faults or is served
by a native hook may appear. Mode flags in each step: data segments not
flat, 32-bit stack, CS base not zero, paging.

## Session

Delete `workload.bin` beside `xlat.log` first. Boot, start the program,
run a short representative scenario, quit normally, and write down what
was done. Each DOS program exit appends one frame (nested programs give
their own frames; intervals, not exclusive attribution). A failed write
is reported on the console; drop such a file.

## Reading

    python tools/xlat_test/read_pm32_workload.py workload.bin [--jsonl out.jsonl]

prints per frame the mode split, retired gaps, IRQ table, top INTs and
ports, CR0 switches and the traces; `--jsonl` gives all records. The same
reader still accepts PWB1 files (`pm32-profile.bin`). For PMBENCH a PWB2
frame also offers `windows`: the runs of flat-CS 32-bit protected-mode
steps with known bytes, in the PWB1 step form.

`tools/modebench` builds a fixed-work RM16/PM16/PM32 + IRQ test from a
PWB2 frame (windows, IRQ traces, counters); see its README.

Host test of the sampling core and the file format:

    tools/xlat_test/run.sh   (builds tools/xlat_test/workload_test.c)

## PWB1

The previous format (PM32-only windows, `pm32-profile.bin`) is no longer
written; existing captures remain readable for `tools/pmbench`.
