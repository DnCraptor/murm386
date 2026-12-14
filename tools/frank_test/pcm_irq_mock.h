/* Include after the real PCM implementation. Simulate a core-local user IRQ
 * which cannot recurse, but whose callback can be preempted by the mixer. */
#ifndef PCM_IRQ_MOCK_H
#define PCM_IRQ_MOCK_H
#include <assert.h>
#include <stdlib.h>
static bool mock_irq_claimed,mock_irq_enabled,mock_irq_pending,mock_irq_running;
static bool mock_irq_unavailable,mock_irq_stalled,mock_psram_fail;
static unsigned mock_psram_live;
static uint8_t mock_irq_priority=0x80;
static void (*mock_irq_handler)(void);
int user_irq_claim_unused(bool required)
{
    assert(!required);if(mock_irq_claimed||mock_irq_unavailable)return -1;
    mock_irq_claimed=true;return 46;
}
void user_irq_unclaim(unsigned n){assert(n==46&&mock_irq_claimed&&!mock_irq_enabled&&!mock_irq_handler&&!mock_irq_pending);mock_irq_claimed=false;}
void irq_set_enabled(unsigned n,bool on)
{
    assert(n==46&&mock_irq_claimed);
    /* Pico SDK 2.3.1 irq_set_mask_n_enabled_internal clears NVIC pending
     * before enabling an IRQ, including the RP2350 upper IRQ bank. */
    if(on)mock_irq_pending=false;
    mock_irq_enabled=on;
}
void irq_set_pending(unsigned n){assert(n==46&&mock_irq_claimed);mock_irq_pending=true;}
void irq_clear(unsigned n){assert(n==46);mock_irq_pending=false;}
void irq_set_exclusive_handler(unsigned n,void (*h)(void)){assert(n==46&&mock_irq_claimed&&!mock_irq_handler);mock_irq_handler=h;}
void irq_remove_handler(unsigned n,void (*h)(void)){assert(n==46&&!mock_irq_enabled&&!mock_irq_running&&mock_irq_handler==h);mock_irq_handler=NULL;}
uint8_t irq_get_priority(unsigned n){assert(n==46);return mock_irq_priority;}
void irq_set_priority(unsigned n,uint8_t p){assert(n==46);mock_irq_priority=p;}
void *arm_native_app_psram_alloc(size_t n){if(mock_psram_fail)return NULL;void *p=malloc(n);assert(p);++mock_psram_live;return p;}
void arm_native_app_free(void *p){assert(p&&mock_psram_live&&!mock_irq_running);--mock_psram_live;free(p);}
static void mock_user_irq(void)
{
    if(!mock_irq_enabled||!mock_irq_pending||mock_irq_running||mock_irq_stalled)return;
    assert(mock_irq_handler&&mock_irq_priority==PICO_LOWEST_IRQ_PRIORITY);
    mock_irq_pending=false;mock_irq_running=true;mock_irq_handler();mock_irq_running=false;
}
#endif
