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

## Stage 11.4a remote OSD scanout primitive (r23)

GET_INFO bit 3 and RPC 1Ah switch between guest, blank and service text.
Reuse the existing text renderer with a temporary 40768-byte physical
VRAM lease (font slot 0 and 80x25 interleaved cells). No extra framebuffer,
no new hot renderer, no writes to guest registers, DAC or latches; restore
scanout from current guest registers and invalidate the palette cache on
exit. Both digital and analog use the existing 640x480 timing for OSD.
The SLAVE primitive does not allocate backup storage or modify VRAM.
HOST integration is the next stage: pause/flush, allocate and read a
complete backup before the first raw write, convert the existing OSD font
and cells, publish updates, then restore before resuming. Fail-stop on
uncertain writes; keep local diagnostics for absent link/backup.
Rebuild SLAVE only for this stage; no HOST menu is redirected yet.

## Stage 11.4b HOST OSD lease backend (r23)

The new Core 0/thread-only backend takes a caller-owned, writable 40768-byte
backup (lifetime: successful begin through synchronous end). No permanent
buffer, no allocator or filesystem dependency in the backend. The caller
must suspend guest execution for the complete lease, including callbacks
that can access VGA, and must not overlap the backup with the font/cells.
A new atomic ready-capability snapshot is zero until SESSION_BEGIN or
recovery QUERY succeeds and during link loss/terminal failure. Existing
BIOS capability queries still retain the last qualified low byte.
Begin drains pending guest writes via RAW_READ, saves all leased bytes
before the first mutation, selects blank, expands the LSB-first HOST font
into the existing MSB-first VGA plane-2 format, uploads 80x25 cells and
selects text. Updates accept a contiguous range of cells; repeated text
selection is a synchronous barrier. End selects blank, restores every
byte, then selects guest and releases ownership only after acknowledgement.
No VGA register/latch/mirror writes. The transport's fail-stop/reconciliation
rules apply; do not try another remote operation from the fault-screen path.
The ready check is advisory, not a guarantee that a subsequent RPC succeeds.

Stage 11.4c still needs integration: a suitable temporary backup allocator
(or safe local-only fallback), modal guest pause/resume, boot/diagnostic
handling and OSD update cadence. No menu is redirected by 11.4b alone.
Rebuild HOST only; SLAVE must already include 11.4a. No protocol or JIT
arena change. The backend is ordinary cold code, outside the fixed EXT
transport code placement list.

## Stage 11.4c modal HOST OSD integration (r23)

In normal USB HOST mode, Disk Manager, Settings and the welcome screen
can use the remote OSD. Pause before drawing; reserve the first 44768
bytes of the existing local 96 KiB mirror through the SD scratch backup
(4000 bytes of cells + 40768 bytes of remote VRAM backup). No new permanent
framebuffer, no extra PSRAM/XMS allocation, no JIT arena change. The local
mirror and palette/window state must be backed up before it is borrowed.
If extended scratch acquisition fails, use the existing local OSD only.
Restore the remote lease first, then the local scratch; a failed local
restore after extended acquisition is fatal. Fault diagnostics never
perform remote RPCs or SD operations. Unarmed warnings remain local.
Modal platform_poll stays in the UI until close even from nested native
applications; no guest or device service can run underneath the lease.
Custom TSR callbacks currently select the local path; a read-only RPC
barrier drains any previous Core 1 callback before acquiring the mirror.
USB DEVICE remains local until SD ownership/page switches are audited.
A new session after a hard reboot abandons the old lease as in 11.4a.
Full OSD frames are published at the UI cadence; dirty runs follow in
11.4d. Rebuild HOST only; hardware UAT pending.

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

## TODO: recovery and wide forward transport (Stages 11.5/11.6)

Recovery policy: when the SLAVE session survives, reconcile the outstanding
RPC exactly, preserving order and avoiding duplicate side effects. When the
SLAVE actually resets, start a new session, restore the VGA register state
and continue best-effort; graphics VRAM is not reconstructed. The guest
may redraw it; the user can reset HOST if the missing content is critical.
Do not allocate a permanent graphics mirror. This is not a promise of
lossless continuation across a physical reset.

- [ ] Correct register replay ordering (DISPI enable before virtual width,
  viewport offsets and bank; also audit DAC/index and CGA state).
- [ ] Handle a SLAVE reset during an active remote OSD lease; do not send
  TEXT directly from GUEST. Audit text/font recovery from the local mirror.
- [ ] Keep exact r23 reconciliation for transient transport errors; test
  physical reset separately from CRC errors and lost ACKs.

The forward pin plan is in `ext_forward_plan.h`. Keep EXT18/22/24/26 as
four return lanes. Forward lane IDs are independent of GPIO numbers; keep
legacy bits 0..3 (EXT2/4/6/8), reserve bits 4..11 for new contacts. Use a
16-bit logical mask, not the old nibble or an 8-bit mask. The following
are candidate assignments, not an instruction to bridge all contacts
between different board types or enable outputs before qualification.

| EXT | M1 HOST TX | M2 HOST TX (future) | M2 test SLAVE RX |
| --- | --- | --- | --- |
| 2 | GP14 | GP20 | GP20 |
| 4 | GP15 | GP21 | GP21 |
| 6 | GP16 | GP26 | GP26 |
| 8 | GP17 | GP27 | GP27 |
| 10 | GP18 | GP0 | GP0 (temporary; target QMI CS1 conflict) |
| 12 | GP19 (B only) | GP1 | GP1 |
| 14 | GP20 | - | TBD |
| 16 | GP21 | - | TBD |
| 15 | - | GP28 | GP28 |
| 25 | - | GP8 (B only) | GP8 (B only) |
| 28 | GP29 | - | TBD |
| 23 | TBD | - | TBD |

