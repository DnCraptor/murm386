/* Test the actual PCM lease and APP producer; no cooperative yield is used
 * during steady playback. The host models IRQ order, not real ARM timing. */
#include <assert.h>
#include <stdio.h>
#include "../../src/compat/frank/pcm.c"
#include "pcm_irq_mock.h"
struct SB16State { SB16Timeline timeline; };
static SB16State device;
SB16Timeline *sb16_frank_timeline(SB16State *s){return s ? &s->timeline : NULL;}
static uint32_t now,callbacks,emitted,underruns;
static bool terminated,stopped,verify_audio;
uint32_t time_us_32(void){return now;}
bool terminate_requested(void){return terminated;}
static int16_t sample(unsigned i){return (int16_t)((i%30000u)+1u);}
static void periodic(void)
{
    now+=23;
    if(!stopped){
        unsigned old=tail;int l=0,r=0;
        frank_pcm_mix(&device,&l,&r);
        if(tail-old==1u){
            if(verify_audio){assert(l==sample(emitted)&&r==-sample(emitted));++emitted;}
        }else if(verify_audio)++underruns;
    }
    frank_pcm_app_tick();mock_user_irq();
}
uint32_t arm_elf_yield(void){periodic();return now;}
static void fill(int16_t *p,uint32_t n)
{
    assert(mock_irq_running&&n==1024);
    unsigned base=callbacks++*n;
    for(unsigned i=0;i<n;++i){p[2*i]=sample(base+i);p[2*i+1]=-sample(base+i);}
    /* A timer/mixer IRQ can interrupt the APP producer without running it
     * recursively or exposing a half-published FIFO block. */
    if(verify_audio){for(unsigned i=0;i<8;++i)periodic();}
}
static void clean(void)
{
    assert(!app_stream&&!owner&&!mock_irq_claimed&&!mock_irq_enabled&&!mock_irq_pending&&!mock_psram_live&&mock_irq_priority==0x80);
    periodic();assert(sb16_tl_lease(&device.timeline)==SB16_TL_FREE);
}
static int nested(void *p){(void)p;assert(frank_pcm_app_start(fill)==-2);frank_pcm_app_stop();return 7;}
static int normal(void *p)
{
    (void)p;callbacks=emitted=underruns=0;
    assert(frank_pcm_app_start(fill)==44100&&callbacks==2);
    assert(frank_pcm_app_start(fill)==-2&&fk_audio_open(44100)==-1);
    assert(mock_irq_claimed&&mock_psram_live==1&&room()==0);
    assert(frank_pcm_run(&device,nested,NULL)==7&&app_stream==active);
    verify_audio=true;
    for(unsigned i=0;i<16000;++i)periodic(); /* not arm_elf_yield */
    assert(callbacks>=16&&emitted>=16000&&!underruns);
    verify_audio=false;
    frank_pcm_app_lock();unsigned c=callbacks;
    for(unsigned i=0;i<4000;++i)periodic();
    assert(callbacks==c&&room()==PCM_FRAMES&&!mock_irq_pending);
    frank_pcm_app_unlock();periodic();assert(callbacks==c+1&&room()==0);
    mock_irq_stalled=true;
    for(unsigned i=0;i<APP_REFILL_THRESHOLD+1;++i)periodic();
    assert(mock_irq_pending);c=callbacks;
    frank_pcm_app_stop();frank_pcm_app_stop();mock_irq_stalled=false;
    for(unsigned i=0;i<2000;++i)periodic();
    assert(callbacks==c);
    clean();return 42;
}
static int failed(void *p)
{
    (void)p;assert(frank_pcm_app_start(NULL)==-1);
    mock_irq_unavailable=true;assert(frank_pcm_app_start(fill)==-3);mock_irq_unavailable=false;clean();
    mock_psram_fail=true;assert(frank_pcm_app_start(fill)==-3);mock_psram_fail=false;clean();
    stopped=true;assert(frank_pcm_app_start(fill)==-1);stopped=false;clean();
    mock_irq_stalled=true;assert(frank_pcm_app_start(fill)==-1);mock_irq_stalled=false;clean();
    return 42;
}
static int implicit_stop(void *p)
{
    (void)p;callbacks=0;assert(frank_pcm_app_start(fill)==44100);terminated=true;
    for(unsigned i=0;i<3000;++i)periodic();
    assert(callbacks==2);
    return 43;
}
int main(void)
{
    head=tail=UINT32_MAX-100;
    assert(frank_pcm_run(&device,failed,NULL)==42);clean();
    assert(frank_pcm_run(&device,normal,NULL)==42);clean();
    assert(frank_pcm_run(&device,implicit_stop,NULL)==43);terminated=false;clean();
    assert(frank_pcm_run(&device,normal,NULL)==42);clean();
    puts("APP audio: IRQ refill, stereo, lock, timeout, stop and restart OK");
}
