# FDOS XLAT: 32-bit protected mode (PM32)

Base: `4ef1b20c1150ca7a82cd583ad38d88d73f5a15cc` (`jit`).
This document separates implemented components from the intended runtime architecture.
Do not interpret decoding coverage as native execution coverage. Sections 1–5 describe the initial stages; §6 supersedes their statements about enablement, ownership and coherence.

## 1. Scope and boundaries

First execution target: the existing NO_PAGING build (host RAM mapping),
386 protected mode, CS.D=1, SS.B=1, CR0.PE=1,
CR0.PG=0, VM=0, A20=1, direct guest RAM; initially flat CS/SS/DS/ES
(base zero). TF, pending trap, IRQ shadow, HLT and pending enabled IRQ
must prevent native entry. No system/segment-changing instruction runs inside
PM32 native code initially. FS/GS overrides need their own checked segment
context or fall back before the instruction. The existing XRIP does not
implement segment-limit/write-protection checks on ordinary memory accesses
(`protected.c.inl`); PM32 must not pretend that merely checking segment bases
implements full protected-mode semantics. For full x86 protection a later
implementation needs cached limits, access rights and precise exceptions.

Leave paging, V86, PM16, non-flat segments and indirect memory to XRIP in
this first execution configuration. The first milestone must run substantial
32-bit application code, not just a demonstration loop. A separate CMake
switch is planned for native PM32; no selector is enabled by this patch.

## 2. Why a separate front end and cache

`xlat_internal.h` uses uint16_t IP/target/displacement and entry/run offsets.
RM16 links use a complete 32-bit CS:IP key. Widening these structures and
adding mode branches in the existing generated dispatch would change the
well-tested 16-bit path. PM32 uses full EIP as key in its own namespace,
valid only for the admitted flat context, with a separate native trampoline.
Both modes can use `arm_emit.c`, the existing ARM register mapping (EAX..EBX
in r4..r7, EBP/ESI/EDI in r8..r10, ESP in runtime state) and XRIP lazy flags
representation. Do not enlarge or reinterpret the RM16 link table.

Planned: share allocation/eviction infrastructure where appropriate, not
cache identities; keep PM32 and RM16 translations alive across ordinary
mode transitions. Flush on backing-memory change, process invalidation or
paging transition as required. Use a PSRAM arena allocated through the
existing FDOS span allocator, not a permanent new SRAM table. Decide actual
arena sizes from allocation constraints and MAP, not from assumed free RAM.

## 3. Implemented: PM32 decoder and bounded graph

`pm32_decode.h` and `pm32_decode.c` are a self-contained front end with no
XRIP or RM16 ABI changes. Each instruction records full EIP, target, length,
operand and address size, register operands (including AH..BH), immediates,
base/index/scale/displacement, effective segment and override. Supported
address forms: all 32-bit ModR/M and SIB forms, 67h 16-bit ModR/M, moffs,
including base-less SIB and signed disp8. 66h selects 16-bit operand size.
Repeat and segment prefixes are preserved. LEA's segment is metadata only;
its effective offset must not include a segment base. `width` is the default
operand size (or actual string element size); individual operands carry
their own width. LOOP/JCXZ use `addr_width` for the counter. POP memory
operands using ESP require the post-pop effective address in the backend.

Decoded families: MOV, MOVZX/SX, LEA, XCHG, ADD/OR/ADC/SBB/AND/SUB/
XOR/CMP/TEST, INC/DEC, NOT/NEG, shifts/rotates, SHLD/SHRD, MUL/DIV/IMUL,
PUSH/POP, PUSHA/POPA, ENTER/LEAVE, near CALL/JMP/RET (including indirect forms),
Jcc/SETcc, LOOP, MOVS/CMPS/STOS/LODS/SCAS, sign extension, flag operations,
BT/BTS/BTR/BTC, BSF/BSR, XLAT, BOUND, decimal/ASCII adjust and NOP. These are
IR forms, not claims of native support. System instructions, segment loads,
far transfers, INT/IRET, x87, explicit LOCK and unknown forms are rejected.
Repeated prefixes are conservatively rejected. Decoder
never reads beyond the provided direct window or 15 bytes, and on refusal
leaves the output untouched. No guessing lengths of unsupported instructions.

`pm32_discover` builds a reachable graph of up to 96 instructions in caller
workspace. It follows direct branches and fall-through, including back edges,
without traversing CALL/RET or indirect transfers. An unsupported instruction,
out-of-window target, overlapping decode or full graph yields an external
edge, retaining the guest EIP. No dynamic allocation. A later backend may
restrict the decoded subset further, and must stop before an unemitted
instruction. No instruction can be emitted solely because decoding succeeded.

## 4. Required runtime work (not implemented here)

### Memory and invalidation

`xrip_bind_memory` limits `fast_memory_size` to A0000h; `extended_memory`
starts at HMA_START (1 MiB), with separate `extended_memory_size`. XRIP's
`extended_memory_at` checks A20. PM32 must preserve both windows, not treat
[0, phys_mem_size) as one contiguous accessible range: VGA, EMS, UMB and
other indirect addresses need XRIP. Validate the entire width of an access
without unsigned overflow; exit before changing registers/flags/ESP/memory
on an unsupported access. The initial implementation may deliberately accept
only conventional and extended direct RAM, excluding all upper-memory I/O.

Current `xlat_write.h` is limited to 110000h. `XLAT_NOTE_FAR` in cpu.c
explicitly ignores higher addresses; `xlat_note_host_write` clips there too.
PM32 source at or above 110000h cannot be safely cached using these hooks unchanged.
Add PM32 code-write tracking covering every admitted executable physical
range, including native stores, interpreter writes, host writes and backing
changes. Prefer a separate coarse code-presence bitmap with exact live-source
checks on hits; do not expand the existing RM16 hot bitmap to all PSRAM.
Before publishing a native region, mark all source intervals, including
cross-boundary writes; unlink affected entries before any next native edge.
A write overlapping executing source needs a synchronized instruction exit.
Do not free executable storage with outstanding native return addresses.
Until the write/invalidation path is complete, PM32 native entry stays off.

### Native execution

Generate ARM blocks with shared `arm_emit.c` and an independent PM32
trampoline. Reuse XRIP flags ABI, use explicit flag liveness over the graph,
and preserve flags at every external exit. Start with general integer
register and direct memory operations, 8/16-bit partial registers, stack,
near branches/calls/returns and SHLD/SHRD. Memory exceptions, variable shifts,
DIV/IDIV and REP require precise semantics, budget/IRQ checks and tests;
unsupported cases go to XRIP before the instruction. Do not use a C helper
per ordinary guest instruction. The primary/secondary link design can be
adapted to full EIP; resolve mode once at the outer entry, not at each link.

`xlat_enter` currently selects only real mode and calls `xlat_segs_to_xrip`
(real-mode assumptions for ES/DS). PM32 needs a distinct admission/save path:
never reconstruct protected selectors from bases. Preserve existing burst
retirement/deadline accounting, IRQ source and gate semantics. Return to XRIP
for INT, IRET, far transfers, control-register writes and changes in segment
context. Re-evaluate the mode on the next entry. This patch changes neither
`xlat_enter` nor `xlat_armed` nor interpreter write hooks. Plan cut/reentry
for hot PM32 targets without putting PM32 probes in the RM16 link path.

### Qualification

Host tests: independently check decoded instruction lengths, full effective
addresses, flags, stack semantics, fault/refusal before mutation, source
invalidation and chained transitions; run emitted Thumb on ARM/QEMU against
XRIP-equivalent reference with PM32 code at addresses above 64 KiB and 1 MiB.
Then validate protected-mode entry/exit, DOS/4GW and representative workloads
including Doom and other 32-bit programs; measure actual FPS and native
coverage, alongside RM16 control tests. No claimed speedup before the full
execution backend is available and measured.

## 5. Verification for this patch

`tools/xlat_test/pm32_decode_test.c` builds with the host C compiler; no ARM
emulator is needed for this front-end test. 19,919 exact decode cases
(including exhaustive MOV ModR/M/SIB combinations for 8/16/32-bit operands
and both address sizes); each tests every shorter prefix of the encoding.
One million random inputs with exact allocated length were checked with
ASan/UBSan, and graph tests cover back edges, external edges, overlapping
instructions, capacity and the 32-bit address boundary. This verifies the
front end only, not native instruction semantics or firmware execution.

## 5.1. Implemented: native Thumb-2 backend (second patch)

The decoder/graph patch applied to `4ef1b20` is the local base of this patch;
the user's firmware build with the frontend applied succeeded. The existing
RM16 emitter, cache, ABI, selector and firmware target list are unchanged.
New `pm32_native.c/.h` use the shared `arm_emit.c`. This backend is now
capable of producing executable native regions and a shared trampoline, not
just decoding instructions. It is not yet connected to the firmware's cache
owner or XRIP entry selector; the firmware still executes PM32 in XRIP.

### Native layout and control flow

- EAX..EBX in r4..r7, EBP/ESI/EDI in r8..r10, ESP in `x.sp`, r11 points to
  `pm32_runtime_t` whose first field is the existing `xlat_rt_t`. This is a
  separate ABI extension, not a change to the existing RM16 structure.
