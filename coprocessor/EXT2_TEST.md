# EXT2: two-wire discovery and VGA RPC bench

This opt-in test uses **only** EXT8 and EXT18 (J2 pin numbers), plus common
GND. No C2 link or ordinary HOST emulator code is changed. Disconnect NES
pads and tape accessories from these lines before connecting the bench.

| J2 pin | M1P2 (HOST) | M2P2 (SLAVE) | Direction |
| --- | --- | --- | --- |
| 8 | GP17 input | GP27 output | SLAVE -> HOST |
| 18 | GP22 output | GP22 input | HOST -> SLAVE |
| 1 | GND | GND | common reference |

Use separate power supplies, do not link power rails. Connect the common
GND before the signal wires. This is a direct 3.3 V GPIO test; hot-plug
of the signal wires while both boards are powered can be tested, but it
is not a hot-plug electrical protection design. Do not drive an unpowered
board's inputs. A reset while both boards are powered is supported by the
protocol. Other EXT pins are not configured by this test.

Use separate CMake build directories. Set `-DEXT_LINK_TEST=ON` in addition
to the role options:

* HOST: `-DBOARD=M1 -DHOST=ON -DSLAVE=OFF -DCPU_SPEED=504 -DEXT_LINK_TEST=ON`
* SLAVE: `-DBOARD=M2 -DHOST=OFF -DSLAVE=ON -DCPU_SPEED=504 -DEXT_LINK_TEST=ON`

HOST builds `m1p2-EXT2-HOST-TEST-504MHz-v*.uf2` (standalone test,
LED only). It now applies CPU_SPEED, including the same voltage and
QMI flash timing scheme as the 504 MHz SLAVE. Use CPU_SPEED=150 for a
non-overclocked control build; 252 and 378 are also selectable. Both
PIO state machines require eight cycles per bit; the HOST skips rates
above min(clk_sys/8, 63 Mbaud). SLAVE has suffix `-ext2`, keeps HSTX on Core 0, and runs the link
on Core 1. `EXT_LINK_TEST=OFF` retains the autonomous 11-mode demo.

Both outputs idle low, both inputs have pull-downs. Discovery uses the
previous inverted 8N2 SIO serial at 104 us/bit. After rate negotiation,
PIO0 SM0 TX and SM1 RX use independent dividers, eight cycles per bit,
joined FIFOs, inverted 8N2, and a one-bit pull interval between bytes.
RX checks the first stop bit; framing errors and RX FIFO stalls abort the
session. Byte timeouts remain 100 ms. No DMA, additional wires or CPU IRQ
handlers. SIO is restored after draining queued TX (including the shifter).
Both boards must use this new firmware.

Each session begins with a slow four-phase GPIO level handshake, before serial:
HOST raises EXT18; SLAVE sees at least 5 ms high and raises EXT8;
HOST lowers EXT18; SLAVE lowers EXT8. The phase timeouts are 200 ms.
HOST waits 2 ms after the final falling edge before transmitting serial.
This distinguishes wiring/level failures from serial framing failures.
Then:

* HOST sends `96 69` (HELLO); SLAVE answers `C3 3C` (READY).
* At the discovery rate, HOST sends `D2` + HOST->SLAVE rate code (u8) +
  SLAVE->HOST rate code (u8) + CRC16 of these three bytes.
  SLAVE validates codes 2..122 and echoes the exact five bytes. Codes
  2..104 denote the original us/bit periods, 105..122 denote 1, 2, 4, 6,
  8, 12, 16, 18, 20, 24, 28, 32, 36, 42, 48, 56, 60, 63 Mbaud.
  Both enable PIO after the echo; HOST waits 2 ms for
  the slave receiver before sending data.
* HOST sends `A5 5A` + RPC v2 request + CRC16 (little endian) at the
  selected rates. Multiple requests follow in the same session.
* SLAVE validates CRC, dispatches, then sends `A5 5A` + transport status
  (u8) + total RPC reply length (u8) + RPC reply + CRC16. CRC covers
  status, length and RPC reply; request CRC covers the RPC request.
