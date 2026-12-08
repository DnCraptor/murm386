# EXT coprocessor — SVGA

This is separate from the existing Frank Core 2 `slave/` project.

The role values are currently set explicitly near the top of the root
`CMakeLists.txt`; edit those values for each build. Use separate build
directories (BOARD is cached). Set CPU_SPEED=504 for the current EXT bench.

| Role | HOST | SLAVE | EXT_LINK_TEST | BOARD | Status at r21 |
| --- | --- | --- | --- | --- | --- | --- |
| Standalone emulator | OFF | OFF | OFF | selected board | existing |
| EXT benchmark HOST | ON | OFF | ON | M1 | tested |
| Emulator EXT HOST | ON | OFF | OFF | M1 | r21 remote guest VGA + local diagnostic mirror (UAT pending) |
| EXT RPC SLAVE | OFF | ON | ON | M2 | tested |
| Autonomous SLAVE | OFF | ON | OFF | M2 | demo, no live EXT RPC |
* `-DFORCE_HDMI=ON` or `-DFORCE_VGA=ON` override the output probe. VGA wins.
* `-DSLAVE_PSRAM=OFF` explicitly exercises the missing-tail path.

For the autonomous demo (EXT_LINK_TEST=OFF), no Dupont connections are
required. Boot the SLAVE by itself.
It cycles through the VGA/SVGA test modes, starting with a 640x400 RGB565
color test in 640x480 HSTX timing. The red last row/column marks the end of
that 500 KiB framebuffer. The startup memory test checks all 512 KiB.
A green square in the bottom-left means the PSRAM tail passed; yellow means
it was absent, disabled or failed. The LED lights after successful start;
it goes out on any HSTX restart. A boot failure blinks 1 (clock), 2 (VRAM),
or 3 (video setup) times per group.

The SDK 2.3.1 default linker script is retained with overrides. Inspect the
ELF map: `.svga_vram` must be NOLOAD at 0x20000000, size 0x7d400;
ordinary RAM must start at 0x2007d400 and end at 0x20080000. Scratch X/Y
remain 4 KiB each. The renderer overlay is after the resident SCRATCH_X
sections, below the Core 1 stack. Link failure on RAM overflow is intentional;
do not reduce the 501 KiB VRAM reservation to make the target link.

Guest VRAM offsets 0..0x7d3ff map to SRAM (501 KiB). The last 11 KiB map to optional
PSRAM via the uncached alias, or behave as defective memory (discard writes,
return 0xff per byte). The generic VRAM API splits crossing requests; direct
DMA spans are granted only when a whole range has one real backing store.
The VGA register, RPC service and physical EXT transport are implemented
and tested by the dedicated benchmark. See EXT_RPC.md and EXT2_TEST.md.
Stage 11.2 routes guest VGA callbacks through the r21 RPC client; the
local VGA device is retained as a transitional diagnostic mirror and OSD
backend. The remote adapter owns guest reads (except the transitional
256 KiB capacity report).

Native memory tests (run from repository root):

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Icoprocessor \
  coprocessor/svga_vram.c coprocessor/tests/test_svga_vram.c -o /tmp/svga-vram-test
