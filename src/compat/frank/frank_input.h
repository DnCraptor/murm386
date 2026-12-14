#ifndef MURM386_FRANK_INPUT_H
#define MURM386_FRANK_INPUT_H

#include <stdint.h>

uintptr_t frank_input_lookup(const char *name);
int frank_input_run(int (*body)(void *), void *opaque);

/* Core0 input taps. These must never consume or modify guest input. */
void frank_input_key(int down, int linux_keycode);
void frank_input_mouse(int dx, int dy, int wheel, int buttons);

/* PicoMite APP input services, using the same core0 input context. */
int frank_input_app_keys_raw(uint8_t report[8]);
int frank_input_app_keys_held(int keys[7]);
int frank_input_app_gamepad(int n,int *lx,int *ly);
int frank_input_app_gamepad_axes(int n,int v[6]);

/* Same BIOS ring as INT 16h; no synthetic interrupt frame is needed. */
int frank_bios_key_poll(uint16_t *ax, uint8_t *flags);
void frank_bios_key_flush(void);

#endif