EXT23 is reserved as requested, but the wiring sheet labels it SND L,
not GP23 (GP23 is EXT36 on M1). No GPIO assigned until clarified.
On M1 RP2350A exclude EXT12 before configuring pins (QMI CS GP19).
On M2 RP2350A exclude EXT25 before configuring pins (QMI CS GP8), both
for a future HOST and for the test SLAVE. M1/M2 B uses GP47 QMI CS.
The target board must not reuse GP0 for RX while it is QMI CS1.
Old SPI PSRAM, PS/2, audio and ADC wiring must not drive candidate lines.
M1 EXT15 is GND and EXT16 is 3V3 on M2: never connect those mismatched
contacts as a data lane on the M1/M2 bench. Other unmatched lines remain
unconnected. No M2 HOST build is enabled by this pin plan.

- [x] Define the role/package pin plan and test all logical mask subsets.
- [x] Extended discovery: listen on all mapped SLAVE inputs (GP20/21/26/27,
  GP0/1, GP28 and GP8 only on B), negotiate the connected bench subset,
  preserve EXT8/EXT18 as discovery references and legacy fallback.
  Qualify with normal HELLO/ECHO/RPC; no separate training phase.
- [x] M1/M2 bench: operational 4+4, 5+4 and 6+4 verified with r24.
  PIO GPIO base 0 and IN_BASE 20 sample GP20..31,0..3 with IN PINS,16.
  Keep 501 KiB SRAM VRAM and both JIT arena sizes unchanged.
- [x] Compare actual goodput on the temporary bench: r24 4+4/48 MBd
  is faster than 5+4 or 6+4/32 MBd. Preserve the 4+4 fast path.
  No return widening at this stage.
- [ ] Final board: assign RX GPIO for EXT14/16/28/23, revisit GP0, and
  qualify all available forward lines for each supported HOST profile.
  The complete M2 B RX pool additionally needs GP8 (e.g. 24- or 32-bit
  sample window). Check PIO instruction memory, DMA and linker budgets.

## Stage 11.6b: r24 operational forward extension

Replace the separate GPIO trainer with the normal 60/48/32 MBd discovery
and actual RPC traffic. Both peers must run r24. Discovery probes the
M1-M2 forward pool (EXT2/4/6/8/10/12); EXT12 is excluded on M1 A.
SLAVE observes all mapped input pins including GP28 and GP8 (B only),
but selects only the safe M1-M2 bench subset. Future M1/M2 profiles
remain in ext_forward_plan.h. Do not connect M1 EXT16 to M2 3V3.
The reply contains three 16-bit masks and CRC16; the return data path
is unchanged. Selection scores the actual byte/pair framing goodput.
HELLO/ECHO and CRC remain the existing operational qualification.
Four or more selected forward lines carry 16-bit frames. Legacy mask F
keeps its original one-word RX fast path. A mixed 4/5/6 mask uses one
8-bit-sample TX word and two 16-bit-sample RX words; the second RX word
is committed only after STOP. Six lanes use three data symbols, five
use four. Both fit the existing finite DMA reservation; no VRAM or JIT
arena change. For fewer than four selected lines, retain the validated
legacy subset. Failed qualification falls back through rates, then the
legacy 4/2/1 lane groups. No new trainer, RPC or service handshake.

Build with EXT_HOST_BENCH=ON for the standalone HOST benchmark; use the
existing SLAVE switch on the other build. Disable EXT_HOST_BENCH for
normal emulator HOST. RPC_HOST_DMA_TX remains available for legacy masks;
the extended path uses CPU TX. Native codec tests are in
`tests/test_ext_forward_link.c`; bench hardware UAT passed.

## r25: bounded qualification retries and forward RX phase

UAT r24: 4+4 at 48 MBd and 5+4/6+4 at 32 MBd passed; both extended
masks failed at 48 MBd with S12 (STOP check). Give each baud three
qualification attempts at the detected return width, then three at
EXT18 only before excluding that baud. Do not spend the budget on an
unanswered discovery. On the extended forward path, rotate the sample
phase by 0/-1/+1 PIO clocks; retain the successful phase for reconnect.
The existing POLL suffix requests the phase, and the CRC-protected
reply confirms it. No new trainer, additional RPC or guest replay.
Legacy RX timing and the return data path are unchanged. Benchmark
reports PH0/PH1/PH2 (nominal/early/late on extended masks). Update both
peers to r25. The 200 ms resume expiry measures unanswered discovery,
not time spent on a failed qualification.

UAT 2026-12-09 (r25, 0c14773): 6+4, mask 3F/F, 32 MBd, PH0, ERR 12,
C1 R0 E00, handshake 1524 us. RPC 994038 B/s, ECHO 4325237 B/s,
WRITE 3405704 B/s, READ 3795066 B/s. The additional attempts and phase
sweep did not improve the negotiated speed over r24. No runtime error
was reported in the captured benchmark round.

### TODO: final coprocessor PCB only

- [ ] Requalify the extended bus at 48/60 MBd on the final dedicated PCB
  before further physical-layer speed/phase/slew tuning. The temporary
  M1/M2 bench retains unrelated peripheral circuitry on reused GPIOs.
  PS/2 mouse Zener loading on M2 GP0/1 (EXT10/12) is a suspected cause,
  not an established diagnosis. Assess the actual signal integrity and
  loading on the final circuit before attributing failures to the PIO.
  Repeat the 4/5/6 and final-width comparisons on the new hardware.
  Preserve r25 retries and fallback; do not spend further tuning effort
  on the temporary bench. Software-level RPC/bulk/DMA/CRC efficiency
  and correctness work may proceed independently of this deferral.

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
  RX implementation. Defer EXT6 loading at 60 MBd and physical-layer
  slew/phase tuning to the final coprocessor PCB; FAST slew trial r15
  lost the link and was reverted in r16.

