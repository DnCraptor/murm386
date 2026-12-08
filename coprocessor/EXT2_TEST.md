# EXT PIO-only discovery and persistent RPC bench

Both firmware images use the same fixed physical direction from reset:

| J2 EXT | HOST M1P2 | SLAVE M2P2 | Direction / full mask bit |
| --- | --- | --- | --- |
| 2 | GP14 | GP20 | HOST -> SLAVE, 1 |
| 4 | GP15 | GP21 | HOST -> SLAVE, 2 |
| 6 | GP16 | GP26 | HOST -> SLAVE, 4 |
| 8 | GP17 | GP27 | HOST -> SLAVE, 8 |
| 18 | GP22 | GP22 | SLAVE -> HOST, 1 |
| 22 | GP26 | GP10 | SLAVE -> HOST, 2 |
| 24 | GP27 | GP11 | SLAVE -> HOST, 4 |
| 26 | GP28 | GP9 | SLAVE -> HOST, 8 |
| 1 (and other GND pins) | GND | GND | common reference |

Connect directly by EXT number with power off. Disconnect NES and tape
accessories and external audio accessories. The test images do not start
audio drivers. The boards have separate supplies; do not join power rails.
No changes to the boards or their protection components are required.
EXT8 is the forward START reference during discovery; EXT18 is the
mandatory return START reference. EXT2/4/6 and EXT22/24/26 are optional.
A validated forward data mask may omit EXT8 after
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
names include `-pio604832-r21` (HOST adds `-cputx` or `-dmatx`). Both firmware images must be updated;
the bench checks matching revision numbers. The RPC ABI is unchanged.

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
   is C3 3C, three valid masks, selected rate index (0=60,1=48,2=32),
   CRC16 little-endian. SLAVE broadcasts three spaced copies on all four
   return lanes at the selected baud. HOST listens with the same single
   SM using EXT18 as START reference and GP22..29 as the sampling window.
   A return lane qualifies after two identical CRC-valid replies agreeing
   with EXT18. HOST confirms the return mask with B7, mask, CRC16, sent
   on the selected forward bus. SLAVE then configures the selected return
   TX mask. HELLO/READY confirms the combined configuration. There is no
   reverse-channel rate sweep: the common baud is selected from forward
   goodput, exactly as in r6.
4. Both sides use two SMs for normal RPC, with the same selected baud.
   Each transmitter drives only its selected pins; rejected ones are Hi-Z. HOST uses
   nibble-packed words on GP14..17; SLAVE samples GP20..27 and ignores unused
   bits. The highest validated forward EXT pin supplies START timing.
   SLAVE drives GP9/10/11/22, using a 16-bit OUT window GP9..24; only the
   selected return pads are outputs. The return RX samples GP22..29 on M1.
   EXT18 is mandatory and provides START for the return direction.
   Width 1 uses the existing UART transmitter. Widths 2..4 preload both
   data words before START, with no pull in the middle of the byte.
   Full width retains the r7 TX program and 50-cycle byte cadence,
   with the r8 optimized pack/unpack bit permutations. No additional SRAM.
   HELLO/READY and ECHO confirm the actual selected transport.
5. The first full ECHO/VGA round must succeed. If no valid reply arrives,
   HOST retries the same offered rates and lane mask after 8000 us of idle.
   A missing response is not proof of a bad rate or lane. If a CRC-valid
   selection is received but widened return data fails qualification, HOST
   retries the existing offer with EXT18 only before excluding a rate. A
   failed narrow-return qualification excludes that rate. Recovery uses the same 8000 us idle boundary. When all three fail initial qualification,
   the next sweep tries the previously proven EXT6/8 pair, then EXT8 only;
   after that it returns to all four. This is a bounded fallback, not a
   combinatorial mask search. A successful session retains the selected mode for the first reconnect. If the chosen rate cannot
   carry the return discovery reply at all, the host cannot distinguish
   this from an absent peer; it retries without narrowing.

Only PIO0 is used. HOST discovery runs one SM (the second is reserved but
inactive), SLAVE discovery runs three SMs and releases SM2 on completion.
PIO1/2 and PIO0 SM3 are untouched. HOST programs occupy 28 of 32
instruction words; SLAVE uses 21 RX words and dynamically installs one TX
program (3, 6 or 11 words). The maximum is 32/32 instructions. Both
operational receivers use one claimed DMA channel each. SLAVE uses its
existing DMA channel, paced by the PIO RX DREQ, writing to a linear 136-word (544-byte)
frame buffer in SCRATCH_X. Discovery still uses the three CPU-drained
listeners. DMA does not use interrupts, does not share HSTX DMA channels,
and is stopped before resetting the receive SM. The buffer holds the
maximum complete wire request (2 sync + 4 header + 128 payload + 2 CRC),
so the CPU need not keep up with reception. It never wraps. Before the
first byte of each response, after the request has been consumed, DMA
is re-armed for the next request. A HELLO response also re-arms it.
The return-mask selection and HELLO fit in the first receive capture;
READY re-arms it. HOST uses a 138-word (552-byte) DMA buffer in ordinary
RAM (maximum wire response includes status and length). HOST re-arms RX
before sending the first byte of the next request. Discovery still uses
CPU-drained PIO FIFOs. The SLAVE buffer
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