- The compiler forms basic blocks by following the graph's fall edges (not
  discovery-array adjacency), ending at joins, branch targets, control
  transfers, unsupported instructions or 16 guest instructions. Only block
  starts are public entries. Internal branches are patched to native labels;
  an external branch publishes full EIP and tail-jumps to a common PM32
  dispatcher. The owner publishes valid Thumb entry addresses in 256 direct-
  mapped, 8-byte links keyed by full EIP. Hash/key/code tests occur only on
  external edges. A miss returns to the caller with full EIP; a hit jumps to
  another region without spilling GPRs. This initial table has no automatic
  refill/eviction or secondary bank yet. One AAPCS frame covers the whole chain.
- Each block checks remaining instruction credit, pending IRQ and the signed
  timer difference against the wall deadline BEFORE charging the block.
  A memory refusal returns unused credit including the refused instruction.
  Unsupported decoded instructions exit before executing or charging them.
  Thus GPRs, flags, EIP, and stack are visible at instruction boundaries.
  There is no replenishment of budget inside PM32 native execution yet.
- All integer operations use full completed XRIP lazy arithmetic state (no
  pending representation). For ADD/SUB/logic/NEG/INC/DEC, the computation
  and flags use Thumb-2, with no C call. ADC/SBB native only for width=32.
  Partial registers preserve unaffected bits, including AH..BH. A Jcc directly
  after a suitable arithmetic producer in the same basic block uses ARM NZCV;
  other conditions use the supplied existing `xlat_rt_cond` callback. A
  conservative block-local dead-flags pass removes flag materialization when
  a later register-only full ALU overwrites the flags before any potential
  exit/consumer/helper. It never crosses a block boundary or a guarded access.

### Native coverage and limits

Native MOV/MOVZX/MOVSX, LEA (including 67h addressing), register XCHG, ALU
(except narrow ADC/SBB), INC/DEC, NOT/NEG, PUSH, POP register, near direct and
indirect CALL/JMP, RET including stack adjustment, Jcc, LOOP/JCXZ, SETcc,
LEAVE, CBW/CWDE, CWD/CDQ, CLD/STD, NOP. 32-bit shifts/rotates, 16/32-bit
SHLD/SHRD and two-/three-operand IMUL have native C helpers for their flags
and value calculation, not an interpreter entry. The shift helper follows
XRIP's actual undefined-count choices and preserves AF; count zero preserves
all flags. Deferred: narrow ordinary shifts/rotates, one-operand MUL/IMUL,
DIV/IDIV, REP/string, POP memory, FS/GS memory, protected-mode system and far
transfers, x87. An unsupported root is not published; an unsupported interior
instruction is a synchronized exit. No claims of complete Doom coverage yet.

### Memory and cache publication contract

The caller supplies the conventional and extended direct RAM bounds and a
byte-per-4-KiB-page map covering both RM16 and PM32 live source. The emitted
memory checks reject the hole from conventional RAM end to 1 MiB, accesses
crossing a window end or wrapping UINT32_MAX, and stores touching either
marked page. All checks precede architectural mutation, including ESP for
PUSH/CALL/POP/RET/LEAVE. A refused write goes to XRIP, not a native write
followed by invalidation. This is a conservative initial coherence policy;
false-positive page hits may reduce speed. It does not yet implement owner
publication or write notifications. Before any firmware enablement, the owner
must populate this union map, validate all guest source bytes, handle every
physical and host write and all RM16 native stores, retire invalidated links,
and guard code lifetime, memory rebinding, paging and process switches.
`pm32_runtime_ready` validates the shape of the supplied runtime, not CPU
mode, segment privileges or that this coherence contract has been fulfilled.
The future adapter must enforce §1 and ensure no asynchronous mutation of
cached source during native execution. This backend deliberately is not
called by `xlat_enter` yet. No extra always-resident SRAM is allocated. Link
storage (2 KiB), page bytes, code, graph and compiler workspace are owned by
the caller (planned PSRAM); `pm32_native_workspace_t` is 2240 B, not a native
stack object. Actual stack use depends on the target compiler and options.

### Verification and remaining work

Host tests `pm32_native_test.c` run alongside the frontend tests in `run.sh`.
The local build used the exact `arm_emit.c` at `4ef1b20` (17540 bytes,
FNV1a `9ca88a9e`) and reconstructed matching emitter declarations and
runtime field layout. GCC ASan/UBSan: 1,345,184 differential helper cases
(32-bit shifts and rotates, 16/32-bit double shifts, IMUL), 122,205 compiled
graphs from 200,000 random inputs, entry bounds, undersized-buffer rejection
and output guard checks; no failures. The native generator also compiles
with Clang `--target=arm-none-eabi -mcpu=cortex-m33 -mthumb` with warnings as
errors on this layout. The standalone ARM/Linux test in `run.sh` will run
actual generated Thumb code for loops, SIB, partial registers, linked near
CALL/RET across independently compiled regions, memory guard/side-exit/budget
cases, and 47,104 register-ALU comparisons. It is not run here (no ARM Linux
compiler/runtime or qemu-arm). The full firmware build with the new backend
and RP2350 execution are not yet tested. Host fuzzing is not a substitute for
native execution. Next step: a real cache owner/invalidation and entry path,
then actual ARM tests and firmware enablement, followed by coverage-driven
work on Doom rather than optimizing RM16 benchmark percentages.

## 6. Implemented: executable PM32 cache and XRIP entry (third patch)

Base: local application of the first two PM32 patches over `4ef1b20`.
The user reported successful firmware builds after both earlier patches;
those did not add the new backend to the firmware target list. This patch
adds `pm32_decode.c`, `pm32_native.c`, and `pm32_cache.c` to the actual
firmware build when XLAT + NO_PAGING + XLAT_PM32 are enabled. XLAT_PM32 is
ON by default for NO_PAGING; `-DXLAT_PM32=OFF` restores the old selector.
Hardware execution of this integration is still unqualified.

### Admission and scheduling

`xlat_enter` selects the distinct PM32 adapter for protected mode, not
for VM86 or real mode. Require PE, !PG, CS.D, SS.B, A20, direct conventional
and extended RAM (up to 16 MiB), ES/CS/SS/DS bases zero, no TF, HLT, pending
trap, IRQ shadow or pending enabled IRQ. No privileged, far or system
instruction is translated. FS/GS memory operands remain in XRIP. Segment
limits and write permission on ordinary accesses are not implemented by
XRIP either: the adapter matches its existing semantics, not a complete
386 protection model. Never reload protected selectors from bases.

The native chain keeps its own full EIP namespace and has a separate
trampoline. The adapter copies the actual XRIP lazy flags and GPR pointer;
when native execution ends it publishes EIP, FLAGS/lazy operands and retired
instructions. It uses the existing wall deadline and remaining instruction
credit when MIPS limiting is enabled; otherwise runs until the deadline.
Blocks check IRQ and deadline before execution, and side exits refund unused
credit. No interpreter call or mode change occurs inside a native chain.
Untranslated instructions run in XRIP; try PM32 again after an XRIP chunk,
or after one instruction if returning from a native side exit. RM16's
per-instruction checks and generated hot path are unchanged. Mode changes
are re-evaluated at the outer boundary. One compile attempt per CPU burst,
after two samples of an entry; retry unsupported roots after 32 samples.
A native chain ending at an unknown external target can request compilation
at the synchronized boundary, not from generated code. Compilation is
currently synchronous (not stackful/preempted like the RM16 compiler), so
it may overshoot the wall deadline; execution is not admitted after expiry.

### Ownership, links, source validation and writes

Independent cache in the same native PSRAM allocator: 256 KiB default
code/source ring (`XLAT_PM32_ARENA_KB`, 32–1024), 64 region slots, 1024
persistent index entries, 256 transient native links. The index is keyed
by full EIP and a serial number; serial mismatch means an evicted region.
A compile operates on a private snapshot of up to two 4 KiB pages and
publishes only after checking the source against guest RAM. The region's
contiguous source span (including gaps) is copied beside the code. The
ring evicts overlapping chunks and reused region slots before publishing.
An eviction/compile cannot occur inside the running trampoline. The code
sync barrier is shared with RM16. The 256 KiB default owner is ~322 KiB
including graph, compiler scratch, snapshot, index, page bytes and staging
code; all allocated lazily in PSRAM. Allocation failure leaves PM32 in XRIP.
The small runtime and counters are static; no new RAM_4_EXT allocation.

At the beginning of each native chain clear the 256-entry *native link*
table and build the union page map from the existing RM16 code map. The
persistent compiled code and index remain resident across chains and
RM16/PM32 mode switches. First entry to a region in the chain checks its
source bytes, marks the source pages, then publishes its native link.
The generated dispatcher calls an optional AAPCS link-miss resolver to
validate a cached target without spilling live guest GPRs. It never invokes
XRIP or compiles code. Subsequent direct link hits incur no source comparison,
no per-edge mode/epoch test, no GPR spill. A collision or first edge to a
new cached region uses the resolver; a miss returns to the adapter. On the
next native chain no stale published links from the previous chain survive.
The write guard refuses any store touching a validated PM32 source page or
an existing RM16 code page, before any guest mutation. A store into an
unvalidated cached source page is allowed: future first-entry validation
will refuse a stale translation. The union covers HLE source too. External
writes by XRIP, RM16 or DOS are caught when the target is next validated,
including writes above 0x110000. No second hot write hook or enlarged RM16
bitmap. This conservative page protection can side-exit on unrelated data
on the same page. As for RM16, the owner assumes synchronous core0 guest
code mutation: no asynchronous code/backing writes while native code runs.
The existing `xlat_flush` and `xlat_release` hooks reset the owner on paging,
process/backing changes and pool release; memory base/extent is also compared
at entry. No source-validation or page-map scan across the entire PM32 cache.
Memory XCHG is explicitly refused (the prior backend could accept it without
a store guard); register XCHG remains native. REP and one-operand MUL/DIV,
x87 and other unimplemented instructions still use XRIP.