* CRC-16/CCITT-FALSE: initial 0xffff, polynomial 0x1021, no final XOR.
  Transport status: 0 OK, 1 CRC error, 2 dispatch rejected. Even writes
  without RPC response get a transport status in this diagnostic version.

HOST first tries the highest supported candidate in both directions
(63 Mbaud at 504 MHz). A failure before the rate echo completes does not
change the candidate. Once the rate echo is confirmed, a failed trial
advances the persistent search cursor: lower both upper limits by one
step and test HOST->SLAVE with the slowest reverse rate. After three
successful ECHO round trips on that forward probe, descend SLAVE->HOST
from the reduced reverse limit while retaining the proven forward rate.
If the reverse search reaches the slowest rate and still fails, descend
the forward coordinate and repeat. The cursor survives discovery failures;
it is reset to the maximum only by a HOST restart. At the slowest rate
there is no further downgrade. A previously working pair that later fails
is retried at the next lower pair, never at the original maximum.
Candidates: 63, 60, 56, 48, 42, 36, 32, 28, 24, 20, 18, 16, 12, 8, 6,
4, 2, 1 Mbaud, then the previous 2, 3, 4, 5, 6, 8, 10, 12, 16, 24,
32, 48, 64, 104 us/bit rates. A complete candidate must pass all 64
ECHO round trips, VGA/VRAM tests, display labels and CLOSE in one session.
The ECHO benchmark precedes the screen changes. The result is the first
fully passing pair on this descending search, not an electrical limit.
`01h` is the transport-only ECHO test command; `02h` closes the session
with an acknowledged empty payload. Neither changes VGAState. A failed
session is abandoned, with a 500 ms recovery interval before discovery.
The slave also abandons an incomplete session after a byte timeout.
Neither command is part of the VGA service API. Both firmwares must be
updated together; the prior bench does not understand rate selection.

HOST executes GET_INFO, VGA I/O and VBE register writes/readbacks, and
all VRAM write widths plus block readback. The entire 320x200x8 mode is
programmed remotely each round. The background alternates blue/green
after each successful round; a white/red stripe is written and verified
through the aperture. Bank 7 tests the reported SRAM/PSRAM split (missing
PSRAM must read as FF). The maximum 128-byte payload is exercised in
both directions, including a write without an RPC response. HOST draws
five white text labels via ordinary VGA_MEM_WRITE: `H>S ... BD`,
`S>H ... BD` (nominal selected baud), and `RPC ... B/S` (successful request
plus reply RPC payload bytes divided by measured elapsed time of discovery
and the VGA exercise; excludes ECHO, display labels, and session close),
and `ECHO ... B/S` (16384 echoed payload bytes in 64 round trips, excluding
discovery; includes framing, CRC, dispatch and response latency),
and `ERR ...` (number of failed confirmed rate trials since HOST boot;
pre-trial discovery failures are excluded).
The stripe remains for visual regression. No USB CDC or debugger is required. Both LEDs
show repeating groups (120 ms on, 180 ms off, 2 s period):

| LED | Meaning |
| --- | --- |
| Steady on | HOST: complete VGA/VRAM test passed; SLAVE: last transaction accepted |
| 1 flash | No peer level detected (slave: no qualified host request) |
| 2 flashes | Partial GPIO handshake; peer did not release its line |
| 3 flashes | GPIO handshake passed, serial HELLO/READY failed |
| 4 flashes | HOST clock setup, rate negotiation, training, RPC failed or GET_INFO mismatch |
| 5 flashes | HOST: VGA/VBE register readback mismatch |
| 6 flashes | HOST: VRAM readback or bank test mismatch |

HOST emits a 300 ms startup light, then repeats the full test with a
2 s result display between rounds. SLAVE starts with a static text demo
and changes to graphics only through HOST RPC commands. It retains its error stage until
another qualified level handshake; a successful LED expires after 3.5 s
without another successful transaction. No automatic replay of writes.

Test HOST first, SLAVE first, reset either side, then disconnect and
reconnect the two signal wires while both boards remain powered. In all
cases expect discovery and the full test to resume without resetting the other
board. The native tests exercise framing and CRC; real GPIO timing needs
UAT. This bench does not yet test the throughput of real applications.

## Fixed-rate builds

