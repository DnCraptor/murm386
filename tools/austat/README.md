# AUSTAT

Prints the audio timing counters of a murm386 firmware built with
`AUDIO_STATS=ON` (INT 2Fh AX=E309h, `src/audio_stats.h`) and clears them.

    AUSTAT /Z     clear only
    AUSTAT        print, then clear
    AUSTAT /N     print, keep counting

Typical use: `AUSTAT /Z`, start the program, and run `AUSTAT` right after
the fault is heard (or after a clean run, for comparison).

| Counter | Meaning |
|---|---|
| elapsed_ms | time since the counters were cleared |
| irq0_raised / irq0_lost / irq0_acked | PIT pulses to IRQ 0, pulses that found IRQ 0 still requested, guest acknowledgements |
| irq0_lat_max_us, irq0_lat_over_1ms, _4ms, _16ms, _50ms | pulse to INTA |
| pit_catchup_extra, pit0_count | periods delivered late in one PIT update; channel 0 reload count |
| adlib_svc, adlib_tile_max_us | AdLib service calls (core 0 timer), longest 16-sample render |
| adlib_gap_max_us, adlib_gap_over_1ms | longest gap between two services |
| adlib_cmds, adlib_cmds_max | OPL register writes, most drained by one service |
| adlib_under_samples, adlib_under_bursts | mixed samples with no AdLib PCM ready, after the first OPL write |
| mix_calls, mix_gap_max_us, mix_gap_over_100us, _1ms | 44.1-kHz mixer calls and the gaps between them |

Build: `WATCOM=/path/to/ow tools/austat/build.sh`
(writes `apps/compiled/fdos/AUSTAT.COM`).
