# Frank input stage 3a

`input_smoke.c` uses the published Frank `fk.h` layout and imports. Build
it using frank-dev `tools/fkcc -O2 -o FKINPUT.ELF input_smoke.c` or an ARM
Cortex-M33 Thumb2 softfp ET_REL build (no final static link). Start the
program, press a key, then test presses/releases, arrows, F1..F12, Shift,
Ctrl, Alt, mouse movement/wheel/buttons and pad buttons. ESC exits with
42; Ctrl+C/Break requests cooperative exit with 43. DOS Ctrl+Break
handling remains intact and may terminate the application itself.

The raw queue is independent from the BIOS ring; polling raw events
services the guest IRQ path but doesn't consume cooked keys. On normal
exit from a raw-event client, flush unread BIOS keys to prevent game
input reaching the shell. The cooked API uses the BIOS ring and current
BIOS modifiers (function-key variants and Ctrl/Alt letters encode their
modifiers). It does not yet implement Frank's Russian/Unicode layout.
Mouse input follows the configured mouse source, scale and Y inversion.
Pad input follows the enabled NES/USB joystick sources; USB exposes all
canonical buttons already decoded by usbgamepad.c. It does not modify
DOS gameport behavior. The raw queue retains 64 most recent events.

Host tests link the real input.c with a mocked BIOS/input backend. Use
PICO_RP2350=1, NESPAD_GPIO_CLK and USB_HID_ENABLED in the board stub,
and the production nespad.h and usbgamepad.h declarations.