Set `-DRPC_FIXED_BOD=60000000` on **both** EXT_LINK_TEST builds (HOST
and SLAVE) to use 60 Mbaud nominal in both directions. The parameter is
optional; empty or omitted means adaptive mode (clear a cached setting
with `-DRPC_FIXED_BOD=`). Fixed and adaptive peers are not interoperable.
The accepted range is 9615 baud through `CPU_SPEED * 1000000 / 8`, with
a common upper bound of 63 Mbaud. The PIO divider rounds to its nearest
representable 16.8 value. The UF2 filename gets `-rpc<baud>` in fixed mode.

Fixed mode keeps the four-phase GPIO handshake and the 2 ms HOST guard
when entering PIO. It sends HELLO/READY directly at the configured PIO
rate, skipping SIO serial discovery and the rate request/echo entirely.
No adaptive search or rate reduction is compiled into the fixed HOST
path. On failure both sides abandon the session, return to SIO discovery
and retry the same fixed baud. No automatic replay of individual writes.
The test still measures ECHO throughput and exercises VGA/VRAM, but ECHO
is a benchmark only. ERR counts failed sessions after starting the PIO
handshake; the chosen baud never changes. The existing 2 s test display
pause and 500 ms failure recovery interval are unchanged.


## Optional EXT6: asymmetric 1+2 transport

Both updated test firmwares reserve EXT6 (M1 GP16 input, M2 GP26 output).
Keep EXT8 and EXT18 connected exactly as before. EXT6 is optional; connect
pin 6 directly to pin 6, with a common ground. Disconnect NES peripherals.
No probing of arbitrary GPIO or external drivers is supported.

Every session starts in the existing 1+1 mode. Four CRC-protected LANE
commands (0x03, one byte: 0=drive LOW, 1=drive HIGH) exercise the reserved
EXT6 pin. Both test firmwares must own it; no external device may drive it.
SLAVE samples its own pad after 32 us and returns one byte; HOST uses an
input pull-up and samples 32 us after each acknowledged command. A fifth
LANE command (2=release, one-byte reply ignored) returns the pin to Hi-Z.
The screen shows P Hxxxx Sxxxx, the four observed levels on HOST and SLAVE
(expected 0101 on both); P 0 means no completed probe yet. During fallback
it preserves the last completed observations until another probe begins.
A mismatch leaves the transport narrow. If all match, HOST configures its
RX SM for two pins, sends WIDEN (0x04, 4-byte little-endian S->H baud) on EXT18, and SLAVE
switches TX before replying. The response and the full ECHO benchmark
validate the new format at the selected baud before VGA commands run.
The two-bit format is still byte-oriented: four data symbols per byte,
start symbol 10 (EXT8 high), two zero stop symbols, one idle symbol; the
receiver checks both lanes at the first stop centre. Eight PIO cycles per
symbol. Existing byte RPC and CRC framing are unchanged. No extra buffers.

After an optional-lane negotiation or wide-session error, both peers
return to 1+1 on the next base handshake, with EXT6 released. HOST skips
width probing for eight successful narrow rounds, then tries again. Baud
is unchanged by a width failure (including RPC_FIXED_BOD builds). In
adaptive mode the directional baud probes remain narrow. H>S / S>H labels
now display width (1B/2B) and nominal symbol rate. No hot-plug electrical
protection: connect optional wire only with both boards powered or off.

### EXT6 diagnostic baud and last stage

Optional HOST-only `RPC_EXT6_TEST_BOD` (e.g. 8000000) selects a separate
rate for the two-bit return channel. The base link and HOST TX keep
their original baud. Without this setting the wide channel uses the
base S->H baud. Both peers must be updated for the new WIDEN payload.
SLAVE uses the requested baud, subject to its local PIO divider limit.
W on the screen retains the last width attempt through narrow recovery:
0 not tried, 1 probe RPC failed, 2 probe level mismatch, 3 local RX
configuration failed, 4 WIDEN ACK failed, 5 wide ECHO failed, 6 VGA/
display/CLOSE failed, 7 complete wide test passed. The number next to
W is the attempted wide baud. Width failures do not reduce baseline baud.

### Direction reversal (HOST preference test)

