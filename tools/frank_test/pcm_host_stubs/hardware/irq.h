/* Mock declarations for pcm_host_test and pmapp_audio_irq_test only. */
#ifndef PCM_TEST_IRQ_H
#define PCM_TEST_IRQ_H
#include <stdbool.h>
#include <stdint.h>
#define PICO_LOWEST_IRQ_PRIORITY 0xffu
int user_irq_claim_unused(bool required);
void user_irq_unclaim(unsigned irq);
void irq_set_enabled(unsigned irq,bool on);
void irq_set_pending(unsigned irq);
void irq_clear(unsigned irq);
void irq_set_exclusive_handler(unsigned irq,void (*handler)(void));
void irq_remove_handler(unsigned irq,void (*handler)(void));
uint8_t irq_get_priority(unsigned irq);
void irq_set_priority(unsigned irq,uint8_t prio);
#endif