/tmp/svga-vram-test
```

## EXT transport test bench

See [EXT2_TEST.md](EXT2_TEST.md) for the current 4+4 wiring, adaptive
discovery, qualification, recovery and RPC benchmarks. The filename is
historical.

## Next priority: emulator HOST integration

Baseline: r21 (`5ea2f7a`). Freeze transport optimizations until the real
emulator displays through SLAVE. At 4+4 / 48 MBd / T0, UAT measured
RPC 789816, ECHO 6963025, WRITE VRAM 6309148, READ VRAM 5151320 B/s;
C1 R0 E00, with two failed 60 MBd qualification trials (X04 on EXT6).

Target HOST: HOST=ON, SLAVE=OFF, EXT_LINK_TEST=OFF, BOARD=M1.
Keep the existing tested SLAVE: HOST=OFF, SLAVE=ON, EXT_LINK_TEST=ON,
BOARD=M2. Do not change the RPC ABI or the 501 KiB SRAM VRAM reservation.

Integration checklist (Stage 11.2; hardware UAT pending):

- [x] Add ext_sio/ext_wire and generated PIO header to the emulator HOST
  target. CPU TX (T0) and r21 framing remain fixed.
- [x] Extract a Core 1-owned client with discovery, HELLO/READY,
  BUILD/GET_INFO, ECHO qualification, transaction validation and keepalive.
  Reconnect without replaying failed operations. No benchmark drawing.
- [x] Reserve EXT PIO0 SM0/1 and instruction memory. Transitional local
  VGA and HDMI use PIO1, SD retains its existing configuration, QMI PSRAM
  is unchanged. Physical PS/2 is disabled. Start the client only after the
  final boot clock setup (or a fatal boot error that cannot change clocks).
  Retain the local screen until remote VGA and OSD are implemented.
- [x] In MURM_EXT_HOST, disable physical PS/2 (both devices), NES, I2S,
  PWM, beeper and hardware AY using the board capability definitions.
  USB HID remains available. Keep guest device semantics; remote audio
  is a later stage. Never drive GP22/26/27/28 on HOST while connected.
- [x] Route guest VGA port reads/writes (including status/attribute flip-flop,
  DAC and ordered word I/O), VBE 1CE/1CF and A0000-BFFFF memory accesses
  through a single remote device backend. The existing service supports
  aperture offsets, byte blocks, 16/32-bit writes. Keep planar latch and
  side-effect ordering. Serialize all transactions on one HOST owner;
  no blocking transport calls from IRQ handlers.
- [x] Replace pc_guest_video_copy and vga_mem_write_string paths in the
  HOST build. Use ordered RPC writes, split at the payload limit and legal
  aperture boundaries. Preserve fallback and partial-transfer semantics:
  never report a failed or uncertain write as safe to repeat.
- [ ] Audit all JIT/HLE/native BIOS bypasses. PCI LFB is not advertised by
  the current native VBE BIOS (PhysBasePtr=0). Disable the unsupported BAR
  mapping in the initial remote backend; add raw physical VRAM RPC later
  if needed. Do not use a shadow VRAM/MPU dirty tracker for first boot.
- [ ] Add a bounded HOST-owned asynchronous write queue after synchronous
  correctness. Copy bytes into owned buffers (no retained guest pointer).
  Preserve order, latch-sensitive accesses, flush before VGA reads,
  register/mapping changes, reset and UI transitions. One transport owner;
  no RPC from IRQ. Never replay an uncertain transaction.
- [ ] Resolve local VGA state ownership, reset and video profile reporting.
  SLAVE owns guest-visible VGA registers, VRAM, latch and retrace; local
  scanout must not be mistaken for the remote display. Keep gfx_buffer
  allocations until OSD, scratch, paging and stack users are audited.
- [ ] Replace the HOST OSD backend with RPC, including boot messages,
  Disk Manager and settings. Pause the guest and flush writes, save the
  physical VRAM region to HOST (raw VRAM RPC), save guest registers/latch,
  reuse that region for OSD, then restore both before resuming. Do not
  allocate a separate SLAVE framebuffer or reduce the 501 KiB reservation.
- [ ] Handle idle/paused emulator, periodic keepalive and independent resets.
  A reconnected transport does not restore VGA state after SLAVE reset.
  Define a safe resynchronization/reset policy before resuming x86; never
  blindly replay an uncertain write or a read with side effects.
- [ ] UAT: start in text mode, boot BIOS/DOS, verify keyboard, mode 13h,
  palette and planar operations, then REP/string/JIT and VBE banked access.
  Test OSD/boot path and independent HOST/SLAVE restarts. Only after
  correctness, benchmark actual guest video traffic.

## Stage 11.1b link-only UAT

Keep the tested r21 SLAVE (no new image required). Build M1 with HOST=ON,
SLAVE=OFF, EXT_LINK_TEST=OFF, CPU_SPEED=504. The local screen still owns
all guest video and OSD. The SLAVE image is not changed by qualification.
Its existing link LED should stay on after negotiation; on loss it returns
to discovery blinking. HOST sends a full-size ECHO every 20 ms, even when
its guest is stopped or absent. A reconnected link does not synchronize
VGA state; the real remote backend remains a separate stage.
The legacy VGA256 build label remains until the remote video profile is
integrated. No transport optimization or ABI change is included.

Native client state-machine test (mock wire/PIO/clock):

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror \
  -Icoprocessor/tests/mock_ext_host -Icoprocessor \
  coprocessor/ext_host_client.c coprocessor/tests/test_ext_host_client.c \
  -o /tmp/ext-host-client-test
/tmp/ext-host-client-test
```

