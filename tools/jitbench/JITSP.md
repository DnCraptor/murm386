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
