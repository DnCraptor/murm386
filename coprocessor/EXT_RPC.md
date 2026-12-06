# EXT logical RPC v1

The API is independent of GPIO, SIO, PIO, clocks, DMA and link framing.
`ext_rpc.h` is the common wire ABI; `svga_rpc.h` defines the VGA service IDs.
The existing C2 link is not modified. No C struct is sent on the wire.

One request or response consists of the following bytes (little endian):

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 2 | Function ID |
| 2 | 2 | Payload length, 0..128 (header excluded) |
| 4 | 2 | Transaction ID, echoed unchanged in response |
| 6 | 1 | Flags: request 0 or EXPECT=1; response RESPONSE=2 |
| 7 | 1 | Status: 0 in request; result code in response |
| 8 | length | Payload |

Maximum complete message: 136 bytes. For this version, the transport must
supply exact message boundaries and length. Buffers must not overlap.
CRC, link resynchronization, flow control, timeouts and handshake are transport
responsibilities. Transaction IDs correlate replies; they do not imply replay
protection. Do not blindly retry writes or reads with side effects after a
lost response. Commands execute serially in receive order.

Read commands require EXPECT. A write with EXPECT returns a completion
acknowledgement (zero payload); a write without EXPECT generates no reply.
Any valid request with EXPECT gets an error reply with zero payload on
unknown function, wrong argument length or invalid arguments. Bad envelopes
or insufficient response capacity are local errors, not wire responses.
The caller must reserve the function's maximum reply length before dispatch,
including the header. This prevents execution of a side-effectful read
without space for its reply. With a 136-byte reply buffer all functions fit.

| Status | Value |
| --- | --- |
| OK | 0 |
| BAD_FRAME | 1 |
| NO_FUNCTION | 2 |
| BAD_LENGTH | 3 |
| BAD_ARGUMENT | 4 |
| REPLY_REQUIRED | 5 |
| NO_SPACE | 6 |

## Initial functions

`u8`, `u16`, `u32` denote unsigned integers of the given width. The VGA
aperture address is relative to A0000h, range 0..1FFFFh, not a backing VRAM
address. Block reads/writes perform successive byte accesses. Writes of
width 16/32 use the corresponding existing VGAState operation. Operations
are ordered and preserve the VGA latch, odd/even and bank semantics of that
implementation. Only the existing chain4 contiguous-span helper may bypass
individual byte writes. An invalid range is rejected before any access.

| ID | Function | Request payload | Successful response payload |
| --- | --- | --- | --- |
| 0000h | GET_INFO | none | ABI version u16, max payload u16, logical VRAM bytes u32, SRAM VRAM bytes u32, capability mask u32 |
| 0100h | VGA_IO_READ8 | port u16 | value u8 |
| 0101h | VGA_IO_WRITE8 | port u16, value u8 | none |
| 0102h | VBE_READ16 | port u16 (1CEh/1CFh) | value u16 |
| 0103h | VBE_WRITE16 | port u16, value u16 | none |
| 0104h | VGA_MEM_READ | aperture offset u32, count u16 (1..128) | count bytes |
| 0105h | VGA_MEM_WRITE | aperture offset u32, 1..124 bytes | none |
| 0106h | VGA_MEM_WRITE16 | aperture offset u32, value u16 | none |
| 0107h | VGA_MEM_WRITE32 | aperture offset u32, value u32 | none |

GET_INFO capability bits: bit 0 SVGA service, bit 1 backed PSRAM tail.
The logical VRAM size is 512 KiB even when bit 1 is clear. VGA I/O ports
are restricted to 3B0h..3DFh. Unmapped accesses within the aperture are
handled by VGAState, not interpreted as host memory addresses.

Example: read VGA status port 3DAh, transaction 1234h:

```
00 01 02 00 34 12 01 00 DA 03
```

Example successful response with value 09h:

```
00 01 01 00 34 12 02 00 09
```

## Integration stage

The service dispatch table and code live in FLASH. RPC owns no static
payload buffer. The on-target self-test runs before scanout starts and the
subsequent VGA reset restores the original demo initial state. The demo
renderer is now selected from VGAState registers, not from the demo index.
`display_dirty` is set on I/O register writes; the future transport service
loop must consume it at a safe point. It must not reconfigure scanout in
an IRQ or publish partially updated scanout state. A successful write ack
means the register/memory operation executed, not that a new video frame
is already visible. No physical transport or live command loop is added
in this stage. No change to HOST or C2 behavior.