## TODO: review findings (EXT HOST/SLAVE)

- [ ] `CMakeLists.txt` hard-codes `set(SLAVE OFF)`, which forces `HOST ON`
  and shadows any `-DSLAVE=ON` from the cache: the standalone firmware
  (no EXT, Z2 default) cannot be configured from this branch at all, and
  every build requires BOARD=M1. Restore a cache option (default: neither
  HOST nor SLAVE) before merging into main.
- [ ] HOST without a reachable SLAVE: the first synchronous VGA RPC of
  the BIOS mode set now waits for the SLAVE with the local "EXT VGA"
  plaque instead of stopping. Still to decide: a fallback (local
  text-only display with graphics modes refused) or document that HOST
  firmware needs the SLAVE.
- [ ] To verify on the boards: a lost SLAVE no longer stops the HOST.
  `wait_queue()`, `ext_host_wait_background()` and `ext_host_sync()` wait
  without a deadline; after 10 s `ext_host_link_waiting()` shows the
  local "EXT VGA" plaque, removed when the RPC completes. A SLAVE that
  rebooted (`SESSION_QUERY` r[0]==0) gets a new session and the HOST's
  register state (`ext_host_vga_restore_step()`: misc, SR, CRTC, GR, AR,
  DAC, indices, DISPI), then the pending operation again; the VRAM
  contents (a text-mode font included) come back only as the guest
  redraws them.
- [ ] To verify on the boards: fatal boot errors (`boot_halt_func()`,
  `wait_for_sd_card_func()`) are copied to the SLAVE once it is
  connected (`osd_fault_mirror_remote()`); guest faults stay local only.
- [ ] To verify on the boards: the SLAVE restarts through the watchdog
  (back to the boot picture) when, after a HOST has changed the display,
  no HOST discovery has started for 2 s (`HOST_LOST_US`).
- [ ] Ctrl+Alt+Del on the HOST PS/2 keyboard is consumed in
  `key_handler()` and calls `watchdog_reboot()`: the guest never receives
  it, so DOS warm reboot (and programs that trap it) no longer work. The
  USB HID keyboard path has no such interception, so the behaviour depends
  on the keyboard. Prefer a distinct emergency combination, or reboot only
  while Core 0 is blocked in an RPC wait.
- [ ] `dos_video_get_buffer()` returns NULL/0 on HOST. Native DOS API
  clients that still draw through the raw framebuffer pointer instead of
  the new raw VRAM API (table slot 123) silently lose output. Audit the
  native apps/ports and fail visibly where the pointer is required.
- [ ] Text staging (`stage_text`) keeps one 4 KiB window; every write
  outside it forces a full synchronous flush. Programs that alternate
  between text pages (page 0 at B800:0000, page 1 at B800:1000) pay a
  flush per window change. Measure; consider two windows or per-page
  dirty maps.
- [ ] `vga_bios_baner()` (HOST) builds `cells[160]` but initializes only
  `cols` cells and always sends 160 bytes: correct only for 80 columns.
  Initialize the whole array or send `cols * 2` bytes.
- [ ] `bios_10h_load_font_block()` (HOST) writes groups of up to three
  glyphs contiguously from `first_char + i`. When `first_char + count`
  exceeds 256 a group crosses character 255 into the next 8 KiB font
  block, unlike the byte loop, which wraps to character 0. Split groups
  at the 255 -> 0 boundary.

## TODO: CGA graphics modes in the native INT 10h

- [ ] AH=0Eh (teletype) in modes 04h/05h/06h writes character/attribute
  pairs into B800 as in text mode, producing pixel garbage; scrolling is
  the text-mode row copy. DOS output (INT 21h -> INT 10h/0Eh) in CGA games
  is affected. Reuse the AH=09h glyph path (8x8 font, foreground in BL)
  and scroll by 8 scanlines in both interleaved halves (0000h/2000h).
- [ ] AH=0Ah returns CF=1 in graphics modes; it needs the same glyph path
  without attribute changes.
- [ ] AH=0Bh BH=00h stores raw BL into 0040:0066 and drops the palette bit
  (bit 5) set by BH=01h. Keep the CGA color-select layout.

## TODO: PIT/PIC

- [ ] `i8259_withdraw_irq()` clears IRR but leaves the CPU interrupt line
  raised. After CLI, a mode-0 reprogram of PIT channel 0 and STI, the next
  INTA finds no request and delivers a spurious IRQ7 (INT 0Fh). With a
  Sound Blaster on IRQ7 its handler runs once more and sends an extra EOI.
  On a real 8259 with IF=0 the INT output simply drops. Lower the line
  (through the same XRIP/NVIC bridge as `cpu_raise_irq`) when
  `pic_get_irq(master) < 0` after the withdrawal.
- [ ] `i8259_irq1_epoch()` reads the master ISR only, so with AEOI the
  epoch is always 0 and the IRQ1 scan-code replay for chained INT 09h
  handlers is disabled. Rare under DOS; document or track the epoch per
  INTA.

## TODO: XT mode

- [ ] Port 62h: SW1 bit 0 (PB3=0) is always 0. 5150-compatible BIOSes read
  it as "IPL floppy drives present" and may fall back to ROM BASIC or
  "no boot device". Set it when the FDC is present, after checking with
  the XT BIOS images in use (GLaBIOS, Super PC/Turbo XT).

