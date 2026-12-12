#ifndef MURM386_FRANK_PCM_H
#define MURM386_FRANK_PCM_H
#include <stdint.h>
#include <pico.h>
#include "../../sb16.h"

uintptr_t frank_pcm_lookup(const char *name);
int frank_pcm_run(SB16State *sb16, int (*body)(void *), void *opaque);
#if defined(PICO_RP2350) && PICO_RP2350
/* The existing mixer is the sole consumer. Never call from another context. */
void frank_pcm_mix(SB16State *sb16, int *left, int *right);
#endif
#endif