HOST test defaults to `RPC_TEST_REVERSE=ON` (suffix `-rev`). Set OFF to
compare the old 1+2 mode. No new wires or SLAVE option. After WIDEN, HOST
requests REVERSE (0x05, empty payload, EXPECT); SLAVE sends the complete
ACK at the old rate/width. The new HOST TX is EXT6/8 (2 bits), and new
SLAVE TX is EXT18 (1 bit). Baud follows the physical group, not its old
logical direction. E.g. fixed 60M and EXT6 diagnostic 32M gives H>S 2B
32000000 BD, S>H 1B 60000000 BD. This is a direction test, not yet an
automatic useful-throughput selection policy.

Both peers drain old TX. HOST drives EXT18 high in the old direction to
request release. SLAVE detaches EXT6 and then EXT8. HOST tests released
EXT8 with a weak pull-up (1 ms timeout, shorter than default discovery
qualification) before enabling its new driver; it drops EXT18
and detaches it. SLAVE observes EXT18 low, arms RX, and leaves EXT18
undriven until receiving both HELLO bytes; READY is the first new TX data.
W8 = REVERSE ACK/local transition failure, W9 = new HELLO/READY failure.
W7 still means the full RPC test passed in the displayed configuration.

On CLOSE, timeout or protocol failure, all three pads are released and
discovery uses the default directions again; HOST waits 500 ms on error
or boot before driving discovery. Idle is high-impedance with weak
pull-downs on the primary pins. HOST drives a 500 us LOW preamble before
its discovery request; SLAVE must observe LOW before accepting HIGH,
and actively drives LOW for 500 us before the ACK. Width failure retains the existing
narrow recovery policy. The release probe depends on normal pad logic
levels; it is not hardware contention protection against an arbitrary
fault, miswire, or a stalled peer. Do not attach other active peripherals.

### Reversal diagnostics and build IDs

REVERSE now exchanges active SIO levels in the old directions, releases
old outputs, then exchanges levels in the new directions before arming
PIO. This avoids receiving UART starts from floating pins. The guard
interval orders release on responsive peers; it cannot protect against
arbitrary hardware faults. Both peers need this version.

The screen starts with `Hxxxxxxxx Sxxxxxxxx`: the actual HOST build ID
and the SLAVE ID read using transport command 0x06 (00000000 if an
older peer reports NO_FUNCTION). The eight hex digits
are a truncated SHA-256 of coprocessor source contents and build settings,
not a Git commit ID. The same ID is appended to the UF2 name and printed
by CMake. `R0` = REVERSE RPC ACK failed/not attempted; `R1` = entry/drain;
`R2` = old-direction ACK high; `R3` = old-direction ACK low/release;
`R4` = new-direction ACK high; `R5` = new-direction ACK low; `R6` = PIO setup;
`R7` = local switch complete, HELLO/READY pending/failed; `R8` = HELLO/READY
passed. The last result survives fallback to 1+1.

## Masked EXT2/4/6 expansion (stage 10.9)

The base EXT18 / EXT8 link is unchanged. Add optional straight-through
wires with power off; leave NES controllers disconnected. Connect a
common ground close to the signals. No PCB modification is required.

| J2 | M1 GPIO | M2 GPIO | Optional mask bit |
|---:|---:|---:|---:|
| 2 | 14 | 20 | 1 |
| 4 | 15 | 21 | 2 |
| 6 | 16 | 26 | 4 |
| 8 | 17 | 27 | mandatory |
| 18 | 22 | 22 | opposite direction |

The HOST probes each optional line individually, with the others Hi-Z,
using LOW/HIGH/LOW/HIGH and readback on both sides. A pad that follows a
different driven pad excludes both candidates. The test is not electrical
fault protection. TEST_LANE now carries two bytes (drive mask, high mask),
and returns the SLAVE's pad mask. TEST_WIDEN carries baud (LE32) and one
optional-mask byte. Rebuild both peers; these commands are not compatible
with the single-EXT6 negotiation.

