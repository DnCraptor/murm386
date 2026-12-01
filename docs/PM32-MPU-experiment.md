# PM32 source protection experiment (RP2350 / NO_PAGING)

Base: fc13b1cf7e08aece860141608088278554446f11.

`XLAT_MPU=ON` enables the experimental hardware-assisted validation path.
Default OFF. Applies to PM32 only, not RM16, HLE or paged guest RAM. Requires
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
skipped by an MPU hit still marks source pages. Cycle timing is deferred;
measure end-to-end performance with XLAT_LOG OFF as usual.

First hardware qualification: compare XLAT_MPU OFF/ON with identical firmware
options, run PM32 benchmark/Doom, exercise self-modifying code, writes to
32-byte padding and crossing boundaries, and process exit/reload. Include
IRQ-masked writes (forced HardFault) and a case that writes an unvalidated
protected region during a native chain. A nonzero unavailable count means
no MPU bypass was enabled. Do not enable by default before qualification and
a complete audit of noncanonical/asynchronous memory writers.