## TODO: video output

- [ ] `font_8x8` (drivers/vga/font8x8.c) is a plain `const` array in flash
  but is read per glyph scanline by `render_text_line()` (VGA ISR) and
  `render_text_line_to()` (HDMI) for CGA text. `font_8x16` lives in
  `.data` for this reason. Moving it costs 2 KiB SRAM: coordinate with
  the SRAM budget of each build (or reuse an existing RAM font copy).

## TODO: OSD

- [x] Restore Disk Manager navigation and Select/Eject hints in USB DEVICE
  mode on a separate line above the Esc/auto-exit hint (11.4c).

## TODO: native GEOSCAPE (apps/geoscape)

A native replacement for UFO: Enemy Unknown's `UFOEXE\GEOSCAPE.EXE` that
reads and writes the original game's files. GO.COM's loop is kept:
`geoscape "0"`, then `tactical "1"` / `geoscape "1"` while the geoscape
exits with errorlevel 2 (0: quit to DOS; both checked on the original).
In: the globe (day and night, rotation, zoom, centring), the clock and its
speeds, the sidebar, the main menu, the difficulty, the saved games list;
a saved game's 27 files held as they are and written back byte for byte
(`gs_test.c` on redtoad/xcom-editor `testdata/GAME_1..6` and MISSDAT);
the markers of bases, crafts in flight, detected UFOs, crash and landing
sites, waypoints, terror sites, detected alien bases, blinking; a saved
game made in a battle handed to TACTICAL as the original does (MISSDAT
the same as the original's, byte for byte); Options over the geoscape:
loading, saving (the name typed in its row), abandoning the game. Reference: the original
GEOSCAPE.EXE run in DOSBox, its screens and files compared.

- [ ] To check on the device: a new game (gs_new.c) built as the original
  builds it, its tables read from the original kept as
  `UFOEXE\GEOSCAPE.ORG` (the Russian release's layout only); the first
  base by a click on the globe and "Имя базы?". Its files compared with
  the original's new game: the same but for the random values and the
  bytes the original leaves uninitialised.
- [ ] To check on the device: a new game's countries' first funding as
  the original's code makes it (gs_new.c). The difficulty is kept for the
  session only, as the original does (IGLOB.DAT has no place for it).
- [ ] To check on the device: the crafts (gs_craft.c): Intercept's list,
  a ready craft sent to a point on the globe ("Target: waypoint"), its
  flight at its type's speed from GEOSCAPE.ORG, the message at the point
  (patrol or redirect), the landing at its base.
- [ ] To check on the device: the crafts' fuel, low fuel and the return
  home ("топливо на исходе", OK / OK - 5 сек), the status after landing
  (repairs, refuelling, rearming, ready) and its times, "Не хватает ..."
  for Elerium-115 or ammunition, all as the original's code does it. The
  colours and background of these two windows (BACK12, palette 4 here) and
  the spaces in the "Не хватает" sentence are not taken from the original.
- [ ] To check on the device: the flight as the original's code does it
  (gs_craft.c, gs_ufo.c): 1/8-degree moves timed by LOC 0x06/0x08, the
  take-off 5 minutes after a launch, patrolling at the waypoint (half
  speed, the fuel it uses); the UFOs of a saved game along their flight
  plans (GEOSCAPE.ORG), landing, waiting, taking off (ALIEN.DAT's
  activity), leaving at the plan's end.
- [ ] To check on the device: the alien missions as the original's code
  runs them (gs_ufo.c): the new game's mission and the first base's
  research mission, two each month, retaliation and terror missions in
  their months, the waves' UFOs every half hour, the alien base at an
  alien base mission's end, the alien bases' supply ships and activity.
- [ ] To check on the device: the UFOs' detection as the original's code
  does it (gs_ufo.c: radars, crafts, hyperwave decoders), the UFO markers,
  alien bases found by patrolling crafts.
- [ ] To check on the device: the "UFO seen" window as the original's
  0x431d0 (gs_craft.c): BACK15 with BACKPALS 8 (with a hyperwave
  decoder's report BACKPALS 3 and the longer window: the report's line,
  the craft's type, race, mission, zone), opened in 20 steps from 112,90
  (gs_ui_window_open, 0x24ae0), labels in 0x86 with dots to the values in
  0x8b. Tested here with a UFO made by hand.
- [ ] To check on the device: the windows opened in steps as the
  original's (gs_ui_window_open, 0x24ae0, each from its own small window):
  the menu, the difficulty, the games' list (load/save), Options, "UFO
  seen", the list of objects, "Запустите перехватчик", low fuel, a craft
  ready for landing, a terror site, a new base's name, a facility built,
  the craft's window (at each drawing), the armour, the UFOpaedia (its
  first time); the lists: "Прибытие", the base's transfers, the craft's
  weapons, "Строить модули" (its first time). The original's other
  windows and lists are drawn at once there too. The language's window
  (0x1575a) is not used here.
- [ ] To check on the device: an infiltration's end as the original's
  0x168f0 (gs_ufo.c): the zone's country (by its list: the first still a
  member, else the last) signs a pact and leaves at the month's end, 150
  to its and the zone's alien activity, an alien base in the zone; the
  mission begins again while the zone has another country to win.
- [ ] To check on the device: a UFO brought down in an interception as
  the original's 0x17360 (from 0x2f097): its mission ends unless
  rand(100) <= 40 + 4 * difficulty (a retaliation never), and then half the
  times starts in another zone (30 tries, the zone's ACTS weight not 0);
  a retaliation starts when rand(100) > 96 - 4 * difficulty, in the UFO's
  zone when rand(100) <= 50 - 6 * difficulty, else in the zone of the
  craft's base, unless one runs there (its first UFO after the wave's
  time, the UFO's race). OpenXcom does the same from its DogfightState.
- [ ] To check on the device: IGLOB.DAT's counts made again from LOC.DAT
  before each writing (gs_save.c, the original's 0x15920): crafts out,
  refuelling, repaired, those out with the UFOs and landing sites, the
  terror missions', the alien bases. They agree with the original's
  GAME_1, GAME_2 and GAME_6 here; GAME_3 holds others (written by
  TACTICAL or an earlier native build?).
- [ ] To check on the device: a base's defence as the original's code
  runs it (gs_ufo.c, gs_basedef.c, gs_battle.c): retaliation UFOs finding
  an X-COM base within 80 (XBASES.DAT), the next one flying at it; at the
  base its defences firing (BACK04, PALETTES.DAT's 2nd palette, "Выстрел",
  "Попадание!" / "Промах!", the gravity shield's second round, the UFO
  destroyed); then the base's defence battle (6x6 of its facilities, its
  soldiers, tanks and stores, the UFO's crew) and its briefing, or, with
  no soldier fit at home, "Пришельцы разрушили незащищенную базу" and the
  base lost (its crafts, soldiers, research, manufacture, transfers and
  aliens with it). The waits are timed as the original's retrace waits
  (70 a second), the sounds as the original's (below); the last base lost
  ends the game with the original's closing screens (gs_end.c).
- [ ] To check on the device: as the original's code does them
  (gs_craft.c): a click on the globe (the objects about it, a list when
  several), a UFO's window, a craft's window (status, base, speeds,
  altitude, fuel, weapons) with its orders, a UFO or a site as a craft's
  target ("ЦЕЛЬ:" and its name), the pursuit, "НЛО-n ПОТЕРЯН" and the
  orders of the crafts that followed it (home, patrol, its last place).
- [ ] To check on the device: the interception as the original's code
  runs it (gs_dogfight.c): the windows (one to four, minimised to their
  icons), the attack modes, the shots, hits, damage and the messages, the
  UFO's fire and escape, disengaging, the UFO's picture, the craft's speed
  held to the UFO's; the globe zoomed and centred on the craft and the
  interception music while they last; a UFO brought down on land left as
  a crash site, at sea lost (land tested on WORLD.DAT's polygons here).
- [ ] The interception: the radar's rows the original leaves over the UFO's
  picture (redrawn whole here). (No hyperwave decoder's report in its
  window: the original reads the UFO's decoded bit, 0x64 bit 40h, only in
  the "UFO seen" window, 0x431d0; OpenXcom has none there either.)
- [ ] To check on the device: a battle at a crash or landing site as the
  original's code sets it up (gs_battle.c, gs_craft.c): "Начать задание?"
  when a craft with soldiers or tanks aboard reaches the site, the map's
  blocks, the soldiers, tanks and equipment, the UFO's crew and their
  weapons, the light, MISSDAT/GEODATA, UNIPOS, UNIREF, OBPOSREF and
  MISSION.DAT, the briefing, the craft sent home, then TACTICAL. TACTICAL
  itself not run on them yet. The briefing's layout is from the code only:
  the original stops in js-dos after "Да", its screen not seen.
- [ ] To check on the device: terror sites as the original's code makes
  them (gs_ufo.c, gs_craft.c, gs_battle.c): a terror ship landing on a
  terror mission leaves a terror site (UIGLOB.DAT's terror number, 4..10
  hours), "ПРИШЕЛЬЦЫ ТЕРРОРИЗИРУЮТ" with its city (centre on it / cancel);
  crash and terror sites counted down each hour, kept 3 hours more while a
  craft flies to them, a terror site's end 1000 points to the aliens; the
  terror battle: a city map of 5x5, the craft's, the terror ship's crew,
  8..16 civilians, its briefing. An alien unit whose name is the
  original's string 0 gets its first 25 bytes; the original copies the
  whole string over the record's next fields.
- [ ] To check on the device: an alien base's battle as the original's
  code sets it up (gs_battle_alien_base): 5x5 blocks of 2 levels (its
  control room, two supply rooms, up to three 2x2 rooms), no craft's
  blocks, the soldiers placed by TACTICAL and their equipment in the supply
  rooms, the base's crew (the crew table's "UFO" 13, the base's race),
  Elerium-115 in its rooms, the briefing over BACK01.
- [ ] Battles: the terrain under a site found on WORLD.DAT's polygons here, the
  original by drawing them: a point on a polygon's edge may fall on the
  other side.
- [ ] To check on the device: the "lost" window and the list of objects
  as the original's (0x438ff, 0x427c6): BACK15 with BACKPALS 8, 0x86
  throughout; low fuel's window in 0x86 with the name and the words in
  0x8b centred on 128.
- [ ] To check on the device: a click on the globe by the object's kind
  as the original's (0x39926): a UFO, a crash or landing site: its
  window; a craft: its orders; a base: "Запустите перехватчик" with that
  base's crafts; an alien base, a terror site or a waypoint: its name
  and the crafts heading there (0x399a0), OK.
- [ ] To check on the device: "Запустите перехватчик" as the original's
  list (0x39db0): the crafts in the LOCs' order, scrolled past its rows,
  the status "ГОТОВ" in 0x8b, weapons/crew/HWPs counts in 0x8b when not
  0, "Отмена"; only a ready craft gets a target from it (a craft in
  flight gets its orders by a click on it on the globe).
- [ ] To check on the device: the globe turned as the original's
  (0x29077): while an arrow is held, once a clock step (the original's
  loop), by 120, 90, 60, 45, 30, 15 at the six zooms. The original wraps
  its tilt at 2820 (0xB04); the native globe stops at the poles.
- [ ] To check on the device: windows set again by the original's code
  (checked against GEOSCAPE.EXE's code): "Target: waypoint" over BACK12 on
  the background palette 6 (0x3a61e) and "Target:" an object on palette 4
  (0x3a2f0), both before over the globe's own picture; "not enough to
  refuel/rearm" at 32,20,256,160 with its words centred on 160 within 240
  about y 90 (0x2b650; it stood at x 0); the new base's banner text at x 8
  (0x3ab5b); the first base's name asked as every new base's (0x1e69a:
  opened in 86h from 96,90, typed by 0x3dfb0 at 54,108, no Esc), not in
  the colours 0xF0 with its own cursor. Checked and found as the
  original's: the craft's window and its orders (0x3adc0, 0x3abe0), the
  craft at its waypoint (0x43cb0), the promotions (0x338f0).
- [ ] To check on the device: a saved game's name typed as the original's
  0x13850: the slot takes the game's date, the list is drawn again
  without Cancel, the old name is edited by 0x3dfb0 (gs_ui_edit: small,
  0x8b, 26 at most, its blinking '*', Enter) at y 20 + 14 per slot from
  the first. The list's rows are 12 apart (0x139d0), so from the second
  slot on the name typed stands lower than its row, as the original's
  code places it: to be compared with the original in DOSBox. No Esc
  there, as in the original.
- [ ] To check on the device: the Russian font's own letters typed on
  their ЙЦУКЕН keys (gs_key_char): [ х, ] ъ, ; ж, ' э, , б, . ю, with
  Shift their capitals (codes 0x80..0x8B). The original takes them only
  as its keyboard driver gives them; this mapping is the native port's.
- [ ] To check on the device: the saved games list as the original's
  0x139d0: rows of 12 from 32, the dots from the name to 195, the hour,
  ':', the minute (a 0 before it under 10), the day and its suffix, the
  month, the year, each number with the original's 2-pixel gap after a
  group's last digit.
- [ ] To check on the device: the markers' blink as OpenXcom's
  Globe::blink (the original's timing not found): every 100 ms all of them
  together between their colour and the next; only the markers drawn
  again for it, not the globe.
- [ ] The globe's shading towards its rim differs from the original's. The
  day and night here are OpenXcom's (its gradient, noise and sun, without
  its optional seasons); the original's own shading is not that gradient
  (not in its data) and its code is not found yet.
- [ ] To check on the device: the hour's transfers and manufacture as the
  original's code runs them (gs_econ.c): "Прибытие" listing what arrives
  (OK / OK - 5 сек), the items, crafts (moved or bought), soldiers,
  scientists, engineers and aliens into their bases; the manufacture's
  hours, the units made (a craft at the base), the next unit's materials
  and cost (the funds, the month's spending), "Завершено производство:" /
  "Не хватает специальных материалов (денег) для производства". Tested
  here on files made by hand.
- [ ] To check on the device: "Прибытие" as the original's list (0x2e900):
  all the hour's arrivals (up to TRANSFER.DAT's 100), scrolled by the
  list's arrows. Tested here with 25 transfers arriving at once.
- [ ] More than 128 messages in one clock step are dropped (the events'
  array, static), their changes still made; the original tells each at
  once, OpenXcom queues them all.
- [ ] To check on the device: the day's facilities, research and wounds as
  the original's code runs them (gs_day.c): "Производство <facility> в
  <base> завершено", the radars counted again; "Исследование завершено"
  once a day, the project's points, its UFOpaedia entries (an
  interrogation's at random), the original's tree of new research,
  manufacture and facilities, "Вы должны исследовать ...", "Мы можем
  исследовать" (shown even empty, as the original does), "Мы можем
  производить"; the soldiers' days of recovery. Tested here on files made
  by hand.
- [ ] To check on the device: the research windows' buttons: "ОТЧЕТ"
  shows the articles of the day's projects (an interrogation's race when
  new, then the topic's entry, 0x2dd78/0x2ddf0) and ends on a black
  screen; "Новое исследование" and "Произвести" open the base's research
  and manufacture in the bases' palette. Tested here with a project made
  to end by hand.
- [ ] To check on the device: the month's end as the original's code runs
  it (gs_month.c): the countries' funding paid and changed by the points,
  pacts, the maintenance (LIGLOB.DAT), the monthly report and its lists,
  the end of the game after two bad months or two months of debt, the
  psionic training's gains, an alien base revealed. Also the retaliation
  once the research 57 is done (gs_ufo.c), and the month's end now taken
  before the day's, as the original does. Tested here on files made by
  hand.
- [ ] The month's maintenance: by the original's code a base's empty square
  passes the facility check (a signed byte against 0xFF) and costs the
  byte before FACIL.DAT (PRODUCT.DAT's last entry, 0x09: 80, i.e. 80000);
  kept so here, to be compared with the original's funds in DOSBox.
- [ ] The month's end: the bad months' flags are kept for the session, as
  the original keeps them.
- [ ] To check on the device: the game's end (gs_end.c, 0x22450): the
  council's window and the loss's pictures (a bad month, the last base
  lost, Cydonia lost), the win's pictures (Cydonia's second stage won):
  UFOINTRO/PICTn.LBM with their palettes and words, 2000 frames or a
  click each, the loss's and the win's music (8Ah, 8Bh); then the menu.
  Tested here with a MISSION2.DAT made by hand.
- [ ] To check on the device: Cydonia as the original's code goes there.
  The target's banner has "СИДОНИЯ" (0x3aa30) for an Avenger once "Cydonia
  or Bust" (RESEARCH.DAT topic 58) is researched. Clicking it, with
  soldiers or equipment aboard and no UFO followed, asks "Вы уверены..."
  (BACK12). Then the first stage (gs_battle.c, 0x35140): Mars (terrain
  9) of 5x5 blocks of 4 levels, the craft's blocks and block 10, the
  craft's units, "UFO" 14's crew of race 0; its briefing (BACK16) and
  TACTICAL. Back from it won: the second stage (0x35490): the base of
  6x6 blocks of 2 levels with block 15 as its control room, the
  survivors and what they carry read from MISSDAT/UNITPOS.DAT,
  UNIREF2.DAT and OBPOS2.DAT, "UFO" 15's crew of race 5; its briefing
  (BACK01) and TACTICAL again. Music 88h for both. Tested here on files
  made by hand (the survivors' files copied from the first stage's).
- [ ] To check on the device: the psionic training's screen after the
  monthly report (gs_month.c, 0x24446): the bases with laboratories, a
  base's soldiers (strength once known, skill/+gain, "ДА"/"НЕТ"), a click
  putting one in or out up to the base's places. Tested here on a save
  with a laboratory put in by hand.
- [ ] To check on the device: the sidebar's Funding ("Международные
  отношения", gs_funding): each country's funding this month and its last
  change, the dots, the total, as the original's code draws them (drawn
  at once, as there).
- [ ] To check on the device: the sidebar's Bases as the original's code
  draws it (gs_base.c): the 6x6 squares from BASEBITS.PCK (frames by
  shape, corridors, pictures, days left, hangars and their crafts), the
  name, zone and funds, the 8 small plans and the frame of the one shown,
  the 11 buttons, a facility's name under the mouse; another base by its
  plan, "ГЛОБУС" back.
- [ ] To check on the device: the base's information ("ИНФОРМАЦИЯ ПО
  БАЗЕ", gs_base.c, 0x1cf00): over BACK07 the name, the plans, soldiers,
  engineers and scientists free and all, quarters, stores, laboratories,
  workshops and hangars used and all, the defence and the radars, each
  number with its bar as the original's code draws them; another base by
  its plan, OK back.
- [ ] To check on the device: the information's "Месячные затраты"
  (gs_base.c, 0x284b0): over BACK13 with the 7th back palette, the
  crafts' rent (Skyrangers, Interceptors), the salaries (soldiers,
  engineers, scientists), the facilities' maintenance, the total and this
  month's income, as the original's code draws them; OK back.
- [ ] To check on the device: the original's list window (gs_ui_list,
  0x24c00) as its code draws it: the rows from the list's top, the row
  under the pointer lit (the window's colours 0xe0..0xef 10 down), the
  arrows (0x61e2c, 0x61ee2) scrolling one row and then on while held, the
  rows' +/- icons (0x61f98) pressed and repeating while held.
- [ ] To check on the device: the information's "Транспортировка" (incoming
  transfers, 0x1dbe0) and "Запасы" (the stores and their room, 0x211b0)
  lists, and the base's name typed over itself (0x3dfb0: big font, 14
  characters, blinking '*', Enter).
- [ ] To check on the device: the bases' "Закупка/Наём" (0x1c110):
  PURCHASE.DAT's available entries, their cost and the orders' total; the
  hangars, stores and quarters left and the money checked (the original's
  messages 1, 6, 9, 10); on OK the money and this month's expenditure,
  the crafts' rents (LEASE.DAT), each soldier hired (0x1cc20) and the
  orders on their way.
- [ ] To check on the device: the bases' "Продажа/Увольнение" (0x32830):
  free soldiers, crafts, stores, free scientists and engineers marked; on
  OK the money in, soldiers gone, crafts gone (their soldiers off, their
  load into the stores), the rest out of the base.
- [ ] To check on the device: the bases' "Транспортировка" (0x1e820): the
  base to send to (0x1fae0), then soldiers, crafts at the base with their
  soldiers, stores, free scientists and engineers and live aliens (with
  containment there) marked within the room there (the original's messages
  2, 4, 9, 14, 15); the cost (0x1ffe0: the distance's chord times 5 per 100
  of 25 a craft, 5 a person, 20 an item of class 6, 1 an item; soldiers
  counted as the original, by craft -2, never), its confirmation, then
  each on its way for the distance * 5 / 1000 + 6 hours; the list again
  for more.
- [ ] To check on the device: the bases' "Исследование" (gs_work.c,
  0x19140): the projects, their scientists and progress; "Новый проект"
  (the topics with their item in the stores or their live alien in
  containment), "Старт проекта", the project's hours set (half of
  RESEARCH.DAT's and up to as much again), the alien taken; the
  scientists' window (arrows within the free scientists and laboratories).
