# EXT coprocessor — SVGA

This is separate from the existing Frank Core 2 `slave/` project.

The role values are currently set explicitly near the top of the root
`CMakeLists.txt`; edit those values for each build. Use separate build
directories (BOARD is cached). Set CPU_SPEED=504 for the current EXT bench.

| Role | HOST | SLAVE | EXT_LINK_TEST | BOARD | Status at r21 |
| --- | --- | --- | --- | --- | --- | --- |
| Standalone emulator | OFF | OFF | OFF | selected board | existing |
| EXT benchmark HOST | ON | OFF | ON | M1 | tested |
| Emulator EXT HOST | ON | OFF | OFF | M1 | role define only; not integrated |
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
The emulator HOST still uses its local VGA device; the remote adapter is
not yet wired into the x86 execution path.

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

Integration checklist (not implemented at r21):

- [ ] Link ext_sio/ext_wire into the ordinary HOST executable and generate
  the PIO header. Extract a production client from the benchmark:
  discovery, HELLO/READY, BUILD/GET_INFO, qualification, transaction IDs,
  response validation and recovery. Do not execute benchmark drawing.
- [ ] Reserve EXT PIO0 SM0/1 and instruction memory. M1 PS/2 currently
  uses PIO0; M1 local VGA/HDMI uses PIO1. Check all PIO and DMA users,
  including SPI PSRAM, SD and audio, before enabling the link.
- [ ] Prevent peripheral initialization or runtime reconfiguration on EXT
  pins: GP14/15/16/17 forward and GP22/26/27/28 return. M1 PS/2 mouse
  (14/15), NES (14/15/16), I2S (26/27/28), PWM (26/27), beeper (28)
  and hardware AY via I2S pins conflict. First UAT may use USB HID and
  silent audio output; retain guest device semantics. Do not drive a
  return pin while connected. Physical PS/2 keyboard uses GP0/1 but
  needs a compatible PIO allocation or must be disabled for first UAT.
- [ ] Route guest VGA port reads/writes (including status/attribute flip-flop,
  DAC and ordered word I/O), VBE 1CE/1CF and A0000-BFFFF memory accesses
  through a single remote device backend. The existing service supports
  aperture offsets, byte blocks, 16/32-bit writes. Keep planar latch and
  side-effect ordering. Serialize all transactions on one HOST owner;
  no blocking transport calls from IRQ handlers.
- [ ] Audit bypasses: src/pc.c PCI linear VRAM BAR, iomem_write_string_ptr,
  pc_guest_video_copy, direct guest-memory/JIT/HLE and native BIOS paths.
  Do not advertise a remotely unsupported LFB. Do not return a local VRAM
  pointer as a remote span. Preserve partial-transfer/failure semantics;
  block transfers must split at the existing RPC limit and legal boundaries.
- [ ] Resolve local VGA state ownership, reset and video profile reporting.
  SLAVE owns guest-visible VGA registers, VRAM, latch and retrace; local
  scanout must not be mistaken for the remote display. Keep gfx_buffer
  allocations until OSD, scratch, paging and stack users are audited.
- [ ] Decide first-boot UI path explicitly. The current Disk Manager,
  settings and OSD draw into local gfx_buffer and save/restore local
  video state. Remote guest VGA RPC alone does not display those screens.
  A local service monitor is an option only with a proven resource plan;
  otherwise provide remote UI support or a documented headless boot path.
- [ ] Handle idle/paused emulator, periodic keepalive and independent resets.
  A reconnected transport does not restore VGA state after SLAVE reset.
  Define a safe resynchronization/reset policy before resuming x86; never
  blindly replay an uncertain write or a read with side effects.
- [ ] UAT: start in text mode, boot BIOS/DOS, verify keyboard, mode 13h,
  palette and planar operations, then REP/string/JIT and VBE banked access.
  Test OSD/boot path and independent HOST/SLAVE restarts. Only after
  correctness, benchmark actual guest video traffic.

## TODO: deferred performance work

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