### Verification and first hardware qualification

`pm32_cache_test.c`: ASan/UBSan on exact existing emitter + reconstructed
matching headers, both 32 and 256 KiB ring; each run 207 compilations,
139 evictions, 2 invalidations, 214 source checks. Tests cover page union,
cross-page source, cache-link refill, writes between passes and to unchecked
source inside a pass, stale index, cache/extent reset, IRQ and no compile
credit. Host tests do not execute generated Thumb. The previous 1,345,184
shift/IMUL comparisons and 200,000 fuzz inputs (122,205 compiled regions)
were rerun without error. The new decoder/backend/owner compile for
Cortex-M33 with Clang using reconstructed header declarations. Real firmware
build, actual ARM/Linux test and hardware execution not yet performed.
`run.sh` adds cache tests and an ARM test that executes the real lazy-link
resolver from the trampoline and checks registers, EIP and budget. No ARM
Linux runtime is available in this environment.

New cumulative log records: `PM32` translations, rejections, evictions,
source invalidations/checks/bytes and allocation failures; `PM32R` entries,
refills, misses, executed guest instructions, native-chain microseconds and
compile microseconds. Appended to existing XLAT log on DOS program exit;
requires the existing RM16 log allocation (`XLAT_LOG=ON`). First run:
Doom 1.9 DOS/4GW timedemo, compare with XLAT_PM32=OFF on same firmware
configuration, and preserve xlat.log. Also validate RM16 CheckIt and SI as
compatibility controls. No FPS gain claimed until measured. These are first
runtime qualification tests, not instructions for a benchmark-specific fix.

### First firmware build: header integration fix

The first RP2350 GCC build (XLAT_PM32=ON, XLAT_LOG=OFF,
XLAT_TRACES=OFF) failed in cpu.c: XRIP's `reg` and `ea` object-like
macros expanded PM32 decoder member declarations. Include `pm32_cache.h`
in cpu.c before these aliases; do not include it for the first time in
`murm_adapter.inl`. This changes no generated code or configuration.
The full firmware build still needs qualification. For comparable timedemo
results, vary only XLAT_PM32: XLAT_TRACES controls RM16 translation of
acyclic regions, not logging, and PC_SAMPLE controls a separate sampler.

### Diagnostic build SRAM headroom (jit32, 2b07d42)

The v1.29 and v1.30 diagnostic linker maps show 20,720 and 20,148 bytes
between `__end__` and `__HeapLimit`, respectively, before runtime allocations.
The 572-byte loss is not proof of runtime heap exhaustion. The v1.30 map
uses 528 of 4096 bytes in SCRATCH_Y, with neither core stack in this bank.
For direct-QSPI VGA256 HSTX builds only, place the 1536-byte PC sampling
histogram in a NOLOAD section in SCRATCH_Y. `ps_restart()` clears the
histogram before starting SysTick. Other configurations retain the original
placement. This does not change the number of buckets or the JIT arenas.
Expected main heap recovery: approximately 1536 bytes (alignment and linker
stubs may affect the final map). Runtime boot recovery is not yet verified.

### Shared RM16 / PM32 PSRAM arena (initial revision)

The first diagnostic FastDoom run booted successfully, but reported zero
PM32 translations and one alloc_fail (which formerly included trampoline
emission failure). Native XMS EMBs and the JIT share a PSRAM pool. Do not
reserve a second fixed PM32 cache from XMS at startup. On first eligible
PM32 entry, take an aligned tail of the existing RM16 code/source ring if
at least 128 KiB of RM16 remains. No outstanding RM16 trampoline is allowed;
flush RM16 links, invalidate its SRAM mirror, and discard suspended compiler
work before publishing the tail to PM32. RM16 metadata, compilation workspace,
log buffer and the native span's original allocation do not move. A short
DOS/BIOS excursion does not change the partition. Ordinary flushes preserve
both cache allocations; a machine reset releases the entire native pool.
A subsequent RM-only program retains the smaller RM16 ring until reset.
If the existing ring cannot supply a request, try the native pool; on failure
halve the PM32 code/source ring down to 32 KiB. The allocation includes PM32
metadata and work buffers; the ring bounds use the actual selected size.
Trampoline emission is checked before any allocation, with a separate
init_fail counter. Existing PM32 logs report arena_kb and init_fail; Q ring
continues to report the remaining RM16 ring. No change to guest XMS size
when reusing the existing RM16 allocation. Hardware qualification pending.

### First shared-arena hardware run: admission and lifetime

FastDoom reported arena_kb=256, Q ring=190K, alloc_fail=init_fail=0,
26,938 translations, 19,186 evictions and 7,688 source invalidations.
PM32 consumed 100,070,636 us compiling and 8,768,693 us executing
13,450,344 guest instructions. These are cumulative PM32 counters;
no normal Doom 1.9 completion record was captured. A 64-region directory
and two-observation admission were inappropriate for this workload.

- Borrow a variable-size tail from RM16, with a 64 KiB RM16 minimum.
  `XLAT_PM32_ARENA_KB` is now a cap (default 384); actual size depends on
  the allocated RM16 span and PM32 metadata. No independent XMS span.
- Return the whole loan on DOS process termination, through both normal
  EXEC unwinding and non-EXEC child termination. Ordinary mode switches
  and cache flushes retain the split. Defer return while RM16 owns a
  native frame; PM32 must also have released its native frame.
- 256 region descriptors, 2048 index entries in four-way sets, 1024 hot
  counters. Reuse invalid descriptors before evicting a live one.
- Require eight observations (including after eviction; reduced to one in
  `d065326`, see "Admission threshold and block size"), refuse compilation
  with guest IF clear, and charge actual compilation cost including failure:
  nine microseconds of cooldown per microsecond spent compiling. Keep debt
  on ordinary cache flush; native execution and XRIP remain available.
  This caps the steady-state compiler share to about 10%, but individual
  compilations are still synchronous and may exceed a CPU slice. It does
  not establish Doom compatibility or guarantee positive net speedup.
- Host tests cover allocation bounds, active-frame release refusal and
  simulated compiler cooldown across a 32-bit timer wrap. Hardware
  qualification of this revision remains necessary.

### PM32 per-chain setup: sparse publication

The subsequent FastDoom run reports 391 translations, 279 evictions, zero
source invalidations, 1,756,484 us compiling, 548,325 native entries and
751,863 source checks (88,831,041 bytes). Native execution accounts for
14,716,282 us and 15,500,083 guest instructions; it excludes cache entry
preparation. RM16 returns to 512 KiB after process exit. Doom 1.9 still
failed to progress past its title screen; no normal exit log was captured.

Do not zero the entire PSRAM link and page tables or scan the RM16 bitmap
on every native entry. Record the distinct link slots and code pages
published during the current chain. Clear those only before the next
chain. Keep RM16 and PM32 protection bits separate; rebuild the RM16
protection only when the RM16 owner publishes, rebuilds or clears its
code/HLE map. A region spans at most two pages, so the list is bounded by
twice the number of region descriptors; link slots are deduplicated.
Source comparisons remain mandatory before the first use in each chain.
No change to the native ABI, x86 instruction semantics or IRQ rules.

### PM32 call graphs and exact source runs

