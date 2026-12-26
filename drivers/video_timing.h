#pragma once

/* PC physical scanout rows, independent of guest VGA/VBE memory formats.
 * 42 MHz VGA and 33.6 MHz PIO digital timing derived from murr
 * drivers/video/frank_video_modes.c, d9919c32 (Mikhail Matveev, MIT).
 * Preserve the existing +/+ 800x600 PIO sync templates; the digital
 * reduced-blanking row uses 625 lines with independent DMA slot parity.
 * X macros keep the catalogue in compile-time constants. Standalone HSTX
 * also uses the shared 42 MHz VGA timing row.
 * Arguments: pixel Hz, width, height, hfp, hs, hbp, vfp, vs, vbp,
 * positive sync, HSTX clock divider (0 for PIO-only rows).
 */
#define MURM_TIMING_640_HSTX(X) X(25200000u, 640, 480, 16, 96, 48, 10, 2, 33, 0, 4)
#define MURM_TIMING_800_72(X) X(50400000u, 800, 600, 56, 120, 64, 37, 6, 23, 1, 2)
#define MURM_TIMING_800_60_HSTX(X) X(50400000u, 800, 600, 40, 128, 376, 1, 4, 20, 1, 2)
#define MURM_TIMING_800_60_VESA(X) X(40000000u, 800, 600, 40, 128, 88, 1, 4, 23, 1, 0)
/* Shared PIO and HSTX VGA row: clk_hstx = 504/4 MHz, three cycles/pixel. */
#define MURM_TIMING_800_60_VGA(X) X(42000000u, 800, 600, 48, 154, 106, 1, 4, 23, 1, 4)
#define MURM_TIMING_800_60_DVI(X) X(33600000u, 800, 600, 8, 48, 40, 1, 4, 20, 1, 0)
/* Hercules. HDMI, PIO and HSTX: the clock and the totals of 640x480, with the
 * blanking cut to 80 pixels, so neither the divider nor the audio changes. */
#define MURM_TIMING_720_HDMI(X) X(25200000u, 720, 480, 8, 48, 24, 10, 2, 33, 0, 4)
/* VGA, PIO and HSTX: 720 of 900 pixels, the same part of the line as 640 of
 * 800. An even number of lines, for the two buffers of the PIO output.
 * HSTX: clk_hstx = 504/3 MHz, six cycles/pixel. */
#define MURM_TIMING_720_VGA(X) X(28000000u, 720, 480, 20, 108, 52, 10, 2, 32, 0, 3)

#define MURM_TIMING_PCLK(p, w, h, fp, hs, bp, vf, vs, vb, pos, div) (p)
#define MURM_TIMING_HTOTAL(p, w, h, fp, hs, bp, vf, vs, vb, pos, div) ((w) + (fp) + (hs) + (bp))
#define MURM_TIMING_VTOTAL(p, w, h, fp, hs, bp, vf, vs, vb, pos, div) ((h) + (vf) + (vs) + (vb))
#define MURM_TIMING_ACTIVE_X(p, w, h, fp, hs, bp, vf, vs, vb, pos, div) ((hs) + (bp))