- [ ] To check on the device: the bases' "Производство" (gs_work.c,
  0x1a420): the manufacture, its engineers, done, total, cost and days/
  hours left; "Новая продукция" (the craft's hangar checked), its window
  (hours, cost, room, materials; the workshop room checked, the original's
  message 5), the engineers' and units' window (arrows; the hangars, the
  original's message 0), on OK for a new one the materials and one's cost
  paid; "Остановить производство".
- [ ] To check on the device: the bases' "Строить модули" (0x18460): the
  facilities available beside the base, the one picked's cost, days and
  maintenance, its square(s) chosen with the blinking frame (a hangar 2x2),
  next to a built one, the money (the original's messages 3, 6), the month's
  expenditure by the thousands' number as the original adds it.
- [ ] To check on the device: a facility clicked (0x206c0): dismantled when
  what it holds keeps its room (message 12) and the others stay reached
  from the lift (message 13, 0x20e30); the lift alone takes the base.
- [ ] To check on the device: the bases' "Солдаты" (gs_crew.c, 0x27670):
  the list, a soldier's details (0x27af0: badge, missions, kills, craft,
  recovery, psionic training, the ability bars), "<<"/">>", the armour
  window (0x3fea0) and the name typed by a click on it.
- [ ] To check on the device: the bases' "Снаряжать корабль" (0x3d970):
  the crafts, a craft's window (0x3e250: damage, fuel, pictures), its
  weapon pods (0x3f8c0: the old weapon and its ammunition, cannon rounds
  by 50, back), crew (0x3eac0), equipment (0x3f160: 80 items, HWPs within
  the room and their ammunition, the original's messages 9, 11, 16-18; an
  item off checks the room by the list's index as the original does) and
  the soldiers' armour (0x3fe50).
- [ ] To check on the device: a new base (0x17810, 0x1e0b0): 25000 and a
  free base needed, the banner with Cancel, a place on land, its cost by
  the zone (0x66718) and OK, the money and the month's expenditure, its
  name, its lift, then its bases' screen.
- [ ] A craft weapon fitted counts the original's rearming crafts
  (0x6d39e) only in its status; that counter is not kept.
- [ ] To check on the device: the sidebar's UFOpaedia (gs_ufoped.c,
  0x44250): the nine sections of UP.DAT's entries seen, each article as
  its kind's code draws it (crafts by the table 0x68832, craft weapons,
  HWPs, equipment with BIGOBS and its ammunition, facilities with
  BASEBITS, alien life forms, research, UFO components, UFOs with
  INTERWIN's picture), "<<"/">>" round the entries seen, each kind's
  PALETTES entry. Pictures are read from the files a piece at a time: no
  heap taken.
- [ ] The UFOpaedia: entry 16 (kind 2, link 100) lists as an empty row when
  seen, as the name table gives it; the original's name for it unchecked.
- [ ] To check on the device: the sidebar's Graphs (gs_graphs.c, 0x23ab0,
  0x25db0): GRAPHS.SPK's icons, the six graphs (ALIEN.DAT, XCOM.DAT,
  DIPLOM.DAT, LIGLOB.DAT and the score), the series turned on and off,
  the scale doubled to fit, the grid, the months and the year(s), the
  lines clipped as the original's. The series chosen and the graph are
  kept for the session, as the original keeps them.
