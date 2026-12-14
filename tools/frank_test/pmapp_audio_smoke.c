/* Standalone PicoMite APP UAT: no CRT. The busy interval calls micros(),
 * which is a raw clock read in murm386, not a cooperative yield. */
#include "../../src/compat/frank/pmapp_abi.h"
static volatile unsigned fills=1, channel=1;
static void fill(int16_t *p,uint32_t n)
{
    unsigned c=channel;
    for(uint32_t i=0;i<n;++i){
        int16_t a=(i&64u)?5000:-5000;
        p[2*i]=c&1u?a:0;p[2*i+1]=c&2u?a:0;
    }
    ++fills;
}
static void spin(const struct pmapp_services *v,uint64_t us)
{
    uint64_t start=v->micros();while(v->micros()-start<us){}
}
__attribute__((section(".text.entry")))
int app_start(pmapp_start *s)
{
    const struct pmapp_services *v=s->svc;
    v->con_puts("APP audio IRQ: left, right, stereo, stop.\r\n");
    fills=0;channel=1;
    if(v->audio_start(fill)!=44100)return 11;
    if(fills<2)return 12;
    unsigned old=fills;spin(v,700000);
    if(fills-old<20u)return 13;
    v->audio_lock();old=fills;channel=2;spin(v,100000);
    if(fills!=old)return 14;
    v->audio_unlock();spin(v,700000);
    if(fills-old<20u)return 15;
    v->audio_lock();channel=3;v->audio_unlock();spin(v,700000);
    v->audio_stop();old=fills;spin(v,100000);
    if(fills!=old)return 16;
    if(v->audio_start(fill)!=44100)return 17;
    old=fills;spin(v,300000);
    if(fills-old<8u)return 18;
    v->con_puts("APP audio IRQ: PASS (return 42, automatic stop).\r\n");
    return 42; /* intentionally leave callback running to test runtime stop */
}
