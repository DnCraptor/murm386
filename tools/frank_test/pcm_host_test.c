/* Host test includes the actual implementation, not a second resampler.
 * Compile with PICO_RP2350=1, SOUND_FREQUENCY=44100 and Pico time stub. */
#include <assert.h>
#include <stdio.h>
#include "../../src/compat/frank/pcm.c"
#include "pcm_irq_mock.h"
struct SB16State { SB16Timeline timeline; };
static SB16State device;
SB16Timeline *sb16_frank_timeline(SB16State *s){return s ? &s->timeline : NULL;}
static bool stopped, terminate;
static uint32_t now, emitted;
static int last_l,last_r;
static short trace[200000][2];
uint32_t time_us_32(void){return now;}
bool terminate_requested(void){return terminate;}
uint32_t arm_elf_yield(void){
    now+=23;
    if (!stopped){
        unsigned old=tail;
        int l=0,r=0;frank_pcm_mix(&device,&l,&r);
        if (old!=tail && tail-old==1u){
            assert(emitted<sizeof trace/sizeof trace[0]);
            trace[emitted][0]=l;trace[emitted][1]=r;++emitted;
        }
        last_l=l;last_r=r;
    }
    frank_pcm_app_tick();mock_user_irq();
    return now;
}
static int nested(void *arg){(void)arg;assert(fk_audio_open(44100)==-1);fk_audio_volume(0);return 7;}
static int rate_test(void *arg){
    unsigned rate=*(unsigned*)arg;
    short data[1000][2];
    for(unsigned i=0;i<1000;i++){data[i][0]=(short)((int)i*13-10000);data[i][1]=(short)(10000-(int)i*7);}
    emitted=0;
    assert(fk_audio_open(rate)==0);
    unsigned free0=fk_audio_free();
    assert(free0==PCM_FRAMES*rate/PCM_RATE);
    for(unsigned i=0;i<1000;){unsigned n=17;if(n>1000-i)n=1000-i;assert(fk_audio_write(data[i],n)==n);i+=n;}
    fk_audio_close();assert(fk_audio_free()==0);assert(wait_room(PCM_FRAMES));
    assert(emitted==((uint64_t)1000*PCM_RATE+rate-1u)/rate);
    for(unsigned k=0;k<emitted;k++){
        unsigned i=(uint64_t)k*rate/PCM_RATE;
        assert(trace[k][0]==data[i][0]&&trace[k][1]==data[i][1]);
    }
    return 42;
}
static int misc_test(void *arg){
    (void)arg;short lr[]={-30000,20000};
    assert(fk_audio_open(999)==-1&&fk_audio_open(96001)==-1);
    assert(fk_audio_open(44100)==0);
    fk_audio_volume(50);assert(frank_pcm_run(&device,nested,NULL)==7);
    assert(fk_audio_write(lr,1)==1);arm_elf_yield();assert(last_l==-15000&&last_r==10000);
    unsigned old=emitted;fk_beep(440,10);assert(emitted-old==441&&head==tail);
    assert(active->open&&active->rate==44100&&active->gain==128);
    fk_audio_volume(150);assert(fk_audio_write(lr,1)==1);arm_elf_yield();assert(last_l==-30000&&last_r==20000);
    return 42;
}
static int stalled_test(void *arg){(void)arg;short s[2]={1,2};
    assert(fk_audio_open(1000)==0);stopped=true;
    unsigned n=fk_audio_free();for(unsigned i=0;i<n;i++)assert(fk_audio_write(s,1)==1);
    assert(fk_audio_free()==0);assert(fk_audio_write(s,1)==0);return 9;
}
static int terminate_test(void *arg){(void)arg;short s[2]={1,2};assert(!fk_audio_open(44100));assert(fk_audio_write(s,1)==1);terminate=true;return 3;}
static int lease_test(void *arg){
    (void)arg;
    SB16Timeline *t=&device.timeline;
    assert(fk_audio_open(44100)==0);
    assert(sb16_tl_lease(t)==SB16_TL_OWNED);
    short lr[2]={1234,-5678};
    unsigned pos=head&PCM_MASK;
    assert(fk_audio_write(lr,1)==1);
    uint32_t sample=t->pcm[pos];
    uint32_t old_head=t->head;
    sb16_tl_event(t,now+100000,0x12345678u);
    assert(t->head==old_head&&t->pcm[pos]==sample&&t->dac==0x12345678u);
    arm_elf_yield();assert(last_l==1234&&last_r==-5678);
    return 42;
}
static int open_stalled(void *arg){(void)arg;assert(fk_audio_open(44100)==-1);return 42;}
int main(void){
    unsigned rates[]={1000,8000,11025,22050,32000,44100,48000,96000};
    head=tail=UINT32_MAX-100u;
    for(unsigned i=0;i<sizeof rates/sizeof rates[0];i++)assert(frank_pcm_run(&device,rate_test,&rates[i])==42&&head==tail&&!owner&&!active);
    assert(frank_pcm_run(&device,misc_test,NULL)==42);
    assert(frank_pcm_run(&device,stalled_test,NULL)==9&&!owner);
    assert(sb16_tl_lease(&device.timeline)==SB16_TL_RELEASE);
    stopped=false;int l=10,r=20;frank_pcm_mix(&device,&l,&r);
    assert(l==10&&r==20&&sb16_tl_lease(&device.timeline)==SB16_TL_FREE);
    assert(frank_pcm_run(&device,terminate_test,NULL)==3);terminate=false;
    frank_pcm_mix(&device,&l,&r);
    assert(l==10&&r==20&&sb16_tl_lease(&device.timeline)==SB16_TL_FREE);
    assert(frank_pcm_run(&device,misc_test,NULL)==42);
    arm_elf_yield();
    assert(sb16_tl_lease(&device.timeline)==SB16_TL_FREE);
    sb16_tl_start(&device.timeline,now);
    sb16_tl_event(&device.timeline,now+100,0x11112222u);
    assert(device.timeline.head>0);
    assert(frank_pcm_run(&device,lease_test,NULL)==42);
    arm_elf_yield();
    assert(sb16_tl_lease(&device.timeline)==SB16_TL_FREE);
    assert(!sb16_tl_started(&device.timeline)&&device.timeline.head==0&&device.timeline.read==0);
    assert(device.timeline.dac==0x12345678u);
    sb16_tl_start(&device.timeline,now);
    sb16_tl_render_before(&device.timeline,now+100);
    assert(device.timeline.head>0&&device.timeline.pcm[0]==0x12345678u);
    stopped=true;
    assert(frank_pcm_run(&device,open_stalled,NULL)==42);
    assert(sb16_tl_lease(&device.timeline)==SB16_TL_RELEASE);
    stopped=false;arm_elf_yield();
    assert(sb16_tl_lease(&device.timeline)==SB16_TL_FREE);
    assert(frank_pcm_run(&device,misc_test,NULL)==42);
    assert(frank_pcm_lookup("fk_audio_write")&&frank_pcm_lookup("fk_beep")&&!frank_pcm_lookup("unknown"));
    puts("PCM rate, stereo, volume, wrap, nesting, beep, stall, cancellation and shared lease OK");
}
