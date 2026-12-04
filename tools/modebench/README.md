# MODEBENCH — fixed-work RM16/PM16/PM32 + IRQ surrogate from PWB2

Input: a PWB2 `workload.bin` (docs/PM32-workload-profile.md), one frame of
the program (default GEOSCAPE). Output: `MODEB.EXE`, the generated
assembler listing `modeb.s` and the manifest `modeb.json` (capture and EXE
SHA-256, work per phase, expected checksums, the host report).

Like PMBENCH this is a synthetic CPU/JIT benchmark, not a replay of the
game. Sampled instructions are decoded (objdump, 16- or 32-bit by the
captured mode), split into fragments at observed entries, control
transfers, retired-counter gaps and segment-model changes, and replayed
along the captured path (route bytes). Each instruction becomes a related
operation of the same width on bounded scratch memory; control transfers
are graph edges. Steps whose bytes the capture lacks (dictionary
overflow) become simple ALU/load/store operations and are counted in the
manifest (`unknown_steps`). What the substitutions keep, on purpose:

* operand widths, 16-bit code in 16-bit segments, prefixes for 32-bit
  operations in 16-bit code;
* PUSH/POP on a real stack (the depth reached is prefilled), segment
  register reloads (`push ds / pop ds`: a descriptor load in PM16),
  LAR/VERR/SMSW/MOV from CR0 with the result discarded;
* real port reads (3DAh, 388h; result replaced from RAM): I/O exits;
* REP string operations with the captured element count (XRIP
  dispatches a REP once per element: such a run of steps at one address
  is replayed as one REP of that many elements);
* x87 operations as FLD1/FSTP ST(0).

Port writes become RAM stores. CLI/STI/STD become CMC (the test controls
IF itself), privileged loads (LGDT, LMSW, MOV to CR0, ...) become RAM
operations. No result depends on the load address: the generator checks
this by running the EXE at two DOS segments.

## Phases (each pass, fixed work)

| Phase | Code | Context | Work |
|---|---|---|---|
| RM16 | real-mode fragments: main context plus the reflected real-mode IRQ code (BIOS, extender stubs) of the traces | real mode, IF=1, own IVT (IRQ0 only) | `--rm` sample steps |
| PM16 | 16-bit protected-mode main fragments (DOS4GW) | 16-bit CS, 16-bit SS, IF=1 | `--pm16` |
| PM32 | 32-bit main fragments | flat CS/SS, flat or based DS/ES as captured | `--pm32` |
| IRQ | the captured timer-IRQ handler chains | RTC IRQ8 (8192 Hz, always pending), IF=0, main waits in HLT | `--irq` invocations |
| MIX | PM32, PM16 and RM main work in the captured proportions, 64 chunks | RTC IRQ8 at 128 Hz runs the chains concurrently | `--mix` sample steps |

An IRQ chain is one captured handler trace: its PM16, PM32 and RM runs in
the captured order, with real mode switches (far calls into the 16-bit
code segment, CR0.PE to real mode and back, as DOS4GW reflects an
interrupt). Chains are scheduled in a fixed cycle of 32, weighted by the
captured handler-length histogram. Each invocation starts from reset
scratch state and its checksum is compared with the expected one for its
type (`err` counts mismatches). In MIX the number of IRQs depends on
speed; the MIX checksum covers only the main work, which IRQs cannot
change (the generator checks this with two injection patterns).

The IRQ handler is entered through a 32-bit interrupt gate, so its PM32
code runs with IF=0, as the game's handlers do.

Spurious IRQ7 and IRQ15 (vectors 0Fh and 77h) are counted and ignored:
when the RTC is stopped with IF=0 while IRQ8 is already requested, the
PIC delivers IR7 after the next STI. Every other vector of the
protected-mode IDT stops the test: it prints the vector, error code,
EIP, CS, EFLAGS, CR2 and the registers (also on screen line 23, written
directly to video memory before leaving protected mode). An abort sends
EOI to both PICs, so IRQ8 is not left in service for the next program.

## Build on x86-64 Linux / WSL

Requires Python 3, GNU x86 binutils and `pip install unicorn`.

    python3 tools/modebench/generate_modebench.py workload.bin --out build/modebench

The generator first builds the EXE with empty expectations and runs it
completely in unicorn (DOS INT 21h output and exit, port stubs, IRQ8
injected through the IDT gate: at HLT in the IRQ phase, at block
boundaries in MIX). The checksums of that run become the expectations;
the final EXE is then run twice more: at segment 1000h with frequent IRQ8
and at 2345h with rare IRQ8. All passes must report OK. About 40 s.

## Run on murm386

Same requirements as PMBENCH: real-mode DOS without EMM386/DPMI, NO_PAGING
build, no input during the test. The test masks every IRQ except IRQ0 (own
BDA tick mirror in PM and RM) and, in the IRQ and MIX phases, IRQ2/IRQ8;
programs the RTC periodic rate and restores RTC registers A/B, the PIC
masks, A20, GDTR/IDTR on exit. If no RTC interrupts arrive, the IRQ phase
gives up after 60 s and reports an error.

Output per pass and phase: BIOS ticks, seconds, ksteps/s (thousands of
captured sample steps per second; not x86 instructions), checksum, for
IRQ/MIX the number of handler invocations (IRQ: microseconds per
invocation), OK/FAIL with the error count. The last lines give passes
2..N in aggregate. Pass 1 includes compilation (cold).

Compare the same EXE between firmware builds; a different capture or
generator version gives a different workload.

## Versions

v2 (2026-12-03): v1 replayed every captured REP dispatch, which is one
element, as a whole REP of the mean iteration count (85 in PM32), so REP
elements were about 70 % of the PM32 phase instead of a few percent.
Scores of v1 and v2 are not comparable.
