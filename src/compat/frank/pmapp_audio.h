#ifndef MURM386_PMAPP_AUDIO_H
#define MURM386_PMAPP_AUDIO_H
#include <stdint.h>
/* Core0 only. The periodic TSR0 IRQ requests work, a low-priority user IRQ
 * calls APP code, and the existing mixer only consumes published SRAM PCM. */
int frank_pcm_app_start(void (*fill)(int16_t *,uint32_t));
void frank_pcm_app_stop(void);
void frank_pcm_app_lock(void);
void frank_pcm_app_unlock(void);
void frank_pcm_app_tick(void);
#endif