After sparse publication, Doom386 completes and PM32 storage returns to
RM16 on exit. FastDoom deltas (after subtracting Doom386's cumulative totals):
483,886 entries, 11,626,328 guest instructions, 4,645,463 us native time,
4,313,243 us compilation, 532,121 source checks / 59,287,866 bytes.
This is only 24 instructions per entry and 2.50 MIPS inside native code.

Discover local direct CALL targets and 32-bit return continuations within
an existing bounded code window. Emit a direct edge to the local callee;
RET still reads the actual guest stack and dispatches to the real target.
Indirect CALLs discover only their potential return continuation. All
existing per-block budget, IRQ, memory guards and dynamic fallback remain.

Store and compare only decoded instruction runs, sorted and merged by
address, rather than the entire enclosing interval. Data in holes cannot
cause false invalidation. Keep conservative page protection for the full
source span. The compact records share the existing ring allocation.
Hardware speedup remains to be measured.

### PM32 call-graph regression; shared SRAM and CPU-time admission

The next Doom386 run (2026-11-30 01:02:58 log) reported 9,400
translations, 4,773 invalidations, 42,244,813 us compiling and
50,313,583 guest instructions in 29,517,485 us of native execution.
The previous run had 6,357 translations, 2,104 invalidations and
85,820,114 guest instructions in 36,058,623 us, with 23,353,343 us
compiling. These are not identical timedemos; normalized native throughput
fell from 2.38 to 1.70 MIPS. Revert the entire call-graph/source-run
experiment rather than keep a coupled change with a measured regression.

During the existing PM32 PSRAM loan, disable RM16's SRAM mirror and
loan the existing executable SRAM buffer to PM32. RM16 retains its PSRAM
trampoline and code; on process termination the regular reset recreates
its SRAM mirror. PM32 places its position-independent trampoline in SRAM
and uses two equal slots for hot region copies. Only promote after 32
validated root lookups, before native entry; no copy/eviction is allowed
inside a native frame. Source comparison remains mandatory. A replaced
region uses its original PSRAM address until it warms up again. No new
resident SRAM arena is allocated. PM32S reports promotions, lookups of
SRAM entries and copy time (not guest instruction counts).

Replace wall-time cooldown with actual guest execution credit. Charge
nine times measured compiler time, including failures, and earn credit
from completed native or XRIP guest execution only, capped per slice.
Negative credit survives ordinary cache flush, and is reset on release.
An individual synchronous compilation can still overrun its slice.
Hardware qualification is required; no predicted FPS is asserted.

### PM32 source validation alignment and root preflight

The 2026-11-30 01:44:06 log reports a single Doom386 run and two X-COM
PM32 clients. Subtracting cumulative PM32 counters at process boundaries:
Doom386 39,994,894 native instructions / 16,236,319 us, INTRO 25,870,257 /
2,027,845 us, GEOSCAPE 342,163,620 / 68,723,081 us. GEOSCAPE alone
compared 534,143,111 source bytes in 3,892,340 validations, compiled for
15,150,779 us, and recorded no source invalidations. Doom386 recorded
2,423 invalidations and 18,342,529 us compiling. These are not identical
benchmark sequences and do not prove a change in gameplay FPS.

Keep the immutable source snapshot's low two address bits equal to the
guest source. The firmware dos_api_memcmp word path otherwise falls back
to byte comparison. The region allocation accounts for up to three extra
padding bytes and keeps native entry alignment. SRAM mirrors preserve the
same offset. A root which fails decoding or the emitter's own admission
predicate returns before copying the two-page snapshot; successful roots
still undergo normal snapshot discovery, emission and exact validation.
No change to coherence, compiler budget, or arena ownership.

### PM32 hot-path code generation and source locality

The 2026-11-30 01:15:06 log contains the previous 01:02:58 run followed
by a fresh boot. The new Doom386 exit reports 28,060,781 PM32 instructions
in 6,626,739 us, 4,092,579 us compiling, 825,281 native entries, 887,129
source checks (71,975,630 bytes), and 771,733 SRAM entry lookups. Native
throughput rose to 4.23 MIPS, but total CPU throughput remained 1.46 MIPS.
The runs are not identical timedemos. Do not claim a game FPS improvement.

Copy the immutable source snapshot with a promoted SRAM region, within
its existing slot; preserve exact source comparison and page protection.
Use the root index result directly after the validation pass setup, except
when compilation publishes a new index or a pass wrap clears it.

Emit one complete range guard for consecutive 32-bit PUSH/POP operations
on registers (and immediate PUSH), excluding ESP operands. A failed span
exits before its first operation and refunds the remaining block debit.
XRIP handles any partial success and eventual fault. Ordinary memory
checks and 16-bit operands remain supported by the scalar path. Remove
only the redundant page_count check after direct bounds validation;
runtime_ready still validates the table extent. Combine block budget
compare/debit and use direct ARM MOV for 32-bit register copies. No new
SRAM allocation or changes to mode admission or arena lifetimes.

### PM32 context handoff and adjacent native sessions

The 2026-11-30 02:04:53 GEOSCAPE exit (subtracting the preceding COMMAND
exit for cumulative PM32 counters) reports 347,840,124 instructions,
3,797,233 trampoline entries, 2,325,901 missed external links, 4,343,561
source checks and 536,077,328 checked bytes, without a PM32 invalidation.
Native-chain time was 63,256,324 us and compiler time 12,780,702 us.
M describes mixed bursts only, not all CPU time; B xrip describes XRIP-only
bursts. Link misses and trampoline entries are not full context switches.

Use a non-authoritative direct-mapped tag table (4 KiB in the shared
PSRAM metadata) to cut XRIP at known published branch/call/return targets.
A matching tag must also have a live index entry. A collision only loses
an early cut; bounded periodic probes continue to discover new entries.
The admission gate counts cold samples before marshalling CPU state. Only
actual side exits request one scalar instruction; a branch miss runs a
normal interpreter chunk. A cold continuation after the scalar fallback
is sampled by the admission gate without full native entry. Four failed
or short (fewer than eight instructions) attempts disarm the early cuts
and scalar retry for the rest of the CPU slice, as in RM16; ordinary chunk
probes remain available. The eight-instruction floor is a heuristic, not
a measured break-even threshold.

Within one pm32_enter() invocation, adjacent native chains may reuse the
validation pass and published links, because checked source pages cannot
be written and no external code runs between these chains. Compilation
clears published links before possible eviction, and SRAM replacement
clears links before overwriting a live slot. The bounded page journal
refuses publication on exhaustion; the next continuation can reset it.
An ordinary begin after XRIP or device/DOS service always starts a fresh
validation pass. No assumption of globally instrumented host writes.

PM32C logs full PM32 entry attempts (calls), successful outer CPU context
runs (ran), total time spent inside these attempts (us), admission skips,
early cuts, scalar continuation misses, short native runs and reused
validation passes. Subtract PM32R us and compile_us from PM32C us for the aggregate
outside-trampoline and outside-compilation overhead, not the register
save/restore cost alone. Counters are cumulative; compare process deltas.
No FPS prediction; hardware measurement is required.

### PM32 instruction coverage: string operations

Prioritize instruction coverage before further cache tuning. MOVS, STOS,
LODS, CMPS and SCAS use one native helper call for an entire string, with
8/16/32-bit operands, 16/32-bit address size, DF in both directions, and
F2/F3 repetition. Source FS/GS overrides still leave to XRIP; destination
is ES regardless of override. Port strings INS/OUTS remain in XRIP.
An isolated basic block gives the helper its own initial budget debit;
it refunds that debit and charges each XRIP-style REP step, including
zero-count completion when no comparison terminated repetition. Checks
for IRQ and wall deadline occur between elements. Each memory element
is fully checked before any mutation, including both destination pages.
A non-direct or protected access resumes at the original prefix with
all completed elements committed and the unexecuted element uncharged.
Comparisons replace the six arithmetic flags, preserving other flags.
The helper marshals only EAX/ECX/ESI/EDI and returns to the same native
frame on completion. No new cache state, arena or mode admission change.
This is coverage, not an optimized bulk-copy or VGA path. Device memory
and FS/GS source operands keep their existing XRIP semantics.
The native test suite includes scalar differential helper tests and
emitted ARM execution tests for REP completion, budget and protected
page restart; actual ARM execution requires an ARM host or qemu-arm.

### PM32 instruction coverage: integer arithmetic

F6/F7 MUL, IMUL, DIV and IDIV accept register or checked direct-memory
sources at 8/16/32 bits. The helper uses the implicit AX or DX:AX / EDX:EAX
pair; the generated code marshals EAX/EDX only and continues in the same
native frame. Division by zero or an out-of-range quotient changes no
guest registers or flags, refunds the unexecuted instructions and leaves
at the faulting EIP for XRIP to deliver #DE. Signed minimum / -1 is checked
before division to avoid C overflow. Byte and word unsigned MUL reproduce
XRIP's SZP updates; signed MUL and dword MUL preserve SZP. DIV/IDIV preserve
both resolved and lazy flags.

ADC/SBB now accept narrow operands using a native arithmetic helper with
carry at the guest least-significant bit; the original 32-bit ALU path
is unchanged. Ordinary shifts and rotates accept 8/16/32 bits, preserve
flags at a masked count of zero, and reproduce XRIP's deterministic CF/OF
for large counts. The XRIP /6 SHL alias is normalized to /4 at decode.
Existing double shifts and multi-operand IMUL retain their semantics.
Register, memory and immediate variants use the same operand machinery.
No new cache state, arena or mode admission changes.

### PM32 instruction coverage: stack and flags

PUSHA/PUSHAD, POPA/POPAD and ENTER (both operand sizes, all nesting
levels) execute inside the native frame. Preflight every direct memory
access before changing any registers or memory; an overlapping ENTER
frame is copied in architectural push order. Preserve XRIP's 16-bit
ENTER BP traversal and SP local allocation on a 32-bit stack. POPA
ignores the saved SP/ESP slot. POP r/m16/32 checks the stack source and
post-pop destination before publishing ESP, including XRIP's no-index
SIB base scaling. Existing PUSH/POP register and LEAVE paths remain.

PUSHF/PUSHFD and LAHF use XRIP's 7FD5/D5 flag image with bit 1 set.
SAHF, CLC, STC and CMC preserve other flags and synchronize lazy CF.
POPF/POPFD apply the same CPL/IOPL mask as XRIP; CS.RPL equals CPL in
admitted protected-mode code. A change of IF or TF is refused before
any stack consumption, so XRIP updates its IRQ source/debug policy.
CLI/STI and other privilege or mode changes remain in XRIP.
No new cache state, arena or mode admission changes.

### PM32 instruction coverage: bit strings and remaining integer operations

BT/BTS/BTR/BTC cover both operand widths, registers and memory, and both
register and immediate indices. Signed register indices in memory adjust
the word/dword address before validation; immediate indices only select a
bit of that operand. Address-size 16 wraps the adjusted offset. Check the
actual destination and both pages before any flags or memory change.
BSF/BSR keep the destination at zero source and update ZF only, like XRIP.
XLAT supports both address sizes; FS/GS sources still leave to XRIP.
BOUND checks both signed bounds after validating the entire read, and
hands off at the original EIP for #BR without consuming the instruction.
DAA/DAS/AAA/AAS/AAM/AAD reproduce XRIP flags, including undefined-bit
policy; AAM zero remains a #DE side exit. The XRIP 82h and F6/F7 /1 aliases
are accepted. Memory XCHG uses the existing guarded direct-memory path,
completes the store before changing the address register, and retains
XRIP's single guest CPU semantics (no new inter-core bus-lock protocol).
Explicit LOCK prefixes stay in XRIP; the native direct-memory ABI already
excludes asynchronous writers. Match XRIP's no-index SIB base scaling in
the common EA generator, not just POP. No cache or scheduler changes.
486 BSWAP/XADD/CMPXCHG are not implemented by the current XRIP decoder;
do not enable them only in PM32. Their future implementation must change
both engines together. SALC remains in XRIP as an optional undocumented
opcode. Segment and x87 coverage are separate work.

### PM32 instruction coverage: segment addressing and selector reads

The PM32 runtime carries the two current FS/GS bases and all six selectors
(20 additional bytes before possible struct tail padding). The adapter
refreshes them at every entry from XRIP. The code-cache key remains EIP;
no segment base or selector value is embedded in compiled regions. CS,
SS, DS and ES must still have zero bases. Ordinary memory operands, XLAT,
post-pop memory destinations, signed memory bit indices and string sources
now use FS/GS. Add the base after address-size wrapping and signed bit
index adjustment. LEA remains an offset-only operation. String ES
addresses are unchanged; STOS/SCAS ignore source overrides. All accesses
retain the existing direct-memory and protected-page checks.
MOV r/m,Sreg reads the current selector (word in memory, zero-extended
in a 32-bit register). PUSH Sreg uses the operand-size stack slot for
all six selectors. ARPL matches XRIP: only ZF changes and RPL is raised
when needed. A memory ARPL uses the conservative write guard before
checking RPL. Segment loads (including POP Sreg, MOV Sreg,r/m, LDS/LES/
LFS/LGS/LSS), far transfers and descriptor operations remain in XRIP:
these can fault, alter hidden descriptor state, or change IRQ/mode rules.
The new coverage matches XRIP's existing memory semantics; it does not
add segment limit or descriptor access-right enforcement. No paging,
cache, dispatcher, or arena policy changes. x87 remains separate.

### PM32 instruction coverage: x87

D8..DF register and memory forms use the existing FPU object and
fpu_exec1/2, not a second floating-point implementation. Standalone
FWAIT checks the same CR0.MP/TS condition as XRIP; ESC checks EM/TS
before accessing the FPU. An unavailable helper or insufficient native
stack causes a precise side exit. The decoder admits only implemented
forms that cannot call cpu_setexc; the full direct memory extent is
validated before the helper, including source-code page protection for
stores. 66h selects the 14/94-byte rather than 28/108-byte environment
or state image. FS/GS and address-size overrides use ordinary PM32 EA.
FNSTSW AX marshals only EAX, preserving its high half. FCMOV and FCOMI/
FUCOMI (including pop variants) synchronize only the lazy/EFLAGS state
needed by the original CPU callbacks. All other GPRs remain resident.
No full XRIP handoff on successful x87 execution. Unsupported forms,
non-direct memory, protected writes and #NM are handled by XRIP.
The current FPU implementation's precision, exception and tag-word
limitations are unchanged. No new cache, dispatcher or arena policy.
The adapter callback is in HIGH_FLASH_AREA; the native emitter and
front end already reside there. Native ARM tests use a callback probe;
these test the emitted ABI and guard/side-exit semantics, not FPU math.

### PM32 instruction coverage: port I/O and IF

IN/OUT cover immediate and DX ports, byte/word/dword widths. INS/OUTS
use the existing isolated string path, including REP, address-size and
source segment overrides. Before INS reads a device, check the entire
RAM destination and its write pages; OUTS checks the direct source.
Successful elements update CX/SI/DI and debit budget exactly as XRIP.
IOPL violations leave to XRIP for TSS permissions or #GP. The audited
RM16 byte/word output whitelist is reused. Dword writes have their own
PC dispatch; only the default no-op is admitted here. Device writes
that can change guest memory or mapping stay on the synchronized path.
IDE PIO data reads and Emulink data reads are also left to XRIP, since
these can perform transfer-completion or storage callbacks.
CLI updates IF and IRQ source in the live runtime. STI with an IF
transition completes, publishes the shadow and returns at the next EIP.
No cache or scheduling policy change. The IO adapter is in high flash.

### PM32 profiling

With XLAT_LOG, PM32E counts actual native trampoline returns by exit
kind, including no-progress returns, and separates guarded address and
code-page failures. Other helper refusals are the remaining side exits.
Root decoder/backend refusals are separate from other compile failures.
PM32A counts admission skips and XRIP steps in chunks starting in PM32
(excluding nested/service execution). PM32P is a bounded 32-slot sample
(16 exit, 8 reject, 8 XRIP slots)
of full EIPs: kind 1 helper/other side, 2 memory, 3 protected code, 4
root decode refusal, 5 backend refusal, 6 XRIP chunk START. Memory
address is the most recent one; bytes_le is up to four guest bytes in
little-endian order. Counts are exact for the current retained key;
collisions lose the previous key (profile_lost). Kind 6 counts samples,
not executions of that opcode. The old RM16 P/X summaries no longer
attribute a PM32-containing burst to its truncated final IP. PM32E/A
are cumulative like PM32R/C. No logging in every native instruction.

### PM32 diagnostic SRAM placement

The v1.30 IO/profile map has 19,860 bytes between __end__ and
__HeapLimit before runtime allocations, versus 20,720 in the working
v1.29 map. These are different revisions, not a measurement of free
runtime heap. On direct-QSPI VGA256/HSTX builds, SCRATCH_Y has 2,032
bytes unused after VGA data and the PC sampler's NOLOAD histogram.
Place the PM32 runtime, counters, previous counter snapshot and profile
in the initialized scratch_y section. The supplied v1.30 map gives a
combined size of 1,184 bytes. Expected heap capacity: about 21,044
bytes, with 848 bytes remaining in SCRATCH_Y, before alignment/stub
changes. The startup copy preserves zero initialization on every boot.
Other builds keep BSS; no change to cache capacity or opcode coverage.

### PM32 VGA aperture access

MOV/MOVZX/MOVSX, XLAT and segment-selector stores now have an out-of-line
VGA branch on direct-address failure. It admits a whole byte/word/dword
access in A0000..BFFFF and invokes the same physical bus callbacks used
by RM16 and XRIP. Direct RAM execution is unchanged, including the JIT
write-page guard. No GPR spill or XRIP decoder is needed for these forms.

MOVS/STOS/LODS/CMPS/SCAS and INS use the bus callbacks per element when a
source or destination lies in VGA. Both operands are validated before
reading a VGA latch; the original REP budget, interrupt and DF rules
remain. Source segment and 16-bit index wrapping still apply. OUTS from
VGA passes the source address to the port adapter, which preflights IOPL,
stack space and port admission before reading the latch. An access crossing
a mapping boundary, a protected RAM write or a missing callback remains
XRIP. Two callback pointers add eight bytes to the RP2350 runtime;
no additional main-heap allocation, cache tables or arenas.

### PM32 VGA scalar RMW

ALU, INC/DEC, NEG/NOT, shifts/rotates, SHLD/SHRD, XCHG, SETcc, ARPL,
BSF/BSR and two/three-operand IMUL now use the same scalar emitter on
VGA and RAM. On the VGA branch the complete aperture and both necessary
callbacks are admitted before any read. Eight bytes of aligned host stack
stage the address and operand; no additional static SRAM or heap. The
existing flag emitter and helpers operate on this staged operand. The
bus store is performed only for write forms (ARPL only on ZF, double
shifts only for nonzero counts). Ordinary shifts match XRIP's VGA
read/write even at zero count. BT/BTS/BTR/BTC use their existing signed
bit-index helper and the same aperture checks. RAM write guards remain.
The memory scalar join discards ARM NZCV provenance, so a following Jcc
uses the guest lazy flags rather than stale callback flags. Register-only
flag fusion is unchanged. No policy or cache-size changes.

### PM32 VGA compound operands and precise faults

PUSH/POP r/m, near indirect CALL/JMP, MUL/IMUL/DIV/IDIV and BOUND now
admit explicit VGA memory operands. PUSH/CALL preflight the direct stack
write before reading a VGA latch; POP keeps ESP unchanged until the
checked destination write completes. The implicit stack remains direct
RAM only. Ordinary stack groups are unchanged. BOUND reads the upper
VGA bound only after the lower bound succeeds, as in XRIP.

For DIV/IDIV and BOUND, PM32_EXIT_DE/PM32_EXIT_BR return through the
normal trampoline, charging the faulting instruction (as XRIP does)
and refunding only later unexecuted instructions. No result or guest
flags are committed on fault. The synchronized CPU loop delivers the
vector through its installed fault point before any new instruction,
IRQ or deadline check; the original EIP and ESP are preserved. Thus
faulting VGA operands are not read twice. PM32E counts these as STOP,
not memory side exits. No new runtime fields or allocations.

The x87 memory guard admits whole VGA operands, including 14/28-byte
and 94/108-byte images. The existing fpu_exec2 path performs the actual
bus accesses and retains its #NM preflight. Crossing mapping boundaries,
protected RAM writes, absent callbacks, implicit VGA stacks and far
control transfers remain synchronized XRIP operations.

### PM32 segment and descriptor operations

MOV/POP Sreg and LDS/LES/LFS/LGS/LSS now share XRIP descriptor validation
and installation. FS/GS bases and the six selectors are refreshed in
live runtime, so subsequent instructions in the same chain see the new
values. A nonflat ES/DS/SS, 16-bit stack or SS interrupt shadow completes
the instruction and exits at the next EIP. LSS also sets the shadow in
XRIP, matching MOV/POP SS. Failed admission leaves ESP/GPRs and segments
unchanged before synchronized XRIP execution.

LAR/LSL and VERR/VERW share visibility/type predicates with XRIP, change
only ZF, and preserve the LAR/LSL destination on failure. SLDT/STR/SMSW,
SGDT/SIDT/LGDT/LIDT, LLDT/LTR and CLTS are admitted. Descriptor and table
memory must be direct RAM (including extended memory); accessed/busy
writes check both covered pages before committing any state. CPL checks
precede privileged effects. Null and invalid selectors are ordinary
ZF=0 results for queries. Other failures use the synchronized path so
XRIP raises the original exception. Descriptor lookup does not cache
GDT/LDT values in generated code. System operations with operands in
VGA remain XRIP. One optional callback pointer adds four bytes to the
RP2350 runtime; no heap or arena changes.

### PM32 special registers, LOCK and direct far transfers

LMSW and MOV CR0/CR2/CR3/DR0..DR7 use the existing system callback;
CPL must be zero, CR3 writes flush the existing TLB, and LMSW cannot
clear PE. A CR0 write changing PE or PG is charged and exits at its
successor, with the new value in io_value. The CPU adapter commits it
only after leaving the trampoline, ending the cache pass and publishing
GPRs/EIP/flags, so set_paging can safely flush the caches.

Valid LOCK memory read-modify-write encodings use the ordinary RMW
emitter; no guest IRQ can interleave an instruction and there is only
one emulated CPU. This matches XRIP's current single-CPU model, not a
new hardware bus-lock guarantee. Invalid encodings remain XRIP. SALC
uses the live guest CF without altering flags (unless XRIP_NO_SALC).

Immediate and indirect far CALL/JMP and RETF (with optional release)
execute for direct flat 32-bit code at the same CPL. Offset/selector
operands and the full stack span and accessed-bit write are preflighted
before committing. The existing dispatch uses the new full EIP and live
CS selector. Call gates, task switches, outer-level returns, nonflat or
16-bit targets and non-direct operands use the synchronized transfer
completion path below.

### PM32 interrupt and transfer completion

INT imm8, INT3, INTO, IRET/IRETD and HLT are decoded and emitted. INTO
without OF advances normally. Interrupt/trap gates and IRET at the same
CPL can stay in PM32 when CS is flat 32-bit and the entire frame, IDT/GDT
or LDT span, and descriptor accessed-bit write pass the direct-memory
checks. Gate width is independent of operand width. The helper updates
live CS, EIP, ESP, EFLAGS and the IRQ source. IRET restores flags using
XRIP's old-CPL/IOPL mask. TF, VM and task returns use the slow path.

Complex interrupt and far transfers, including task/call gates and
privilege changes, reuse XRIP's existing semantic functions after the
native frame leaves and the cache pass ends. The generated block charges
one instruction and hands off the original decoded ctl, length, and
operand; the synchronized CPU loop completes it before IRQ or deadline
checks, under its installed exception frame. Faults use the original
instruction EIP/ESP, while successful CALL/INT pushes the successor EIP.
No opcode fetch/decode or duplicate guest instruction charge is needed.
HLT is completed at this same boundary, including its CPL check. Four
bytes in the PM32 runtime store transfer_ctl; io_value is reused. No
heap allocations or arena changes.

### PM32 opcode coverage audit (b4ef89d)

The primary instruction families implemented by XRIP have corresponding
PM32 decoding. The 0F system and integer groups are covered except the
private BIOS escape 0F FF, which XRIP rejects in protected mode. BSWAP,
XADD, CMPXCHG and test-register moves are not implemented by this XRIP;
adding them would extend the underlying CPU, not just the translator.

Match existing XRIP behavior for repeated size prefixes (idempotent),
last segment and REP prefix, ignored REP on non-string instructions,
SETcc's unused ModR/M reg field, word-to-word MOVZX/MOVSX aliases and
D9 /2 FNOP aliases. Mixed LOCK/REP and invalid LOCK operands still exit.
AAM 0 now emits a precise #DE with the existing fault exit, charging one
instruction and retaining original EIP, registers and flags.

The decoder test enumerates a canonical instance of each primary family
and all 256 second bytes x 256 ModR/M bytes x four size combinations
for 0F, including truncations. This establishes decoder admission, not
proof of native semantic equivalence. Runtime guards, paging, non-flat
CS/SS/DS/ES, PM16, VGA/system memory restrictions, IRQ shadows and
unimplemented CPU features remain separate execution-coverage tasks.
No runtime ABI, arena, SRAM or heap change.

### PM32 non-flat data and stack bases

PM32 admits nonzero ES, DS and SS bases with flat CS, code32, stack32,
no paging and the existing direct-memory and IRQ admission rules. The
cache specializes for zero versus nonzero ES/DS/SS as a group. Flat
regions emit exactly the former scalar address and stack code. Segmented
regions add live bases after effective-offset wrapping. No base value is
embedded in ARM code. Flat and segmented regions share the same arena,
with distinct model-tagged index and heat keys. Resume hints distinguish
both models. A model switch at begin() drops published EIP-only links and
starts a fresh validation pass, but preserves compiled regions and SRAM
copies. Changing nonzero bases within the segmented model does not require
recompilation. A segment load that makes an all-zero data/stack model
non-flat stops after committing its effects.

LEA and architectural ESP/EBP/ESI/EDI remain offsets. Implicit stack
accesses, grouped pushes/pops, ENTER, segment pops and POPF use SS;
far CALL/RETF and INT/IRET fast paths use the same linear stack addresses.
Strings use live source base and ES destination, including addr16 wrap.
Guard and code-page checks apply to linear addresses, not offsets. Like
XRIP, ordinary accesses do not gain descriptor-limit checks here.
Non-flat CS, stack16, PM16, paging and unsupported memory stay XRIP.
There is no extra runtime state or arena allocation; the model bit shares
existing cache keys and hint flags. Switching models preserves warm blocks
subject to the normal shared arena eviction and source validation rules.

### PM32 reuse-aware arena placement

Replace sequential ring overwrite with an address-ordered directory of live
regions. Allocate in a free gap when a descriptor is available; otherwise
choose the contiguous interval whose most valuable victim has the lowest
LRU-2 rank, then minimize the number of victims. If only descriptors are
exhausted, evict the least valuable region even outside the chosen gap.
Rank uses the second most recent distinct successful source-validation pass,
then the most recent one. This samples reuse, not every executed instruction;
never-used and once-used regions have no second timestamp. Older reused code
is not permanently pinned. The ordered directory and monotonic deque keep
placement linear in the descriptor count. No live code, source snapshot or
SRAM mirror is relocated; serial checks and the existing link invalidation
and source-validation boundaries still apply to overwritten regions.
Metadata grows by one 32-bit timestamp per region and a byte per slot plus
one count, partly offset by removing the ring cursor and next-slot cursor.
The allocator uses a 256-byte temporary deque only during compilation.
The code arena remains a loan from RM16; its reported size may shrink slightly
with metadata overhead. No new native instructions or per-native-edge checks.
Admission, compilation credit, SRAM promotion and index replacement policies
are unchanged. PM32V reports byte-space victims, descriptor-only victims,
placements without eviction, and placement time in microseconds (included in
compile_us). These are cumulative counters. Hardware performance is unverified.

### Admission threshold and block size (d065326, 44cbdc1)

`d065326` lowered the cold-root admission threshold from eight observations
to one: an eligible root (IF set, deadline not expired, compilation credit
non-negative, no `wait` back-off after a rejection) is compiled on its first
sample, including again after eviction or invalidation. The rest of the
admission gate is unchanged; compilation credit still bounds the compiler
share. The value is `PM32_HOT_THRESHOLD` in `pm32_cache.h` (default `1u`)
and can be overridden with `-DPM32_HOT_THRESHOLD=...`. `pm32_cache_test`
derives its expected cold samples from it, and `run.sh` runs the test with
both the default and 8, so the multi-sample path stays covered.

`44cbdc1` raised `PM32_BLOCK_INSNS` (the longest straight-line chunk emitted
as one block, and therefore the longest grouped PUSH/POP span) from 16 to 24.
A stack group never crosses a chunk: 24 pushes span at most 96 bytes, still
within two pages for the combined guard. `pm32_native_test` executes
`PM32_BLOCK_INSNS + 6` pushes, with and without a protected page under the
second group. Hardware performance of both changes is unverified.


### Overlapping roots: regions end at published code

The streaming trace (`docs/stream-trace.md`) of GEOSCAPE showed the arena
filled by many translations of the same code. A region publishes entries
only at its block leaders. An XRIP chunk, a side exit or an IRQ return
leaves the guest in the middle of a block, and every such EIP became a new
root whose region translated the whole reachable function again: in one
90 s stretch, 610 translations covered about 16 KiB of distinct x86 code
with 4.1 MB of Thumb-2 (one function: roots 284AD6, 284E63, 284EA9,
284F71, 284FC6, 2850CC, each 10–13 KiB). The native working set exceeded
the 16 KiB XIP cache: about 4 cache misses per guest instruction, about
1.2 µs per instruction instead of 0.05, plus continuous eviction.

Two rules in `pm32_cache.c`:

* `compile` discovers with `pm32_discover_until`: an instruction other than
  the root which already has a live published entry (`find_entry`, same
  segment model) is not discovered again; the edge leaves through the
  ordinary branch exit and is linked to that entry by `refill`.
* A root inside the source span of a live region of the same model is left
  to XRIP `COVERED_HITS` (4) times, each followed by a `COVERED_WAIT` (8)
  back-off, so that a one-off resume point runs on to a published entry. If
  it recurs, it is translated; the first rule keeps that region to the code
  not yet published. Counted as `PM32A covered=` (XLAT_LOG) and as the
  `covered` admission refusal in the stream trace.

`pm32_decode_test` checks `pm32_discover_until` (stop at a fall-through,
at a later instruction, never at the root). Hardware effect unverified.

### Cold paths after the blocks

After the overlap change the slow GEOSCAPE phase still ran at about
1.16 µs per guest instruction with about 3.5 XIP misses per µs (regression
over the stream trace: about 0.12 µs per instruction plus 0.3 µs per miss;
SD flushes excluded: runs right after a flush are no slower). The emitter
produced about 110 bytes of Thumb-2 per x86 instruction, and most of that
never runs: every memory guard carried its VGA callback arm and its side
exit inline (about 100 of its 140 bytes), and every block its budget exit.
The XIP cache line fetches all of it.

`pm32_native.c` now records these rare paths as stubs in the workspace
(`pm32_native_cold_t`, `PM32_COLD_STUBS` = 160, about 5 KiB of the PSRAM
cache metadata) and emits them after the last block, before the edge fixes:

* A guard keeps only its direct-address and write-page checks and the
  `LR = mem + addr` step in line; each failing check branches straight to
  the stub (`guard_checks` / `guard_tail`). The stub is the former inline
  tail, unchanged: the VGA callback arm, the XLAT_LOG side kind, the refund
  and the side exit. A VGA completion branches back to the successor of the
  access, which the caller records with `join` instead of patching an
  inline label.
* A block keeps its budget/IRQ/deadline checks; the three branches go to a
  stub with its budget exit.

The hot branches are entered with unchanged register state, so the stub
code is the same code at another address; the exits, refunds and VGA
semantics are unchanged. The nested stack guard of the VGA PUSH/CALL arm
stays inside its stub. A full stub table, a buffer over 64 KiB (16-bit stub
positions) or more than five refusal branches fall back to inline
emission. On GEOSCAPE regions (root 28516C) the in-line part of a region
halves: the rasterizer loop block at 28517A shrinks from 984 to 512 bytes,
the last block of the region starts at 5.4 instead of 10.1 KiB; total size
drops by about 3% (no `pass` branch over the cold tail, no `run` branch
after the budget checks).

`pm32_native_test` executes regions at the device's buffer size (stubs out
of line) and, as a second build with `PM32_COLD_STUBS=1`, with nearly
everything inline. Hardware effect unverified.

