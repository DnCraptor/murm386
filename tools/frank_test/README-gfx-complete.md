# Frank graphics: all nine modes

`gfx_full_smoke.c` (FKVIDEO.ELF) tests all advertised Frank geometries,
using the same application binary locally and on EXT HOST. Press a key
at each screen. Unavailable geometry or memory is reported as SKIP.
Success returns 42. On VGA256 with sufficient PSRAM and a digital output
supporting 800x600, all nine modes should open.

* 320x240x16: red, green, blue bars (in that order), gradient, 16-bit
  blit and affine. The app's buffer is BGR555, with red in bits 0..4.
* 640x480x8: indexed pattern and red/green/blue stripes on rows
  398..403; the final pixel is white. Local SRAM contains rows 0..343,
  with 64 cached rows at the end of VRAM. Core 1 prefetches remaining
  rows in bounded batches from the published PSRAM image outside the DMA IRQ. Cache misses
  are black, not stale rows or an IRQ-side PSRAM read.
* Existing 320x240x8 and six planar modes must remain functional.

Physical output limits: PIO HDMI uses RGB332 with the existing four
control-index remaps in BGR555 mode, and samples even horizontal pixels
for 640x480x8, like its VBE8 path. PIO VGA uses RGB222. HSTX digital
preserves BGR555 and all indexed pixels; HSTX analog uses its existing
PWM colour conversion. The existing HSTX analog 800x600 restriction
remains, including on SLAVE. Double buffering remains available only
for 320x240x8 when VRAM is sufficient. Other modes are single buffered.

EXT: rebuild HOST and SLAVE together. Uses the existing raw VRAM and
VBE RPCs. BGR555 is converted to RGB565 when publishing; the new SLAVE
scanout recognizes 320x240x16 and doubles both axes. Planar 800x600
uses VBE 4bpp. All supported physical surfaces fit in SLAVE SRAM.

Host tests (a Pico host stub defining time_us_32 and the built-in font
extern is needed for the gfx tests): gfx_host_test.c,
gfx_ext_host_test.c (compile with MURM_EXT_HOST), scanout_host_test.c.
The latter checks the actual SRAM cache helpers and all 32768 colour
conversions. These are not tests of video timing or an ARM firmware link.