Select the largest eligible submask; ties prefer EXT6, then EXT4. Failed
submasks are excluded until all candidates fail and eight successful
narrow rounds pass, or the detected topology changes. The base fixed rate
is unchanged. REVERSE moves the entire selected group together, and idle
releases all optional pins. Keep RPC_EXT6_TEST_BOD as the common diagnostic
rate for the wide group (including EXT2/4). RPC_TEST_REVERSE is unchanged.

PIO uses an eight-pin window ending at EXT8. Only the negotiated GPIOs
get the PIO mux and output-enable. Physical symbols are packed in FLASH
lookup tables; no extra transport buffer. Each byte has 4, 3, or 2 data
symbols for widths 2, 3, or 4, plus one start, two stops and one idle.
The primary EXT8 start/stop reference is checked in PIO; the optional
lanes' payload is covered by CRC16. The unused bit of a three-lane byte
is checked for zero after unpacking. No continuous-clock line is added.

OSD `P H7 S7 A7`: host and slave readback PASS masks, and active optional
mask respectively. H/S are raw probe outcomes; a coupled or previously
failed combination may be excluded from A. `A0` means one-bit transport.
Widths shown in H>S and S>H include the mandatory EXT8 lane.

Native codec test (both pin maps):

```sh
cc -std=c11 -O2 -DBOARD_M1 -Icoprocessor coprocessor/tests/test_ext_lane_codec.c -o /tmp/test_lane_m1 && /tmp/test_lane_m1
cc -std=c11 -O2 -DBOARD_M2 -Icoprocessor coprocessor/tests/test_ext_lane_codec.c -o /tmp/test_lane_m2 && /tmp/test_lane_m2
```

### Contiguous pair recovery and probe trace

Mask 4 uses the original UAT-proven two-bit PIO programs and byte FIFO
format. Other masks use the eight-pin window codec. The wide program pair
is replaced only while both SMs run the baseline UART; no extra SM or
resident instruction memory is required.

OSD `D H555 S555 C0 B00` shows the three individual four-sample patterns
(EXT2, EXT4, EXT6 in that order, hex digits; 5 = 0101), and the mask of
suspected coupled pins. B is the bitmap of temporarily blocked masks
(bit n corresponds to mask n). `H005 S555 C0` is expected with only EXT6
connected. When detected masks are all blocked, preserve the last W
failure instead of overwriting it with W2.

### Mask failure and build settings

`F6 W5 R0 32000000` retains the last failed active mask, stage,
reverse detail, and baud even after a narrower mask succeeds. W5/R0
means ECHO failed before reversal; W5/R8 means after reversal. The
three-pattern pre-reverse ECHO is used for generic masks only.
`H504 F60000000 R1` reports HOST CPU MHz, fixed baud (0 = adaptive),
and reverse preference. `T32000000 A1` reports the configured wide
baud (0 = inherit) and SLAVE option bits (1 = PSRAM probe enabled,
2 = force VGA, 4 = force HDMI). `S504 F60000000 P66` reports SLAVE
CPU MHz, fixed baud and PSRAM MHz. Both images must be updated for
the extended BUILD reply. Older 4-byte BUILD replies remain readable
by the new HOST; a zero/unknown configuration is shown as S F0 P0.
The generic TX uses explicit SET for the primary start bit, without
overlapping side-set and OUT mappings. Mask 4 keeps the proven pair.

### Wide receive headroom and failure retention

CRC16/CCITT-FALSE is unchanged on the wire. Both receivers drain complete
frames into the existing buffers before calculating CRC; masked-symbol
unpacking no longer performs per-symbol FLASH table reads. No new frame buffer.
The specialized EXT6/8 PIO programs and all GPIO assignments are unchanged.
Failed masks remain excluded until the detected topology changes or HOST is
reset; no automatic retry of the same known failing group after eight rounds.
Probes still run on subsequent ordinary sessions. After a failed probe RPC
the existing eight-round cooldown applies.

The F line retains the widest failed mask until topology changes, with Eab
where a is HOST wire stage (0 none, 1 send, 2 sync, 3 status/length, 4 body/CRC
receive, 5 CRC mismatch, 6 peer reject, 7 reply header) and b is HOST receive
error (0 none, 1 timeout, 2 framing, 3 RXSTALL, 4 padding). An error on the
SLAVE may appear as a HOST timeout; these codes are local, not remote.