### Links kept across passes

With the cold paths out of line (trace TRACE00_3) native PM32 ran at 0.232
µs per guest instruction instead of 0.304; the rasterizer regions
(28516C, 285049, 2850E3) at about 1.02 instead of 1.29. Link refills then
cost 13% of all native time and 24% in the rasterizer: a run of about
280 µs needed about 9 refills of 7.4 µs each. Every fresh pass (each
`pm32_enter` after XRIP or device service) cleared all links, so every
run looked each cross-region target up again in the PSRAM index, region
table and page journal; with MPU protection about 88% of those lookups
only confirmed a still-trusted token.

A link whose target region was MPU-trusted when the link was made is now
kept by a fresh pass (`link_owner`, `keep_sticky_links` in
`pm32_cache.c`), together with the whole page journal, so the sources of
kept links stay refused to native stores and to an MPU fault inside a
chain. Argument: the source was exact when the link was made; since then
the MPU slot covered it, and any write to it by XRIP, a device or the host
revokes the token (`disable_slot`), which advances
`pm32_mpu_revocations`. Everything is dropped (the old behavior) when, at
a fresh pass,

* any MPU token was revoked since the previous fresh pass (fault, slot
  eviction or reprogramming, clear; also by HLE),
* the RM16 code map changed,
* the page journal is half full (`PASS_PAGES/2`).