Screen fields: H/S transport revision and discovery SM counts, H>S width and baud, S>H width and baud, RPC payload
bytes/s (VGA exercise only, excludes discovery), ECHO payload bytes/s,
ERR failures after a valid discovery selection, `M60F 48F 32F AF BF` (three forward masks, active forward A and return B masks in hex),
`W... R...` (VRAM write/read payload bytes/s: 64 x 125 bytes per direction, off-screen bank 0, includes RPC and validation),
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
lanes in both directions (EXT8 additionally driven during discovery). If a CRC-valid
selection fails qualification with more than one return lane, retry with
EXT18 only. If that qualification fails, the full-width search resumes
without the rejected rate. If discovery is unanswered for 200 ms, restore the full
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

Return codec and RX cursor tests can be run separately:
```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_return_codec.c coprocessor/ext_wire.c \
  -o /tmp/ext-return && /tmp/ext-return
```

```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_rx_frame.c -o /tmp/ext-rx-frame && /tmp/ext-rx-frame
cc -std=c11 -O2 -Wall -Wextra -Werror -DBOARD_M1 -Icoprocessor \
  coprocessor/tests/test_ext_rx_frame.c -o /tmp/ext-rx-host && /tmp/ext-rx-host
```

These tests validate protocol and packing; actual electrical timing and PIO
execution require hardware UAT.

The return PIO instruction/timing model (not an assembler or hardware test):

```
python3 coprocessor/tests/test_ext_return_pio.py
```

## r11 optional HOST DMA TX

The r10 UAT showed lower throughput than r9. CPU FIFO TX is therefore
the default (`RPC_HOST_DMA_TX=OFF`, screen T0). Set `RPC_HOST_DMA_TX=ON`
(screen T1) to compare the experimental DMA path using the same SLAVE
firmware. The OFF build allocates neither the TX DMA channel nor its
544-byte buffer. RX DMA remains enabled in both builds.

## r10 HOST DMA TX (experimental path in r11)

All operational HOST RPC requests are encoded in a 136-word (544-byte)
HOST-only buffer and transmitted by a second DMA channel paced by PIO TX
DREQ. RX is re-armed before TX starts; the HOST may begin consuming RX
only after DMA has handed the full request to PIO. Discovery, HELLO, PIO
programs, physical frame format, SLAVE TX and SLAVE memory are unchanged.
On TX DMA error/timeout the channel is cleaned up and the session fails;
no partial write is replayed. E16 is a request-send DMA failure.

Native TX packing test:

```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_tx_frame.c coprocessor/ext_wire.c \
  -o /tmp/ext-tx-frame && /tmp/ext-tx-frame
```

## r12 full-mask physical frames

Each direction independently uses 16-bit physical frames if its mask is
F (four lanes); all smaller masks retain the r11 byte format. Discovery
broadcasts and rate/mask selection are unchanged. The selected forward
mask applies to the four-byte return selection, then HELLO/READY and RPC
use the selected frame sizes. Both peers must run r12.

The existing PIO programs use four data symbols instead of two on full
masks. No new SM, instruction, DMA channel or DMA buffer is needed.
Each wide RX DMA word carries two logical bytes. An odd-length RPC
envelope has a zero pad after the CRC, checked before dispatch or
accepting the reply. The pad is not part of the RPC ABI or CRC.
CPU TX and optional HOST DMA TX implement the same encoding.
The finite RX buffers retain their original sizes for narrow fallback.

Native frame and padding test:
```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_frame16.c coprocessor/ext_wire.c -o /tmp/ext-frame16 && /tmp/ext-frame16
```

## r13 forward RX phase trial

r12 UAT qualified 4+4 at 48 MBd after two failed 60 MBd trials;
SLAVE reported wire stage 6 (CRC mismatch). r13 advances the SLAVE
operational full-mask 60 MBd RX sampling point by one PIO tick (MOV
X,Y delay 10 -> 9). The stop check moves with it. This trades early-edge
margin for late-edge margin; it is a timing trial, not a proven fix.
The original delay is restored for all other rates/masks. HOST RX/TX,
SLAVE TX, discovery listeners, wire framing, DMA and memory allocations
are unchanged. No PIO instructions are added. Update both images to
match revision 13 and retain T0 for the first UAT.

Digital timing model (not a hardware or signal-integrity test):
```
python3 coprocessor/tests/test_ext_rx_phase.py
```

## r14 CRC error diagnosis