- [ ] To check on the device: back from TACTICAL (`geoscape "1"`, gs_debrief.c)
  as the original's code takes a crash or landing site's battle:
  MISSION2.DAT, UNIPOS, UNIREF and OBPOSREF.DAT read; the soldiers' deaths,
  wounds, missions, kills and experience, the tanks and their ammunition
  back in the stores, the craft lost, the site gone, the items and the
  UFO's parts into the base, live aliens into containment (ASTORE.DAT) or
  dead without it ("Пришелец умирает..."), the debriefing and its score
  into XCOM.DAT, the promotions, the craft equipped again ("Не достаточно
  ..."). Tested here on files made by hand, not by TACTICAL.
- [ ] To check on the device: back from a base's defence as the
  original's code takes it (gs_basedef.c): the base lost ("База
  потеряна"), or held with the facilities TACTICAL marked destroyed gone,
  those cut off from the access lifts gone, the crafts, research and
  manufacture the base can no longer hold gone, the psionic training
  stopped without a psionic laboratory, the radars counted again; the
  aliens' knowledge of the base forgotten. Tested here on files made by
  hand, not by TACTICAL.
- [ ] Back from TACTICAL: the debriefing's dots are spaced by 2 pixels here, by the
  original's own kerning there. The promotions' rows from y 40 by 8 are
  OpenXcom's PromotionsState's (its list at 8,40, 8-pixel rows).
- [ ] To check on the device: the sound effects (gs_sound.c) as the
  original's driver plays them: `SOUND/SOUND2.CAT`'s samples (6-bit, at
  8010 Hz, the DSP's time constant 132) on 4 voices in turn, added (a silent
  voice 20h), effect 0 one of the samples 1..3 at random, the effects'
  numbers mapped by the original's table (0x68E73). Played: a window
  opened (0x24ae0), a button pressed (the buttons drawn since the last
  window, as 0x39280 keeps them for 0x394c0; none on the geoscape's own
  side buttons, as the original), an interception's shots, hits, the UFO's
  and the craft's ends, a base's defences firing, hitting and the UFO's
  end. On the emulated Sound Blaster as the native DOOM's
  `fx_native.c` drives it: an auto-initialized DMA ring of 4 KB in
  conventional memory, filled 512 bytes ahead from the polls, 140 times a
  second. `SOUND.CFG` decides as in the original (0x46bc3): the effects
  with its Sound Blaster (its port and DMA channel) or its UltraSound
  (played on the Sound Blaster at 220h, DMA 1: murm386 has no
  UltraSound), none with "none" or without the file; the music likewise
  (none with "none" or without the file).
- [ ] Sound: the `ADLIB.CAT` music on the OPL2 (gs_music.c) is unchecked on
  the device; `SOUND.CFG`'s Roland (`ROLAND.CAT`) is played as AdLib.
- [ ] Memory: an XIP build (paging firmware) needs the frame and the data
  outside the SRAM application heap; the current build is a PSRAM EZ image.
