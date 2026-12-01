# PM32 source protection experiment (RP2350 / NO_PAGING)

Base: fc13b1cf7e08aece860141608088278554446f11.

`XLAT_MPU=ON` enables the experimental hardware-assisted validation path.
Applies to PM32 sources and (since 175ef15+) RM16 HLE bodies, not paged guest
RAM. Requires
an ARM Cortex-M33 build, direct guest PSRAM at 0x11000000 and a writable SRAM
vector table. If initialization refuses the current MPU configuration, all
source checks continue normally.

## Contract

- The existing PM32 contract is unchanged: guest-code mutation is synchronous
  on core0. CPU writes must use the canonical PSRAM mapping. The MPU does not
  intercept RP2350 DMA, core1, or the uncached/untranslated PSRAM aliases.
  Do not enable this experimental option in a configuration with such writers.
  This patch is not a full audit of all device, DMA and host memory writers.
- Use only disabled hardware regions in the current security state, up to
  eight. Existing regions (including stack guards), their MAIR attributes,
  and the privileged background map are preserved. Refuse overlaps, including
  partial overlaps between monitored ranges. Fully contained translations
  may share the hardware region, but each snapshot is verified independently.
- Source addresses are rounded outward to 32-byte boundaries; the entire
  padded range must be direct guest RAM. Install RO before comparing, then
  associate the live token with the matching translation. No token may be
  reused after a fault, eviction, rebind, flush or release. Epoch wrap cannot
  cause a token ABA; token allocation stops at UINT32_MAX.
- Keep the existing software native write-page guard, mark_source, link
  lifetime, serial checks and per-pass bookkeeping. An MPU token authorizes
  only omission of the source comparison. No generated Thumb is changed.
- On an owned precise MemManage data violation (or its forced HardFault
  escalation), revoke the token and disable its MPU region before returning
  to the interrupted instruction. Other exceptions go to the previous vector.
  A fault on a checked source page while a native PM32 chain is active is
  not recoverable by this handler; delegate rather than resume stale code.
  No descriptor scans, freeing, or recompilation from an exception.
- Hardware MPU regions are cleared on cache reset/release. The reserved MAIR
  byte, privileged background-map enable and delegating vector wrappers remain
  installed for the life of the firmware. No other dynamic MPU owner is
  supported while this experiment is active.

## Admission and counters

Eight distinct fresh-pass validation observations are needed before admission.
An unsuccessful admission is retried at eight-check intervals; a lost token
or an idle gap >32 passes resets the candidate's heat. Victims are selected
by approximate saved bytes, with decay for old validation hits. A fault
revokes the hardware range without invalidating every cached translation:
future fresh passes return to exact comparison. No speculative merging of
partially overlapping intervals in this version.

`PM32M hits/saved_bytes/installs/evictions/faults/unavailable` is cumulative,
printed with the other PM32 records when XLAT_LOG is ON. Existing PM32
checks/bytes count actual comparisons (not hardware hits). A comparison
skipped by an MPU hit still marks source pages. Cycle timing and placement diagnostics are described below;
measure end-to-end performance with XLAT_LOG OFF as usual.

First hardware qualification: compare XLAT_MPU OFF/ON with identical firmware
options, run PM32 benchmark/Doom, exercise self-modifying code, writes to
32-byte padding and crossing boundaries, and process exit/reload. Include
IRQ-masked writes (forced HardFault) and a case that writes an unvalidated
protected region during a native chain. A nonzero unavailable count means
no MPU bypass was enabled. Do not enable by default before qualification and
a complete audit of noncanonical/asynchronous memory writers.

## Follow-up: measured validation cost and arena pressure

Base: a037acb6befd4a99cf8d149ff288e909dd160cbf. PMBENCH v2 baseline
(504 MHz, no log): PMB1 9082, PMB4 4425 windows/s. With the initial
MPU patch: 9099 and 4429. With XLAT_LOG enabled: 8336 and 4223.
Per-program deltas: 704599 and 711078 skipped checks, 341415 and
419716 actual checks. Arena evictions 786 and 2058, descriptor-only
0 and 0. This establishes no measurable speedup yet.

The hot MPU hit no longer computes a shifted rank unless at least 32
passes elapsed since its last hit. Saturated scores need no write. This
is equivalent to the previous policy; token lifetime and protection
checks are unchanged. Hit/byte statistics are compiled out without LOG.

With XLAT_LOG and XLAT_MPU, PM32T uses the core0 DWT CYCCNT. The probe
sets TRCENA/CYCCNTENA without resetting the counter; dwt=1 means an
advancing counter, dwt=2 unavailable, dwt=0 not tried. pair is the
minimum observed cost of two consecutive reads. Sampling intervals are
32..95 fresh-pass validations (jittered, approximately 1/64). Each kind
reports n, sampled bytes, raw cycle sum (cycles_hi * 2^32 + cycles_lo),
min/max. Kind 0 = successful MPU hit including token test and hit accounting;
1 = successful fallback including failed token check, admission, comparison
and token recheck; 2/3 = memcmp call with SRAM/PSRAM snapshot respectively.
Kinds 2/3 are subsets of kind 1, not additive. Failed checks are excluded.
Timing ends before mark_source and excludes link publication/promotion.
IRQ time and measurement overhead are included; don't infer a precise
instruction cost from a single average. Samples and counts are cumulative;
subtract n/bytes/cycle sums between program exits, but not min/max.
The timer reads and profiling are absent with XLAT_LOG=OFF.