## Stage 11.2 synchronous guest video UAT

Stage 11.1b link-only UAT passed (both LEDs steady with the existing r21
SLAVE). Keep the same build settings and SLAVE firmware. Guest VGA ports,
VBE, aperture reads/writes and accepted chain4 string/copy spans now go
through a single Core 0 -> Core 1 mailbox. Every operation is acknowledged.
The mailbox publishes stack-backed arguments with release/acquire and
waits for completion; no asynchronous write queue yet. It is not an IRQ
API. Initial connection wait is bounded to 10 seconds per call. Any failed
or uncertain guest operation or subsequent loss of the used session is
fail-stop, even if discovery later succeeds. Restart HOST; no implicit
replay or resumption against an unknown VGA state.

Local VGA remains a diagnostic mirror for this UAT, including its old
256 KiB profile. The VBE memory-size report and bank mask retain that
capacity; LFB enable is masked and the PCI framebuffer BAR is not installed.
Native BIOS palette mode-set loads the same DAC bytes on both adapters
and resets the DAC write index to zero. Native BIOS and other guest I/O
otherwise use the ordinary callbacks. Wide reads explicitly execute in
ascending address order; the fast chain4 string path only accepts spans
before sending any bytes. A rejected fast path falls back to scalar VGA.
At aperture wrap, wide writes split into ordered bytes. No SLAVE storage,
wire format, PIO program or transport revision changes.

With an SD card, BIOS/DOS guest text should now appear on SLAVE as well
as the local monitor. Boot errors, splash and Disk Manager/OSD are still
local only; a no-SD boot does not exercise guest VGA. Verify mode 13h,
planar modes and native BIOS palette after first text boot. The full
JIT/HLE bypass audit, remote OSD, final video profile and state recovery
remain separate tasks. Expect reduced throughput in this correctness-only
stage: scalar RPC is synchronous and local scanout still runs.

Native VGA adapter test (mock local VGA and RPC, actual adapter code):

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Isrc -Icoprocessor \
  coprocessor/ext_host_vga.c coprocessor/tests/test_ext_host_vga.c \
  -o /tmp/ext-host-vga-test
