# EXT PIO-only discovery and persistent RPC bench

Both firmware images use the same fixed physical direction from reset:

| J2 EXT | HOST M1P2 | SLAVE M2P2 | Direction / full mask bit |
| --- | --- | --- | --- |
| 2 | GP14 | GP20 | HOST -> SLAVE, 1 |
| 4 | GP15 | GP21 | HOST -> SLAVE, 2 |
| 6 | GP16 | GP26 | HOST -> SLAVE, 4 |
| 8 | GP17 | GP27 | HOST -> SLAVE, 8 |
| 18 | GP22 | GP22 | SLAVE -> HOST, one bit |
| 1 (and other GND pins) | GND | GND | common reference |

Connect directly by EXT number with power off. Disconnect NES and tape
accessories. The boards have separate supplies; do not join power rails.
No changes to the boards or their protection components are required.
EXT8 is the START reference during discovery, and EXT18 is the return
channel. EXT2/4/6 are optional. A validated data mask may omit EXT8 after
discovery, but a missing EXT8 cannot initiate discovery.
Only preconfigured EXT pins are probed. A common training waveform does not
identify shorts between lanes or other external drivers; correct wiring is
required before enabling independently driven parallel data.

## Build (both boards, 504 MHz)

```
-DBOARD=M1 -DHOST=ON -DSLAVE=OFF -DEXT_LINK_TEST=ON -DCPU_SPEED=504
-DBOARD=M2 -DHOST=OFF -DSLAVE=ON -DEXT_LINK_TEST=ON -DCPU_SPEED=504
```

Remove local `RPC_FIXED_BOD`, `RPC_EXT6_TEST_BOD` and `RPC_TEST_REVERSE`
settings: the old configuration and SIO transport no longer exist. Output
names include `-pio604832-r6`. Both firmware images must be updated;
this discovery protocol is incompatible with older test images.

## Discovery

1. HOST uses one active SM on PIO0 to broadcast the same rate-specific
   eight-byte UART pattern simultaneously on EXT2/4/6/8. It sends three
   repetitions at 60, then 48, then 32 MBd. A 12 us gap plus TX drain time
   between bytes lets the three SLAVE listeners empty their FIFOs.
2. SLAVE uses three RX SMs on PIO0, one per baud. On entering discovery
   it discards input until a 6000 us quiet interval, then resets the RX
   decoders. This prevents accepting the tail of an in-progress sweep. Each samples the entire
   GP20..27 window, using EXT8 for START timing. Two automatically pushed
   words contain eight parallel data samples; a third word contains the
   sampled stop symbol. Software extracts and validates each of the four
   lanes independently. A lane passes after two complete matching patterns.
   Stale offers expire 6000 us after the last complete probe.
3. After the offers HOST sends a distinct eight-byte poll pattern at each
   offered baud (descending order), switching its single active SM to RX
   for up to 800 us after each poll. SLAVE chooses the nonempty mask
   maximizing `baud/(ceil(8/width)+4)`; ties favor higher baud. It answers
   only a valid poll at that selected baud, after an 80 us guard. The reply
   on EXT18 is C3 3C, three valid masks, selected rate index (0=60,1=48,2=32),
   CRC16 little-endian. HOST checks response CRC, rate, score and mask.
4. Both sides use two SMs for normal RPC, with the same selected baud.
   HOST drives only the selected pins; rejected ones are Hi-Z. HOST uses
   nibble-packed words on GP14..17; SLAVE samples GP20..27 and ignores unused
   bits. The highest validated EXT pin supplies START timing. HELLO/READY
   and ECHO confirm the actual selected transport.
5. The first full ECHO/VGA round must succeed. If no valid reply arrives,
   HOST retries the same offered rates and lane mask after 8000 us of idle.
   A missing response is not proof of a bad rate or lane. If a CRC-valid
   selection is received but the selected data mode fails, HOST excludes
   that rate. Recovery uses the same 8000 us idle boundary. When all three fail initial qualification,
   the next sweep tries the previously proven EXT6/8 pair, then EXT8 only;
   after that it returns to all four. This is a bounded fallback, not a
   combinatorial mask search. A successful session retains the selected mode for the first reconnect. If the chosen rate cannot
   carry the return discovery reply at all, the host cannot distinguish
   this from an absent peer; it retries without narrowing.