PM32I (LOG only) classifies arena allocation events that reclaim live
code: full = insufficient total free bytes; fragmented = sufficient total
free bytes and a free descriptor but no usable contiguous interval;
slots = sufficient bytes but no free descriptor (ambiguous pressure).
need/victims sum requested/reclaimed bytes for those events. index_replace
counts replacement of a live entry when all four ways are occupied and
none matches the new key. These are events, not cache misses; a replaced
entry can still belong to live compiled code. Existing PM32V counts the
individual victims. Neither arena placement nor index policy is changed.

## Follow-up: coalesced regions, HLE protection, compaction budget

Base: 175ef15. The PMB4 log showed 757975 actual comparisons (147.9 MB)
against 1.37 M MPU hits: eight narrow regions cover too little of a hot
working set. Three changes.

### Coalescing over untranslated gaps

`pm32_mpu_plan()` (pm32_mpu.h, pure, host-tested) decides one of:

- SHARE: the candidate lies inside a live region. Taken before the
  warm-up: the token is already trusted, no new hardware state.
- EXTEND: grow the live region with the least growth so that the union
  covers the candidate. Allowed when the gap between them is at most
  `PM32_MPU_MERGE_GAP` (16 KiB), the union is at most
  `PM32_MPU_MAX_SPAN` (64 KiB), it overlaps no other live or reserved
  region, and no recently written granule lies in the added bytes. The
  gap bytes need never have been translated. Growth is programmed as a
  superset (RBAR lowered first, then RLAR), so at every moment the
  region covers at least the old range and the token stays valid: the
  older translations keep their bypass and the new one gets it at once.
- NEW / EVICT: as before (free slot, or the lowest-ranked victim when
  the candidate's weight is higher).
- NONE: overlap with a reserved region, or a partial overlap with a live
  region that cannot be extended (Armv8-M regions must not overlap).

Write history: the fault handler records the 256-byte granule
(`PM32_MPU_WRITE_GRAIN`) of each owned fault in a 16-entry ring. A
region is not grown over a granule that has been written recently; a
write inside the candidate's own range (its own SMC) does not block it,
since the candidate itself is going to be revalidated anyway. A write
to a gap page of a coalesced region costs one fault and the token: all
translations in that region return to comparison until a fresh pass
admits it again, now without that granule. This is the decision point
"whether to keep the region protected": data near code is
written repeatedly, so the region is rebuilt narrower around it.

`pm32_mpu_fault_safe()` now gets only the faulting address (one byte),
not the whole region. A store to a gap page is always resumable; a store
to a PM32 source page during a native chain is refused by the software
write-page guard before it reaches the MPU, as before. When PM32 is not
built, a weak default returns true (only HLE uses the MPU).

The rank clock (`pm32_mpu_clock`) is now a separate counter ticked by
each PM32 fresh pass and each HLE link, so both users share the decay.

### HLE (RM16 high-level emulation) bodies

`xlat_rt_hle_link` compared up to 162 signature bytes (`xlat_hle_matches`)
on every linked call. Each HLE binding now carries an MPU slot/token/heat.
A direct-PSRAM body is admitted after eight successful compares (then
retried every eight), or immediately when it lies inside a live region
(SHARE). While the token is trusted, the compare is skipped. A fault or
eviction revokes the token and returns to the compare, with the same
stale/forget path as before. CMake: `XLAT_MPU` no longer requires
`XLAT_PM32`, only `NO_PAGING`.

RM16 translations themselves are not compared per entry: they are
validated through the software code map only when a write hits a
translated page (`validate_local_writes`). The MPU cannot remove a
comparison that does not happen, so RM16 code is unchanged; its HLE
calls were the per-call comparison cost and are now covered.

### Counters

New LOG line, printed before "HLE registered":

    MPU extends=E extend_bytes=B shares=S hle_hits=H hle_saved_bytes=X hle_installs=I faults=F

extends/extend_bytes: region growths and bytes added; shares: candidates
found inside a live region; hle_*: HLE link bypasses, skipped signature
bytes, admitted HLE bodies. PM32M keeps its meaning (cumulative, PM32
and HLE installs/evictions/faults together).

### Tuning (assumptions to check with PMBENCH v2)

`PM32_MPU_MERGE_GAP`, `PM32_MPU_MAX_SPAN`, `PM32_MPU_WRITE_GRAIN` and
`PM32_MPU_WRITE_HISTORY` are compile-time constants. Compare `PM32
checks/bytes` (should fall), `PM32M hits/saved_bytes/faults` and the
new `MPU` line. Many faults with few extends means data is interleaved
with code: lower MERGE_GAP. Few faults and many NONE/evictions: raise
MAX_SPAN. Memory: +96 bytes in SCRATCH_Y on the direct-QSPI VGA256 HSTX
build (main SRAM `.data`/`.bss` unchanged); HLE bindings stay in PSRAM.
