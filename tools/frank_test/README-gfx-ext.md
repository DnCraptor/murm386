# Frank graphics stage 4b2: EXT HOST

Uses the existing 320x240x8 Mode X scanout on SLAVE. No RPC protocol or
SLAVE firmware changes. HOST allocates a drawing buffer, last published
image and original remote VRAM backup in the native process PSRAM heap
(225 KiB per page; 450 KiB for double buffering; allocation overhead extra).
The local text mirror is never exposed or written by the raw graphics path.

In single-buffer mode cooperative service (arm_elf_yield, fk_gfx_pace)
checks changed rows at most once per 16667 us after the preceding publish.
Explicit vsync or flip publishes immediately. Programs that never call
firmware service cannot display new direct writes until they do. Single
buffer updates may tear; double buffering sends only the selected hidden
page at flip and changes CRTC start only after its queued writes. Existing
SLAVE input-status RPC is used to observe the next complete blank interval.
`fk_frame_count` still reports the HOST physical frame counter, not a
remote count. Throughput depends on EXT transport; no 60 fps guarantee.

Run FKEXT.ELF on HOST with compatible SLAVE and PSRAM. First key: white
bar (sparse auto-publish); second: page 1 prepared while page 0 stays shown
for one second, then flip. Third: flip back with a yellow line; fourth:
restore DOS screen, print full/sparse flip durations, return 42. `a` tests
implicit cleanup; `l` tests local VGA256. The old FKRAS.ELF also works;
old FKGFX.ELF rejects psram=1 by design, use FKEXT for HOST instead.

`gfx_ext_host_test.c`: use the same stubs and cc options as README-gfx.md,
add -DMURM_EXT_HOST=1 and -lm. It mocks BIOS, timing and raw VRAM RPC;
not actual transport, core1 or SLAVE scanout. Test local gfx_host_test.c
without MURM_EXT_HOST as before.
