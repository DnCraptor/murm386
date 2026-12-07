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
