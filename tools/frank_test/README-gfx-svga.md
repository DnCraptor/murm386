# Frank graphics stage 4b4 — local SVGA packed modes

Extends local packed-to-planar staging to 800x600x1/2/4. The ABI pitch
is 100/200/400 bytes. The physical scanout is the existing 800x600
planar renderer (kind 9), with 100 four-byte plane words per row and
240000 bytes of VGA VRAM. It is detected by CRTC geometry without
activating DISPI. The physical refresh follows the existing SVGA setting.
HSTX analog VGA is rejected by the existing VBE mode availability check.
VGA256 and QSPI PSRAM are required. EXT HOST remains 320x240x8 only.

Process-owned packed buffers, last-published copies and the physical VRAM
backup are allocated only while the graphics mode is open. No extra
framebuffer in SRAM. Double buffering is unavailable in these modes.
Direct writes become visible through cooperative service, or explicitly
through flip/vsync. Tearing is possible. No scanout code is changed.

FKSVGA.ELF shows three modes in sequence. Verify the white border reaches
all four edges, the asymmetric raw pixel pattern is correct, the text and
palette are correct, and the text screen returns after each mode. Press
any key to advance. Expected final message: `Frank SVGA packed gfx OK`,
exit code 42. Test with a display supporting the configured SVGA refresh.

The existing gfx_host_test.c runs all six packed modes, checks every
pixel against an independent plane decoder, tests insufficient VRAM,
allocation and enter failure, timeout and restoration. The EXT mock
regression remains unchanged apart from the new backend signature.
These tests do not exercise the real BIOS/scanout or timing transition.