`clear_published_links` (compile, compaction, SRAM slot replacement, model
switch) drops kept links too; a compile now always clears links, also
outside a continuation, because the next pass would otherwise keep links
into evicted code. Before that, `stamp_sticky_links` records the use of
kept regions for LRU-2 retention, since their passes never refilled them.
Links into unprotected regions and the region validation itself are
unchanged. Kept journal pages of unused regions are only conservative
(more refused stores, never fewer). Counted as `PM32A kept=` (XLAT_LOG).

Without XLAT_MPU nothing is kept. `pm32_cache_test` replaces the MPU by a
test hook (`pm32_test_protected`, `pm32_test_revocations`) and checks
keeping, page protection, revocation with a changed source, RM16 change,
compile and an unprotected target. Hardware effect unverified.

First hardware run (TRACE00_4): link refills fell from 772k / 5.47 s to
215k / 0.99 s; the rasterizer regions went from about 1.05 to 0.57 µs per
guest instruction (285049, 2850E3, 28519A). The tight loops 2824C0,
2825CB, 25E7E0 became slower instead, 0.071 -> 0.081 µs: a kept link
still entered the PSRAM copy of a region that a root entry had promoted
to SRAM meanwhile (before, every pass refilled and got the SRAM copy).
`promote` now drops the kept links into the promoted region
(`drop_region_links`); `pm32_cache_test` checks it with a second entry
of a promoted region.

