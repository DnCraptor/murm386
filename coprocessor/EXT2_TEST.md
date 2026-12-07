# EXT2: two-wire discovery and minimal RPC bench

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

* HOST: `-DBOARD=M1 -DHOST=ON -DSLAVE=OFF -DEXT_LINK_TEST=ON`
* SLAVE: `-DBOARD=M2 -DHOST=OFF -DSLAVE=ON -DCPU_SPEED=504 -DEXT_LINK_TEST=ON`

HOST builds `m1p2-EXT2-HOST-TEST-v*.uf2` (standalone test, LED only, SDK
clock). SLAVE has suffix `-ext2`, keeps HSTX on Core 0, and runs the link
on Core 1. `EXT_LINK_TEST=OFF` retains the autonomous 11-mode demo.

Both outputs idle low, both inputs have pull-downs. Software serial,
inverted 8N2, LSB first, 104 us/bit (approximately 9600 baud), at least
three extra idle bit periods before each start. A receive waits up to
100 ms for a start bit and checks the start and first stop-bit centres.
No PIO, DMA, dedicated clock or additional handshake GPIO. Interrupts
are locally disabled only while transmitting or sampling a byte. This is
intentionally slow, not the eventual high-bandwidth EXT transport.

Each round begins with a slow four-phase GPIO level handshake, before serial:
HOST raises EXT18; SLAVE sees at least 5 ms high and raises EXT8;
HOST lowers EXT18; SLAVE lowers EXT8. The phase timeouts are 200 ms.
HOST waits 2 ms after the final falling edge before transmitting serial.
This distinguishes wiring/level failures from serial framing failures.
Then:

* HOST sends `96 69` (HELLO); SLAVE answers `C3 3C` (READY).
* HOST sends `A5 5A` + RPC v2 request + CRC16 (little endian).
* SLAVE validates CRC, dispatches, then sends `A5 5A` + transport status
  (u8) + total RPC reply length (u8) + RPC reply + CRC16. CRC covers
  status, length and RPC reply; request CRC covers the RPC request.
* CRC-16/CCITT-FALSE: initial 0xffff, polynomial 0x1021, no final XOR.
  Transport status: 0 OK, 1 CRC error, 2 dispatch rejected. Even writes
  without RPC response get a transport status in this diagnostic version.

HOST sends GET_INFO only. No USB CDC or debugger is required. Both LEDs
show repeating groups (120 ms on, 180 ms off, 2 s period):

| LED | Meaning |
| --- | --- |
| Steady on | Complete GET_INFO transaction accepted |
| 1 flash | No peer level detected (slave: no qualified host request) |
| 2 flashes | Partial GPIO handshake; peer did not release its line |
| 3 flashes | GPIO handshake passed, serial HELLO/READY failed |
| 4 flashes | Serial HELLO/READY passed, RPC failed |

HOST emits a 300 ms startup light, then repeats every 2 s plus transaction
time. SLAVE shows a static text demo and retains its error stage until
another qualified level handshake; a successful LED expires after 3.5 s
without another successful transaction. No automatic replay of writes.

Test HOST first, SLAVE first, reset either side, then disconnect and
reconnect the two signal wires while both boards remain powered. In all
cases expect discovery and GET_INFO to resume without resetting the other
board. The native tests exercise framing and CRC; real GPIO timing needs
UAT. This bench does not yet test the throughput of real applications.
