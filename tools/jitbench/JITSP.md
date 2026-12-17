# JITSP 1.0

## Ordinary JITWARM baseline

The [JITWARM 1.1 run after deferred branch compilation](jitwarm-deferred-exit-1.1.csv)
used the same test as the [earlier run](jitwarm-block-entry-1.1.csv).
Rates below are the means of passes 4 and 5. New and CompMS are sums of
the displayed values for all five passes.

| Actual KiB | Earlier chunks/s | Deferred chunks/s | New before / after | CompMS before / after |
|---:|---:|---:|---:|---:|
| 336 | 9954.5 | 13647 | 174 / 112 | 370 / 270 |
| 1024 | 10158.5 | 12741 | 166 / 137 | 358 / 305 |

Neither run showed evictions or invalidations. The interpreter controls
were 3120 and 3112 chunks/s. Each allocation starts a separate sequence
of translations. The different region counts prevent attributing the
rate difference to the arena size alone.

## Local CALL and RET

The diagnostic holds the LDRD polling sequence and compilation order
fixed. A updates the runtime ESP at both CALL and RET. B omits the
intermediate ESP writes on a private register-only path with no ESP
operand. Both push the real return address to checked guest memory.
An early stop at the callee commits the adjusted ESP. An external entry
or resumed call still uses the actual stack and RET.

Build unpaged JIT32 with `-DXLAT_PM32_POLL_AB=ON`, then run
`python3 tools/jitbench/build.py --sp` to build JITSP.EXE. Start JITSP
once from real-mode FCOM under the [JITPRE conditions](JITWARM.md).
The test takes about 28 seconds plus setup and synchronization. Check
for equal KiB and Pre, zero New, Evict and Inv, and the final JITMEM
restoration message. Compare both A groups with both B groups.

INT 2Fh AX=E305h accepts DX=5350h for this comparison. DI=0 selects A
and DI=1 selects B. On success AX echoes the signature. E302h restores
the default generator when the original limits are restored. The
existing DX=4142h selection still compares the two poll sequences.

## Result at CS 1756

[One hardware run](jitsp-1.0.csv) averaged 14,123.5 chunks/s for A
and 14,214.5 for B (+0.64%). The B1/A1 and B2/A2 gains were 0.69%
and 0.59%. All twelve rows reported 336 KiB, 65 preset regions,
512 native instructions per chunk and zero New, Evict and Inv.
This result covers the measured PM32 workload at this code placement.

## JITRET 1.0

Build with the same diagnostic option and
`python3 tools/jitbench/build.py --ret`. Run JITRET.EXE once under
the same conditions, keeping the entire screen. The guest kernel,
128 preset addresses and ABBA schedule are unchanged. Both groups
use paired ESP and LDRD. INT 2Fh AX=E305h with DX=5254h selects
standard polling (DI=0) or experimental return-site polling (DI=1).

In B, an internal return from a short register-only leaf to a 32-bit
register INC/DEC and JZ/JNZ may defer IRQ and clock sampling through
those two instructions. The taken edge must reach a fully checked loop
head. The other edge leaves the region. The return-site budget check
and the full checks for independent entry remain in place. A test raises
IRQ with the CALL stack write and verifies where each variant stops.
This experiment is disabled on normal builds and after JITMEM restore.

## JITRET result at CS 1756

[The 12 measured rows](jitret-1.0.csv) all had 336 KiB, Pre 65, Nat/ch
512 and zero New, Evict and Inv. A averaged 13,744.0 chunks/s and B
14,274.3 (+3.86%). B1/A1 gained 3.85% and B2/A2 gained 3.87%.
The lowest B was 14,216, above the highest A of 13,773. The previous
JITSP B used the same policy as JITRET A and averaged 14,214.5.
The change in baseline between runs makes the within-run comparisons
more useful for judging the effect of the polling policy.

## JITCLK 1.0

Build the diagnostic firmware with XLAT_PM32_POLL_AB enabled and run
`python3 tools/jitbench/build.py --clk`. Run JITCLK.EXE once from FCOM.
Keep the whole screen including CS and the JITMEM restoration message.
The six groups A1 B1 C1 C2 B2 A2 each have three passes, about 42 seconds
in total plus setup and synchronization. Each group starts with a fresh
cache and the same 128 preset addresses as JITRET. Check the same KiB,
Pre and Nat/ch across groups and zero New, Evict and Inv.

INT 2Fh AX=E305h with DX=434Bh selects the internal return-site checks.

| DI | Group | Budget | IRQ | Clock |
|---:|:---:|:---:|:---:|:---:|
| 0 | A | yes | yes | yes |
| 1 | B | yes | deferred | deferred |
| 2 | C | yes | yes | deferred |

The same two-instruction restriction applies in B and C. Independent
entries always poll all three. A full cold table falls back to the full
inline poll. Compare C with A to measure the effect of deferring the
clock check alone, and C with B for the cost of retaining the IRQ check.

## JITCLK result and production policy

[One FCOM run at CS 1756](jitclk-1.0.csv) had 336 KiB, 65 preset
regions, 512 native instructions per chunk and zero New, Evict and Inv
on all 18 rows. JITMEM was restored.

| Mode | First group, chunks/s | Second group, chunks/s | Mean | Gain over A |
|---|---:|---:|---:|---:|
| A | 13563.3 | 13582.7 | 13573.0 | — |
| B | 14095.0 | 14105.0 | 14100.0 | 3.88% |
| C | 14062.0 | 14036.7 | 14049.3 | 3.51% |

C retained 90.4% of the measured gain of B over A. The B and C ranges
overlap. The production PM32 generator now uses C. At eligible local
returns it still polls the interrupt flag and enforces the instruction
budget before the counter update. The deadline check may move past the
two guest instructions. The diagnostic selectors retain their previous
comparisons. JITMEM restore returns to C.

These rates describe this preset workload. For ordinary compilation use
[JITWARM 1.1](JITWARM.md) from FCOM, recording both arena sizes and the
interpreter row. The measured code in JITWRM11.EXE is unchanged.

## JITWARM 1.1 with C in production

[One FCOM run on the regular build](jitwarm-return-clock-1.1.csv) ended
OK with zero Evict and Inv. Mean of passes 4 and 5, versus the
[deferred branch compilation run](jitwarm-deferred-exit-1.1.csv):

| KiB | Before | C | Change | New, passes 1-5 | CompMS, passes 1-5 |
|---:|---:|---:|---:|---:|---:|
| 336 | 13647.0 | 13774.5 | +0.93% | 112 → 117 | 270 → 300 |
| 1024 | 12741.0 | 12513.0 | −1.79% | 137 → 136 | 305 → 327 |

The PM32-disabled row rose from 3112 to 3188 (+2.44%) although the
interpreter did not change. That spread between builds or runs exceeds
both deltas above, so this run neither confirms nor contradicts the
3.51% JITCLK gain under ordinary compilation. Keep C. The 1024 KiB arena
again stays below 336 KiB on passes 4 and 5.