Second run (TRACE00_5): the tight loops are back at 0.065 µs per guest
instruction (0.071 before kept links); the rasterizer stays at about
0.62-0.68.

### Bulk REP MOVSD into VGA

TRACE00_5: the largest single native consumer in GEOSCAPE is now 25A950,
`rep movsd es:[edi], fs:[esi]` copying a frame into the A000 aperture:
4.28 M dwords in 3.98 s, 0.93 µs per dword, one `vga_write` callback per
element through `pm32_string_exec`. XRIP already copies such frames in
bulk (`rep_movsd_to_video`, `pc_guest_video_copy`: whole dwords, plain
chain-4 writes with all planes enabled, map 1, no bank offset).

`pm32_runtime_t.vga_copy` (optional) is that copy;
`pm32_string_exec` uses it for REP MOVSD with 32-bit addresses, DF=0,
dword-aligned source and destination in A0000-AFFFF, at least two
elements, in chunks bounded by 512 dwords, ECX and the budget, with the
budget/IRQ/deadline check between chunks. Registers and budget end as on
the per-element path; a refusal (other VGA modes, a source outside guest
RAM) falls back to it. `pm32_native_test` checks chunking, the budget
bound and both fallbacks. The runtime grows by one pointer (SCRATCH_Y +4).

### REP MOVS/STOS within guest RAM

MODEBENCH v1 (trace of the short variant) spent 7.8 of 10.3 s of PM32
native time in four `rep movsd`/`rep stosb` instructions: 0.37-0.45 us
per element, all of it in `pm32_string_exec`, which validates every
element (direct range, write-protected page, VGA), checks budget, IRQ and
deadline, and moves it. GEOSCAPE itself retires about 2.3 M REP elements
in the PM32 main context per 33 M dispatches.

REP MOVS and REP STOS with 32-bit addresses and DF=0 now take chunks of at
most 4 KiB (and at most ECX and the budget) when the whole destination
and, for MOVS, the whole source are directly addressable guest RAM and no
destination page is write-protected: a chunk spans at most two pages, so
the first and last byte cover the check. The chunk is then moved element
by element in ascending order, exactly as the per-element path, so
overlapping operands give the same result. Budget, IRQ and deadline are
checked between chunks. Anything refused (VGA, a protected page, an
address range crossing the end of RAM, 16-bit addresses, DF=1, LODS,
CMPS, SCAS) takes the per-element path, which stops at the same element.
The differential test in `pm32_native_test` covers these cases against
the element-by-element reference; two more cases check a 12000-byte
MOVSD and the budget bound of a STOSB.

### Code density of the PM32 emitter

The MODEBENCH XLAT_LOG run (IF=0 compile patch) showed the arena
thrashing: 1369 compilations, 1205 evictions in a 339 KB arena, ARM code
13x (GEOSCAPE) to 27x (MODEBENCH) the x86 bytes. A direct memory access
cost about 140 bytes: a 54-byte hot guard and an 86-byte cold stub
(conventional-memory check, VGA arm, inline side exit). Measured on the
GEOSCAPE PM32 encodings (`/tmp/dens`: marginal ARM bytes per instruction
of a 9x-repeated straight line, weighted by frequency) the average was
76.7 bytes per x86 instruction; it is now 37.4:

| x86 | before | after |
|---|---|---|
| `mov ebx,[eax]` | 136 | 48 |
| `mov eax,[abs32]` | 150 | 54 |
| `rep movsd` | 160 | 66 |
| `cmp dword [abs32],1` | 228 | 98 |
| `inc ebx` (flags overwritten by the next one) | 26 | 6 |
| `jnz rel32` (lazy flags, light-head entry stub) | 139 | 82 |
| `jmp short` (entry stub of the light head) | 72 | 22 |

