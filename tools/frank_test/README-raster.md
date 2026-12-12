# Frank graphics stage 4b1: raster operations

Adds all five raster effects from frank-dev fk.h to the existing local
320x240x8 Mode X backend. Source data must be in a separate image (not an
in-place transform of the drawing framebuffer). WARPH may select source
rows outside the screen height: the caller must provide those rows.
No additional framebuffer or persistent RAM. WARPV uses 640 bytes on the
native application's stack. ROTOZOOM uses the firmware's sin/cos.

Run FKRAS.ELF: five screens, press a key after each. WARPH bends rows,
WARPV bends columns, AFFINE shears/wraps, ROTOZOOM rotates by 90 degrees,
SPAN shows a diamond window. Expect `Frank raster OK`, return code 42.

Host regression: same as README-gfx.md, add `-lm` at the end of the cc
command. Tests cover negative offsets, transparency, padded source rows,
wrap, clipped spans, 90-degree pivot, extreme fixed-point coefficients,
invalid pitches, and the existing graphics lifecycle.
