# Frank graphics stage 4b3 — local packed modes

Adds 640x480x1, x2 and x4 to the local VGA256 backend. The ABI framebuffer
is packed MSB-first with pitch 80, 160 or 320 bytes. A process-owned PSRAM
buffer and last-published copy are allocated only while the mode is open.
The physical VGA scanout uses the existing mode 12h layout (150 KiB of VRAM,
four bytes per eight pixels). Changed rows are converted, using identity
AC mapping for palette indices. The original VRAM is saved and restored.
No changes to DMA, HSTX, VGA, HDMI scanout or EXT protocol.

Cooperative publication at most once per 16667 us after the last publish;
explicit flip/vsync publishes immediately. No guarantee of 60 fps or
tear-free publication; applications must call firmware service. `pace()`
services the normal interval. A second physical 150 KiB page does not fit
in 256 KiB, so `double()` returns NULL for these modes. Local 320x240x8
continues to use direct VRAM and its original page-flip path. EXT HOST
continues to support only 320x240x8. 800x600 and 16-bit modes are deferred.

FKPACK.ELF shows three screens in sequence. Each contains a raw packed
pattern, colored bars, lines, circle and text; press a key to advance.
The final message is `Frank packed gfx OK` (exit 42). On VGA128 the mode
is not available. Use VGA256 and working QSPI PSRAM for UAT.

Host tests use the existing gfx_host_test.c and gfx_ext_host_test.c build
commands. The local test exhaustively checks each possible source byte at
each position against an independent plane decoder, checks packed API
operations/raster transforms, direct publication and restored VRAM. It
mocks BIOS and frame timing, not the physical scanout.