* Breakdown of the 4626 hot MODEBENCH roots (2.8 KB ARM each, host
  profile, 2026-12-04): block heads 12 %, cold paths 29 % of which the
  inline VGA arms of scalar memory ops 16 % (113 bytes each: a second
  copy of the op body around the two callbacks), ALU 16 %, MOV 20 %.
  Now 2649 bytes per region (-6.4 %):
  * Light block heads. A block whose only predecessor is a branch or a
    straight fall inside the region (not the root, a return site or a
    string) only debits its cost: 10 bytes instead of 42. Any cycle
    through it also passes a block with two or more predecessors (or the
    root), whose head checks budget, IRQ and clock. Its exported entry is
    a cold stub, `BL entry; .hword ip; B.W body` (12 bytes; SH_ENTRY
    checks budget > 0, IRQ and clock and refuses through SH_BUDGET), so an
    outside entry behaves as at a full head. In limited (MIPS) mode the
    budget may go negative by one acyclic path. 68 % of the blocks.
    The first version exported no entry for light blocks: MODEB with
    XLAT_LOG ran 23.5 M PM32 instructions in XRIP instead of 12.9 M
    (links from other regions, IRQ returns), `covered` 1250 instead of
    864, and the PM32 phase lost 6 %.
  * Shared VGA arm of scalar ops: `vga_rmw` checks the span and BOTH
    callbacks, reads, returns linear and value; the op body runs once on
    an 8-byte host stack slot (LR), `vga_w` writes it back. ARPL and
    SHLD/SHRD (conditional write-back) keep the inline arm.
  * Now 2314 bytes per region (-12.6 % from 2649), weighted 37.4:
    * Effective address in place: a base, index or scaled register is
      read where it lives; only ESP and the 16-bit wrap go through R0.
    * MOV/MOVZX/MOVSX of 1/2/4 bytes: the guard leaves `r2 = mem` (no
      cold path resumes there) and the access is `[r2, r0]` straight from
      or into a whole resident guest register.
    * VGA arm of a 1/2/4-byte MOV: `MOVS; BL vga_rs/ws; .hword remaining,
      ip` — a refusal leaves through SH_SIDE itself, so no separate side
      exit (XLAT_LOG keeps it, it records the reason).
    * VGA arm of a read-only scalar op (CMP/TEST, ALU reg,[mem], IMUL,
      SCAS): the callback value goes to `io_value` (free outside the IO
      and system callbacks), LR points at it and the arm branches back
      into the hot body: no second copy of the body (98 instead of 144
      bytes for `cmp dword [abs32],1`). Read-modify-write ops keep the
      shared `vga_rmw` arm.
    * Write page checks with 16-bit LSRS/ADDS (the flags are dead there).
    * Lazy record: CF into bit 8 of the op halfword with `ITE CS; MOVW;
      MOVW` (10 bytes instead of 16); the ARM flags stay for a fused Jcc.
    * 32-bit ALU/INC/DEC/NEG use the resident guest registers in place
      (no copies into R2/R3); with dead flags the result goes straight
      into the destination (`add eax,ebx` is one ADD).
    * `flags_dead`: INC/DEC followed by INC/DEC (CF passes through both)
      skips the first record (`inc esi; dec ecx; jnz`).
    * Exits and the condition helper call load their constants with
      16-bit MOVS (the flags are dead there).
* The hot guard of a 1/2/4-byte access admits both direct ranges with
  one comparison each and no branch: `offset = linear - 1 MiB` below
  `ext_lim[size]` (`ext_span - bytes + 1`, zero when nothing fits), else
  (ITT CS) `linear` below `low_lim[size]` (`mem_size - bytes + 1`).
  Below 1 MiB the offset wraps above any `ext_lim`; at or above it the
  linear address is above any `low_lim` (`mem_size <= A0000h`). Other
  sizes compare `offset + bytes` with `ext_span` and check conventional
  memory on the cold path, which branches back. The first version checked
  conventional memory only on the cold path (a BL per access): MODEBENCH
  keeps its data and stack below 640 KB and its PM32 phase lost 7 %
  (1402 against 1511 ksteps/s). `pm32_runtime_set_memory()` /
  `PM32_MEM_INIT()` set `x.mem_size`, `ext_end`, `ext_span`, `ext_lim` and
  `low_lim`; `pm32_runtime_ready` checks they agree (runtime +28 B).
* One copy per region of the rare sequences, reached by BL with the
  arguments in halfwords after it: side exit (steps to refund, EIP),
  budget/IRQ/deadline exit (EIP), conventional-memory check for reads and
  for writes of other sizes (returns to LR with LR = direct pointer,
  else to LR+4),
  plain VGA read/write callback (returns to LR+4, refusal to LR), and the
  whole string-instruction call (GPR marshalling, `pm32_string_exec`,
  exit). A cold stub of a MOV load is now 34 bytes. Without a free call
  slot (`call[]`, 640 per region) or in a buffer over 64 KiB the old inline
  sequences are emitted.
* An absolute address is one constant (it was `mov #0` and up to three
  ADDs).
* A Jcc/LOOP to a region node is one conditional branch; the last edge of
  a block is deferred and the layout places its target next, so the
  branch disappears (fall-through of Jcc, JMP, block ends).

Not yet reduced: the per-block budget/IRQ/deadline check (38 hot bytes on
every block, every block is an entry), the lazy-flag materialization of
CMP/SUB to memory, and the condition helper call of a non-fused Jcc.

### Open items from the GEOSCAPE workload capture (PWB2, 2026-12-03)

The capture interprets every instruction, so its proportions are those of
the reference interpreter, not of the JIT build. GEOSCAPE: 58.3 M
dispatches; main context PM32 56.4 %, PM16 11.7 %, RM 1.1 %; inside IRQs
PM32 20.9 %, PM16 7.9 %, RM 2.0 %. 6085 timer IRQs, 2898 instructions
each on average; about 8300 CR0.PE switches to real mode inside IRQs
(DOS4GW reflects the timer to the BIOS). `tools/modebench` turns the
capture into a fixed-work test; these items are measured with it.

* **PM32 inside IRQ handlers.** `pm32_enter` passed
  `pm32_compile_allowed && ifl` to `pm32_cache_probe_mode`, and `begin`
  refused with IF clear: a handler entered through an interrupt gate runs
  with IF=0 throughout, so PM32 code that only runs in IRQ handlers (the
  game's timer/music handler, about 70 % of the IRQ instructions) was never
  compiled and stayed in XRIP. The refusal was a policy of the first
  cache revision, not a correctness condition: native code takes IF from
  the runtime (`rt->intr` is the constant zero with IF clear), and a
  synchronous compilation delays a pending IRQ the same way with IF set.
  Compilation no longer depends on IF; the credit bounds the compiler share
  as before. A compilation inside a handler delays that handler once
  (2-4 ms in MODEBENCH). Measure: MODEBENCH IRQ phase before/after.
* **Compiler cost and credit.** MODEBT v2 trace: 135 PM32 compilations,
  median 2.7 ms (mean 4.0 ms) for a median of 51 x86 bytes (1 KB ARM).
  At nine microseconds of credit per compiler microsecond the PM32 phase
  of the short run had 34,500 `no-credit` refusals: hot branch targets
  waited in XRIP (2.83 M of 6.56 M PM32 instructions), loops alternated
  between native code and XRIP for seconds. `PM32T` in xlat.log now splits
  the compiler time: window snapshot (two pages copied from PSRAM),
  discovery, emission, source recheck, placement, publication.
  MODEB with XLAT_LOG (2026-12-04): 1057 compilations, 4.29 s, i.e. 4.1 ms
  each: snapshot 0.74, discovery 0.54, emission 1.80, placement 0.43,
  publication 0.25 ms. The compiler runs XIP from Flash and its data is in
  PSRAM: both share the 16 KiB XIP cache with the guest. Host profile of
  the 4626 hot MODEBENCH roots: 38 nodes, 2.8 KB ARM, 123 k x86-64
  instructions per region. Reduced since:
  * the snapshot is filled in 256-byte chunks as discovery reaches them
    (`pm32_discover_fill`), not the whole 8 KiB window. The source recheck
    and the stored copy cover [lo, hi), which includes bytes between the
    nodes that discovery never read (a jumped-over gap): those chunks are
    copied before the recheck. The first version did not, and its MODEB
    log showed `reject=75` (0 before): such roots waited in XRIP and the
    MIX phase lost 15 %. The
    `snapshot` phase of PM32T is now near zero, the copies are counted in
    `discover`;
  * discovery checks a known start and both overlap cases in one scan of a
    packed start/length array (480 bytes) instead of two scans of the
    52-byte nodes;
  * `arm_thumb_imm` derives the only rotation from the top set bit instead
    of trying 24.
  Host instructions per region -14 %; graphs are identical for all 5829
  MODEBENCH PM32 EIPs.
* **INT 33h from PM32** (5644 calls): detect the native mouse driver (for
  example at firmware start) and call it directly, without the expensive
  reflection path; run the guest code only if the INT 33h vector has been
  replaced by a user driver at run time.
* **INT 31h DPMI** (1840 calls from PM16): replace the DPMI host entirely
  by a native one; there are many sources to start from, including open
  ones such as DOS32/A.
