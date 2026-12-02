# Streaming execution trace (XLAT_STREAM_TRACE)

A diagnostic build that writes every CPU dispatch decision to the SD card
while the program runs, so that a slow reaction (a click in GEOSCAPE that
takes seconds) can be taken apart afterwards: which code ran, in which
mode, natively or in XRIP, and why it was not compiled.

## Build

    -DXLAT_STREAM_TRACE=ON   (requires XLAT_LOG=ON, XLAT_PM32=ON, NO_PAGING)

Not together with XLAT_WORKLOAD_PROFILE. Execution is slower: every
record goes through a ring in PSRAM and is written to the card.

## Output

`<SD_DATA_DIR>/TRACEnn.BIN`, a new file (00..99) per boot. Written:

* in the DOS EXEC loop of the running program, at most every 250 ms or
  every 64 KiB (the only point where no guest code and no FatFs call is
  in progress), followed by `f_sync`, so the file survives switching off;
* in full at the exit of each DOS program.

Records lost when the ring is full (a long stretch without the EXEC loop)
are counted in DROP records. The time of each SD write is a FLUSH record:
it is a stall of the emulator, not of the guest.

Memory: the ring (256 KiB), the state and the FatFs file object are one
native PSRAM span reserved at the pool reset (`reset_umb`, owner 0xfffd).
Main SRAM: one pointer, in SCRATCH_Y on VGA256 HSTX builds. The hooks
from the SRAM interpreter call out-of-line functions in flash; the build
still has somewhat larger SRAM code (compiler inlining decisions).

## Records

Fixed 32 bytes: type, sub, nest (bit 7: inside a hardware IRQ handler,
bits 0-3: depth of native INT handlers), mode (RM, V86, PM16, PM32),
t (µs, time of the last merged occurrence), count, a..e. Identical keys
within the last 8 records merge (durations summed). See
`src/fdos/xlat/stream_trace.h` for the field use of each type.

| type | what |
|---|---|
| BURST | one `xrip_step_cpu` slice: start, instructions, time, compile time in it |
| XRIP | one interpreter chunk: start/end linear address, CS, instructions, time |
| PM32 | one native PM32 run: entry, exit EIP, exit kind (side exit: kind and address), new validation pass |
| PM32_SKIP | why the slice could not enter PM32 code (mode, IRQ moment, admission: cold, wait after a reject, no compile credit, compile already used in this burst, IF=0, ...) |
| RM16 | one native RM16 region run |
| PM32_COMPILE / RM16_COMPILE | result or reject reason, time, size, evictions and compaction |
| PM32_EVICT / RM16_EVICT | the victims |
| PM32_EVENT | cache clear, MPU write epoch (self-modifying code), segment model change |
| INT / NATIVE / ESC | software INT with registers; native INT handler and BIOS stub time |
| IRQ | a hardware IRQ handler from delivery to the IRET of its frame, summarized (its guest code is not recorded record by record); LOST if that IRET was not seen within 50 ms |
| CR0 | mode switches |
| SVC | device service (VGA refresh, audio, input) |
| INPUT | key and mouse events |
| EXEC | program start and exit with the name |

## Decoder

    python3 tools/stream_trace/st_decode.py TRACE00.BIN summary
    python3 tools/stream_trace/st_decode.py TRACE00.BIN inputs
    python3 tools/stream_trace/st_decode.py TRACE00.BIN dump --from 12.5 --to 14

`inputs` splits the timeline at every key press and mouse button press and
reports for each action: time by category (XRIP per mode, PM32 native,
compilation, IRQ handlers, native DOS/BIOS handlers, device service, the
trace's own SD writes), compilation results, evictions, admission
refusals, the XRIP pages and PM32 entries that took the time, software
INTs and mode switches.