/tmp/ext-host-vga-test
```

## Stage 11.2c consecutive write batching and failure diagnostics

Stage 11.2b UAT: PS/2 restored, VC screen restore fast; scalar text remains
slow. CheckIt v1 hangs at video test #5; Ctrl+Alt+Del did not recover it.
The hang cause is not yet confirmed. A used-session failure now displays
local EXT VGA Error with request function, reason (1 timeout, 2 failed
RPC/session), and first recorded wire error (0 means no wire-stage error
was recorded). No uncertain command is replayed. A physical PS/2 reset
chord is detected in the input producer before queueing, independent of
x86 polling while keyboard interrupt service is still running.

Core 0 accumulates consecutive byte writes up to 125 bytes, preserving
order. Wide stores join only where byte semantics are equivalent. Reads,
VGA/VBE port operations, explicit transfers and platform service flush the
run synchronously; no asynchronous queue or protocol change. Do not infer
success from a local mirror update before the pending run is acknowledged.

## Stage 11.2d recoverable guest RPC (r22)

Stage 11.2c UAT: scalar text output remains slow; CheckIt stopped with
RPC 11, reason 2, wire 6. Both LEDs were lit after rediscovery. Do not
limit the link to a lower speed or change the write-combining policy.

A single outstanding guest request retains its original tag and caller
buffers through reconnect. The separate service tag used by BUILD/ECHO/
GET_INFO does not advance the guest sequence. BEGIN opens a new guest
session only at HOST startup; QUERY returns the last completed tag,
function, reply length and status. If the last operation is the pending
one, acknowledge it locally (RESULT fetches cached read data without
repeating the read). If the last operation is the previously acknowledged
one, retransmit the pending request. Any other result, inactive session
(real SLAVE reboot), RPC application error or 10 s timeout is fail-stop.
The modulo-256 sequence is sufficient with one outstanding request and
no old frames surviving rediscovery. No persistent history or flash writes.

SLAVE records completion after dispatch and scanout publication, before
sending the response. The 133-byte session record lives in SCRATCH_Y;
verify the real linker budget. The standalone benchmark explicitly opens
untracked mode. Both firmware sides must be rebuilt for revision 22;
physical framing, DMA/PIO and 60/48/32 MBd selection remain r21.

## Stage 11.2h text-only presentation batching

Stage 11.2g UAT: asynchronous FIFO alone did not noticeably improve speed.
A HOST framebuffer refresh is intended only for text, not graphics. The
512 KiB guest graphics VRAM remains on SLAVE; do not introduce a new
HOST graphics framebuffer or a full graphics-frame copy protocol.

Core 0 stages ordinary odd/even text stores in one 4096-byte page with
512 bytes of dirty bits. Repeated writes to a byte retain the last value;
untouched bytes are not copied from a potentially stale local mirror.
Service publishes dirty runs at about 60 Hz; switching pages, critical
register operations and reads publish first. Native BIOS cursor updates
retain only the latest complete position. The existing r22 FIFO and
reconciliation semantics are unchanged. Planar, chain4, and other
non-text paths retain the previous operation stream. No SLAVE rebuild
or new graphics backing storage is required.

## Stage 11.2i Core 1 presentation worker

Stage 11.2h UAT (CheckIt v1): 47337 video CPS, 1897 Dhrystones,
38.0K Whetstones. Earlier r22 result: 4508 CPS, 2529 Dhrystones,
40.7K Whetstones. Remove both Core 0 periodic VGA service/clock calls;
repeat the CPU benchmark before attributing the entire DhS change to them.

Core 0 text stores update data, atomically OR dirty bits and publish work.
No sender lock, timer read, bitmap scan or text packet construction on
that path. Core 1 takes dirty runs at 60 Hz, clears the selected bits
before copying, and owns each immutable packet until r22 ACK. A new store
racing a copy marks the byte for a later refresh. Cursor position uses one
atomic latest-value mailbox; one complete indexed update per refresh.
Critical register/read/page barriers request immediate publication and
wait for it before draining the ordered FIFO. Partial graphics runs are
published by Core 1 after 1 ms (or at a barrier); full or disjoint runs
retain the existing Core 0 FIFO producer, which only stages guest data.
Noncritical graphics writes still enqueue without waiting for ACK.
No extra graphics framebuffer, no SLAVE changes or wire revision bump.

Optional native concurrency regression: compile the existing HOST VGA
adapter test with `-DEXT_TEST_THREADS -pthread` (100000 text stores racing
a real second thread). Re-run CheckIt v1 to measure the hardware result.

## Stage 11.2j HOST text-only local display

The local VGA backing is now 96 KiB (32 KiB interleaved character/attribute
bytes, 64 KiB packed plane-2 font data for all eight font slots). The remote
VGA remains authoritative; no local graphics copy or graphics scanout is
required. Local sync/status and service OSD stay active. The logical guest
profile remains VGA256 until the independent 512 KiB VBE profile is enabled.
Native raw-pointer graphics API returns unavailable on HOST; it needs a
remote API, not another framebuffer. Nonstandard no-clear transitions from
graphics can leave the local diagnostic text/font copy stale; SLAVE remains
authoritative. Normal text initialization and font loads populate the cache.

SRAM4..7: local display 0x20040000..0x20057fff; EXT region
0x20058000..0x2007ffff. The latter holds the four EXT modules' code/constants
and the mailbox, FIFO, DMA and text staging buffers. Startup copies the
code and zeros the buffers before launching Core 1. The rest stays reserved
until linker/UAT verification. SRAM0..3, stack, JIT and paging allocations
are unchanged except for freeing the relocated EXT objects. No change to
r22 or the SLAVE memory budget. Compare CheckIt and the new ELF map.

## Stage 11.2k upper SRAM JIT arena

EXT emulator HOST with XLAT and NO_PAGING moves the shared RM16/PM32
SRAM code arena out of RAM_4_EXT. The separate CMake cache setting
XLAT_HOST_SRAM_ARENA_KB defaults to 112 KiB (0 disables it); the standalone
XLAT_SRAM_ARENA_KB default and placement stay unchanged.

Default SRAM4..7 layout (half-open ranges):
- 0x20040000..0x20058000: local text/font backing (96 KiB).
- 0x20058000..0x20064000: EXT code, constants and buffers (48 KiB budget).
- 0x20064000..0x20080000: executable JIT L1 (112 KiB, NOLOAD).

Linker region limits protect EXT objects from the JIT arena. The old
RAM_4_EXT stack reserve is freed by the arena relocation. No changes to
PSRAM arena sizes, PM32 slot policy, or r22. RM16 and PM32 continue to
share the same SRAM arena under the existing ownership rules. Verify the
actual ELF map and measure RM16/PM32 separately before further tuning.

Stage 11.2k UAT: CheckIt v1.10 reports 9103 Dhrystones, 47337 video CPS
and 83.0K Whetstones; CheckIt v3 reports 5100 Dhrystones and 72.5K
Whetstones. The competitor target of 10000 Dhrystones refers specifically
to CheckIt v3. Current progress is 51%; the v1.10 result is not comparable
to that target. These benchmark results do not isolate PM32 performance.

## Stage 11.3a banked remote VBE

EXT HOST keeps the 256 KiB legacy VGA addressing/profile but gives its
VGAState the remote 512 KiB DISPI address space, not the compact 96 KiB
local text backing size. VBE 4F00h and DISPI VIDEO_MEMORY_64K report eight
64 KiB banks. Banks 0..7 are available for packed modes; planar 102h
retains its one per-plane window. The final 11 KiB is optional PSRAM on
SLAVE; no additional image pages depend on this tail. Mode 101h
(640x480x8) uses the existing SLAVE indexed scanout, and nonzero bank
chain4 writes can use the same RPC block path as bank zero.

The HOST BIOS no longer advertises the three 320x200 packed true-color
modes that current SLAVE scanout cannot display. 102h remains digital
output only on SLAVE; output-specific capability negotiation is pending.
Standalone BIOS mode tables and VRAM size are unchanged. The firmware
name is SVGA512-HOST (legacy VIDEO_MODE still VGA256 internally).
The native raw-pointer framebuffer API and PCI LFB remain unavailable;
WINN requires an explicit remote physical VRAM API. No new graphics
buffer or protocol revision. Rebuild HOST only.

## Stage 11.3b native physical VRAM (r23)

RPC 18h reads physical VRAM (24-bit offset, count 1..128); 19h writes
(24-bit offset, 1..125 data bytes). Both reject requests crossing the
512 KiB logical end before any side effect, bypass VGA aperture mapping
and preserve registers/latches. Missing PSRAM tail reads FF and discards
writes. Existing r22 reconciliation retains the last result. No new
permanent SLAVE buffers. Both firmware sides must use r23.

Native DOS API v25, entry 123, exposes raw VRAM size/read/write.
The ordinary direct buffer API remains unchanged, returning NULL on EXT
HOST. The Windows planar driver uses the raw interface only when no
direct pointer exists: convert each dirty rectangle a row at a time
(maximum 400 bytes of temporary storage), not a new graphics framebuffer.
The existing application 8-bit drawing surface is unchanged. Rebuild
WINN and the separate VGA800.DRV to exercise the new API.
Raw writes are ordered with the normal guest FIFO and do not update the
local diagnostic text mirror. A future remote OSD must explicitly save
and restore remote backing; no change to JIT or PSRAM arena sizes.

## Stage 11.3e VBE 103h and remote output capabilities (r23)

GET_INFO bit 2 advertises the SLAVE's actual digital 800x600 capability.
HOST publishes the qualified capability atomically and retains it across
transport recovery. The native BIOS advertises and accepts 102h/103h only
with this bit; older SLAVE firmware and analog output omit both modes.
Standalone BIOS mode tables remain unchanged. Rebuild both firmware sides.
103h uses 480000 bytes of the guaranteed SRAM VRAM, eight 64 KiB banks,
800-byte pitch and no extra image pages. Existing digital scanout is reused.
WINN VBE8 also accepts 800x600; its sole GDI surface is allocated as before.
No extra static graphics backing, no changes to JIT, DOS API or RPC sizes.

## TODO: WINN display drivers

- [x] Adapt the built-in VBE8 driver (100h, 640x400x8) and VGA320.DRV
  to remote RAW VRAM, retaining the local direct-pointer fast path.
- [x] Add WINN support for VBE 101h (640x480x8, 256 colors), using
  the same packed-pixel driver backend as 100h where possible.
- [x] Implement VBE 103h (800x600x8, 256 colors) in the HOST BIOS and
  the WINN packed driver, gated by the SLAVE output capability.
- [ ] UAT 103h mode setup, banks, digital timing, and 102h/103h rejection
  on analog SLAVE output.
- [ ] Audit other SLAVE scanout modes and add WINN drivers for supported
  modes that are useful to GDI. Do not advertise unsupported modes.
- [ ] Reuse dirty-rectangle transfers and existing application surfaces;
  avoid a redundant full-size graphics framebuffer in HOST SRAM. Keep
  the standalone driver path and existing WINDDI application ABI.
- [ ] Verify each mode on hardware, including palette, cursor, clipping,
  mode restore and both local and remote output paths.

## TODO: 2D acceleration and VBE/AF

- [ ] Design a capability-based 2D acceleration RPC interface with
  ordered execution, bounds checking and explicit completion semantics.
- [ ] Implement SLAVE-side rectangle fill, overlap-safe rectangle copy,
  line drawing and monochrome bitmap expansion; extend with clipping,
  raster operations, color key and off-screen VRAM surfaces as needed.
- [ ] Expose a transport-independent native DOS 2D API with local software
  fallback. Reuse it for remote OSD and optional WINN GDI/DDI acceleration,
  preserving the existing application ABI and standalone fast paths.
- [ ] Investigate VBE/AF (VESA BIOS Extension/Accelerator Functions), its
  driver ABI and compatible guest software. Implement a guest-accessible
  VBE/AF driver over the SLAVE 2D engine where practical; retain standard
  VGA/VBE compatibility and do not advertise unimplemented capabilities.
- [ ] Evaluate S3/Cirrus-compatible register interfaces separately for
  existing guest Windows display drivers. Benchmark before committing.

## TODO: deferred performance work

- [ ] PM32 SRAM JIT arena: replace the two fixed L1 slots with dynamic
  variable-size region placement, using the RM16 L1 implementation as a
  reference. Store native code and its source snapshot together; retain
  the existing RM16/PM32 arena ownership and invalidation rules. Reuse or
  evict regions only at safe outer dispatch boundaries, with correct link
  invalidation and instruction synchronization. Measure SRAM occupancy,
  hit rate, evictions and promotion cost with protected-mode workloads.
  Keep the existing PSRAM arena sizes unchanged; no local graphics mirror.
- [ ] Prioritize large VRAM arrays: raise RPC payload from 128 toward 248
  bytes (245 bytes of write data), after checking the real linker map.
  Current u8 wire reply length limits universal payload to 251 bytes.
  Straight enlargement to 248 costs 720 additional bytes on SLAVE
  (480 RX DMA + 240 request/reply buffers); keep 501 KiB SRAM VRAM.
- [ ] Investigate bulk/streaming VRAM operations and fewer acknowledgements
  and DMA re-arms, with CRC validation before side effects and explicit
  partial-transfer semantics.
- [ ] Reduce per-word RX DMA checks only with equivalent error/STOP,
  timeout, bounds and ordering guarantees; optimize CRC16 per pair/block.
- [ ] Tune pair/block crossover for short RPC only after bulk traffic.
- [ ] Reconsider HOST DMA TX against the optimized CPU TX baseline;
  no SLAVE TX DMA buffer without a measured benefit and memory budget.
- [ ] Keep physical 16-bit frames. r17 32-bit forward trial regressed
  throughput and had a CRC error at 48 MBd; revisit only with a better
  RX implementation. Investigate EXT6 loading at 60 MBd separately;
  FAST slew trial r15 lost the link and was reverted in r16.