Only PIO0 is used. HOST discovery runs one SM (the second is reserved but
inactive), SLAVE discovery runs three SMs and releases SM2 on completion.
PIO1/2 and PIO0 SM3 are untouched. The SLAVE programs occupy 27 of 32
instruction words. SLAVE operational RX uses one additional claimed DMA
channel, paced by the PIO RX DREQ, writing to a linear 136-word (544-byte)
frame buffer in SCRATCH_X. Discovery still uses the three CPU-drained
listeners. DMA does not use interrupts, does not share HSTX DMA channels,
and is stopped before resetting the receive SM. The buffer holds the
maximum complete wire request (2 sync + 4 header + 128 payload + 2 CRC),
so the CPU need not keep up with reception. It never wraps. Before the
first byte of each response, after the request has been consumed, DMA
is re-armed for the next request. A HELLO response also re-arms it.
A discovery reply consumes no RX words and does not re-arm it. The buffer
is independent of the decoded request/reply storage. No stack or VRAM
reservation changes; linker checks still protect the renderer overlay
and Core 1 stack. Actual fit must be verified by the SDK linker.

## Continuous session and screen

HOST repeatedly measures ECHO, exercises the existing VGA RPC and displays
results. Short ECHO keepalives every 20 ms keep the existing 100 ms receive
window alive. No intentional CLOSE between rounds; only a real transport
failure restarts discovery. GPIO directions never reverse. On disconnect
HOST releases its outputs; SLAVE keeps EXT18 idle LOW. Restarting either
board does not require manual changes to the other board.

Screen fields: H/S transport revision and discovery SM counts, H>S width and baud, S>H baud, RPC payload
bytes/s (VGA exercise only, excludes discovery), ECHO payload bytes/s,
ERR failures after a valid discovery selection, `M60 F 48 F 32 F AF` (three masks and active mask in hex),
`HS` latest successful discovery + HELLO time in microseconds, `C` qualified
session count, `F` last qualified-selection failure stage, `E` wire/RX detail, `M`
failed mask and nominal MBd, `O` offered rate bitmask (1=60,2=48,4=32),
`P` physical probe mask, `D` missing discovery replies, CPU/PSRAM settings.
F2=short ECHO, F3=build configuration, F4=full ECHO, F5=keepalive,
F6=HELLO, F7=VGA exercise, F8=screen labels. `D` does not overwrite the
last qualification failure. `C ... Rn Exy` retains the last qualified
session's failure separately. The bottom `Sxy Mm baud` line shows the
first SLAVE fault reported after recovery (zero means no saved fault).
SLAVE wire stages x: 1=sync, 2=header, 3=length, 4=body, 5=CRC read,
6=CRC mismatch, 7=reject, 8=TX, 9=HELLO. RX y: 0=none, 1=timeout,
2=framing, 3=FIFO stall, 4=padding, 5=excess data beyond expected request / exhausted capture,
6=DMA transfer stopped/error. A timeout can be a consequence of
HOST stopping, not necessarily the initiating fault.

A qualified mode gets a reconnect attempt at the same baud and selected
lanes (EXT8 additionally driven during discovery). If a CRC-valid
selection fails qualification, the full-width search resumes without
that rate. If discovery is unanswered for 200 ms, restore the full
60/48/32 offer. A completed probe mask is retained across stalls on
its listener within the same sweep; only partial frames/votes are reset.
HS excludes the quiet recovery interval and previous attempts. The ECHO benchmark counts both request and reply payloads.

## Native tests (repository root)

```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_lane_codec.c -o /tmp/ext-codec && /tmp/ext-codec
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_discovery.c coprocessor/ext_wire.c \
  -o /tmp/ext-discovery && /tmp/ext-discovery
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_wire.c coprocessor/ext_wire.c coprocessor/ext_rpc.c \
  -o /tmp/ext-wire && /tmp/ext-wire
```

The RX cursor tests can be run separately:
```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_rx_frame.c -o /tmp/ext-rx-frame && /tmp/ext-rx-frame
```

These tests validate protocol and packing; actual electrical timing and PIO
execution require hardware UAT.
