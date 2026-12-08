# EXT logical RPC v2

The API is independent of GPIO, SIO, PIO, clocks, DMA and link framing.
`ext_rpc.h` is the common wire ABI; `svga_rpc.h` defines the VGA service IDs.
The existing C2 link is not modified. No C struct is sent on the wire.

One request or response consists of the following bytes (little endian):

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | Function ID |
| 1 | 1 | Payload length, 0..128 (header excluded) |
| 2 | 1 | Transaction ID, echoed unchanged in response |
| 3 | 1 | Control: bit 0 EXPECT, bit 1 RESPONSE, bits 2..4 status, bits 5..7 reserved (zero) |
| 4 | length | Payload |

Maximum complete message: 132 bytes. ABI v2 replaces v1, not wire-compatible.
A request control byte must be 0 or 1. A response has bit 1 set, bit 0
clear and the result code shifted left by 2. The transport/session must agree
on ABI before normal traffic; GET_INFO is not a v1/v2 autodetector.
Transaction IDs wrap modulo 256; do not reuse one while its response is
outstanding. For this version, the transport must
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
without space for its reply. With a 132-byte reply buffer all functions fit.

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

`u8`, `u16`, `u24`, `u32` denote unsigned integers of the given width. The VGA
aperture address is relative to A0000h, range 0..1FFFFh, not a backing VRAM
address. Block reads/writes perform successive byte accesses. Writes of
width 16/32 use the corresponding existing VGAState operation. Operations
are ordered and preserve the VGA latch, odd/even and bank semantics of that
implementation. Only the existing chain4 contiguous-span helper may bypass
individual byte writes. An invalid range is rejected before any access.

| ID | Function | Request payload | Successful response payload |
| --- | --- | --- | --- |
| 00h | GET_INFO | none | ABI version u8, max payload u8, logical VRAM KiB u16, SRAM VRAM KiB u16, capability mask u8 |
| 10h | VGA_IO_READ8 | port offset u8 | value u8 |
| 11h | VGA_IO_WRITE8 | port offset u8, value u8 | none |
| 12h | VBE_READ16 | selector u8 (0=index, 1=data) | value u16 |
| 13h | VBE_WRITE16 | selector u8 (0=index, 1=data), value u16 | none |
| 14h | VGA_MEM_READ | aperture offset u24, count u8 (1..128) | count bytes |
| 15h | VGA_MEM_WRITE | aperture offset u24, 1..125 bytes | none |
| 16h | VGA_MEM_WRITE16 | aperture offset u24, value u16 | none |
| 17h | VGA_MEM_WRITE32 | aperture offset u24, value u32 | none |
| 18h | VRAM_RAW_READ | physical offset u24, count u8 (1..128) | count bytes |
| 19h | VRAM_RAW_WRITE | physical offset u24, 1..125 bytes | none |
| 1Ah | OSD_SCANOUT | mode u8: 0 guest, 1 blank, 2 text | none |

GET_INFO capability bits: bit 0 SVGA service, bit 1 backed PSRAM tail,
bit 2 actual output supports 800x600 (digital SLAVE). A missing bit 2,
including older r23 firmware, must not enable BIOS modes 102h/103h.
Bit 3 advertises OSD_SCANOUT.
The logical VRAM size is 512 KiB even when bit 1 is clear. VGA I/O ports
are encoded as offsets 0..2Fh relative to 3B0h (absolute ports
3B0h..3DFh). VBE selectors map to 1CEh/1CFh. Function IDs 10h..1Fh
are reserved for the initial VGA service; other IDs remain available. Unmapped accesses within the aperture are
handled by VGAState, not interpreted as host memory addresses.

OSD_SCANOUT only selects scanout; it does not save or write guest memory,
registers, DAC or latches. The HOST must stop guest execution, drain writes,
and keep a backup of physical VRAM [0,40768) until it has restored all
bytes. The font uses normal VGA plane-2 layout in [0,32768), MSB first,
16 visible rows per glyph, 32 reserved rows per glyph. The 80x25 cells
are at [32768,40768), four bytes each (character, attribute, ignored,
ignored). Use synchronous 1Ah: guest -> blank, upload via RAW_WRITE,
blank -> text; on exit text -> blank, restore all bytes, blank -> guest.
Repeated modes are harmless; direct guest <-> text is rejected. ACK is
publication, not a vblank completion fence. Text uses 640x400 centered
in 640x480, a fixed CGA palette, no blink or cursor. Guest scanout and
palette are derived again on exit. The lease survives HELLO/QUERY; a new
SESSION_BEGIN abandons the old override, not a restoration of old bytes.
A new HOST must initialise a new guest; a lost backup cannot be recovered.

Example: read VGA status port 3DAh, transaction 34h:

```
10 01 34 01 2A
```

Example successful response with value 09h:

```
10 01 34 02 09
```

## Integration stage

The service dispatch table and code live in FLASH. RPC owns no static
payload buffer. The on-target self-test runs while scanout is blank and the
subsequent VGA reset restores the original demo initial state. The demo
renderer is now selected from VGAState registers, not from the demo index.
`display_dirty` is set on I/O register writes; the future transport service
loop must consume it at a safe point. It must not reconfigure scanout in
an IRQ or publish partially updated scanout state. A successful write ack
means the register/memory operation executed, not that a new video frame
is already visible. No physical transport or live command loop is added
in this stage. No change to HOST or C2 behavior.

## Dual-core stage

Core 0 owns HSTX, its DMA IRQ and the active scanout configuration. Core 1
owns VGAState, RPC execution and the requested configuration. The autonomous
self-test and all demo programming run on Core 1, with no external link yet.
The producer publishes a volatile 32-bit mode/revision and never waits for
Core 0. At vertical blank Core 0 may copy the requested parameters into its
private active configuration, rejecting a changed revision without spinning.
DMB orders shared SRAM accesses; there is no mutex, FIFO or acknowledgement
in the runtime protocol. The SDK uses its own FIFO to launch the core once.
VRAM and the per-entry palette are shared directly; transient tearing is
allowed. VGA status is a separate volatile byte written by the video core.
The two fixed-size DMA packets remain unchanged. Bulk native memory helpers
run from FLASH, since scanout does not call them. Code overlay is a later step.

## Renderer code overlay

The seven hot renderer groups (RGB565, indexed, text, EGA, monochrome,
Mode X, CGA4) have distinct FLASH load images and a shared SRAM execution
address. Core 1 still publishes mode requests without waiting. Core 0
selects the group from a stable snapshot during vblank; its resident HSTX
IRQ drains DMA before replacing that group's instructions, executes DSB/ISB
and restarts the pipeline. Same-group changes do not reload code. A stale
request can select black until the next vblank, never execute a wrong group.
The two packet buffers remain fixed size; physical VRAM is unchanged.