Keep r13 timing unchanged. On a complete request with a bad CRC, the
SLAVE returns BAD_CRC with the actual received request as its body,
protected by the ordinary reply CRC. It never dispatches the request.
No extra SLAVE buffer is needed and the maximum reply size is unchanged.
The HOST retains the first CRC-validated report at 60 MBd, forward mask F,
across fallback and reconnect. The bottom line Dxx Axx Bxx Cnnn shows
first differing byte index (including the four RPC header bytes),
expected and actual byte (hex), and number of differing bytes (decimal).
DFF A00 B00 C000 means the request bytes matched; the CRC still did not.
DFE shows a length mismatch (A/B are expected/observed length in hex).
D00 A00 B00 C000 means no validated report. HOST reset clears the latch.
The normal success path and physical framing are unchanged. Rebuild both
images. The wire error envelope has changed, not the successful RPC ABI.

## r15 forward pad slew trial

At 60 MBd with forward mask F and 16-bit frames, set the four HOST
forward GPIOs to FAST slew. All other modes (including discovery)
explicitly restore SLOW. Drive strength, r13 RX timing, PIO programs,
DMA and RPC framing are unchanged. This is a signal-integrity trial,
not proof of the cause of the observed errors. Rebuild both images.
The bottom diagnostic line appends Xxx: OR of the bitwise XOR of
all differing bytes in the first validated full-forward 60 MBd report.
Fold its two nibbles to identify implicated logical lanes (EXT2,4,6,8).
X00 is also used when lengths differ or no validated report exists.

## r16 restore pad configuration

r15 UAT reported no connection after simultaneous or independent reset.
Remove the r15 slew-rate writes entirely, restoring r14 pad handling.
Keep the r13 RX timing and the r15 CRC XOR diagnostics. Add the missing
X glyph to the HOST font. No changes to PIO, DMA or the wire protocol.
Rebuild both images with CPU TX (T0).

## r17 forward 32-bit physical frames

Only the forward full mask F changes from 16 to 32 bits per physical
frame (8 data symbols). Return F remains 16 bits; all smaller masks
remain 8 bits. The discovery waveforms and rate selection are unchanged.
SELECT already has four bytes; HELLO is padded to a forward frame and
checked before READY. RPC envelopes are padded with 0..3 zero bytes
forward, and the existing 0..1 byte padding on full return. Padding is
outside CRC and RPC ABI. Rebuild both peers to revision 17.

SLAVE uses the existing group RX program, with autopush at 32 bits.
Two sample words plus a zero word from the explicit post-STOP PUSH
form one complete frame. No bytes are consumed before all three DMA
words are committed. Bad STOP, stalled RX, invalid marker or nonzero
padding reject the frame/session. The largest forward request needs
102 DMA words, within the existing 136-word capture. TX FIFO uses one
word per four bytes. Both CPU and optional HOST DMA TX use this format.
PIO instruction counts, SMs, DMA channels, GPIO pad configuration and
VRAM allocations are unchanged. Forward staging adds one small state
object per peer. Use T0 for first UAT.

Native forward framing and wire-alignment model:
```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_frame32.c coprocessor/ext_wire.c -o /tmp/ext-frame32 && /tmp/ext-frame32
```

## r18 restore 16-bit full-mask frames; parallel RX decode

r17 UAT measured lower throughput in all four benchmarks and a CRC
failure at 48 MBd. Restore the r16 physical framing in both directions;
remove the experimental forward32 staging, DMA commit word and tests.
The full-mask decoder now extracts all four GPIO nibbles in parallel
using repeated byte masks, then folds them into one 16-bit value.
No changes to GPIO pads, RX phase, discovery, RPC ABI or CRC diagnostics.
Rebuild both peers with CPU TX (T0). The r17 section above is historical.

## r19 pair-wise wire transport

The physical framing is identical to r18. Optional little-endian pair
callbacks transfer aligned full-mask frames directly to/from the FIFO/DMA
without per-byte staging. Narrow masks and unaligned CRC tails use the
existing byte transport. CRC order, padding, discovery and fault reporting
are unchanged. HOST DMA TX remains optional (default OFF).

The wire IO descriptor grows by two pointers; there are no new RAM
buffers or DMA channels. Rebuild both peers. Run the native pair test:

```
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/tests/test_ext_frame16.c coprocessor/ext_wire.c \
  -o /tmp/ext-frame16 && /tmp/ext-frame16
```

## r20 block wire transport

Optional block callbacks handle the even prefix of RPC bodies (at least
four bytes), streaming CRC during TX and decoding directly into the
existing wire buffers on RX. The full-mask TX block checks/re-arms RX
once; RX retains per-word DMA and PIO error checks. Narrow masks and
unaligned state use the existing pair path; odd tails, CRC and padding
are unchanged. The IO descriptor grows by two pointers, no new buffers.
Rebuild both peers with CPU TX (T0). The native frame test covers byte,
pair and block callbacks for all payload lengths and link widths.

## r21 chain4 read span

RPC memory reads copy directly from a contiguous chain4 A000 bank,
without changing latch or consulting the plane-write mask. The original
address translation is retained. Aperture/physical wrap, split or absent
backing, other VGA modes and CODE_PROFILE builds use the byte reader.
No wire format, buffer size, GPIO, PIO or DMA changes.
