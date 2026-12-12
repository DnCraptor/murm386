/* Frank PCM ABI, following frank-dev fk.h (Mikhail Matveev <xtreme@rh1.tech>).
 * Independent implementation for the existing murm386 44.1 kHz mixer.
 * Core0 owns the producer, core1 (or the configured mixer timer) the consumer.
 * No application/PSRAM pointer is ever dereferenced by the audio interrupt. */
#include "frank_pcm.h"
#if defined(PICO_RP2350) && PICO_RP2350
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <pico/time.h>
#include "../../sb16_timeline.h"

extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);

#define PCM_RATE 44100u
#define PCM_FRAMES SB16_TL_CAP
#define PCM_MASK (PCM_FRAMES-1u)
#define PCM_STALL_US 250000u
_Static_assert(sizeof(short)==2, "Frank audio ABI");
_Static_assert(SOUND_FREQUENCY==PCM_RATE, "Frank mixer rate");

/* Reuse the SB16Timeline physical storage, with independent FIFO
 * positions. Only the consumer writes tail while a lease is owned. */
static uint32_t head, tail, cancel_pending;
typedef struct {
    unsigned rate, phase, gain;
    bool open;
    SB16Timeline *timeline;
} FrankPCM;
static FrankPCM *active, *owner;

static unsigned room(void)
{
    return PCM_FRAMES-(__atomic_load_n(&head,__ATOMIC_RELAXED)-
                       __atomic_load_n(&tail,__ATOMIC_ACQUIRE));
}

void __not_in_flash_func(frank_pcm_mix)(SB16State *sb16,int *left,int *right)
{
    SB16Timeline *tline=sb16_frank_timeline(sb16);
    uint32_t *pcm=tline ? sb16_tl_frank_poll(tline) : NULL;
    if (!pcm) return;
    unsigned t=__atomic_load_n(&tail,__ATOMIC_RELAXED);
    unsigned h=__atomic_load_n(&head,__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&cancel_pending,__ATOMIC_ACQUIRE)) {
        /* Producer publishes no more frames until cancellation is acknowledged. */
        h=__atomic_load_n(&head,__ATOMIC_ACQUIRE);
        __atomic_store_n(&tail,h,__ATOMIC_RELEASE);
        __atomic_store_n(&cancel_pending,0u,__ATOMIC_RELEASE);
        return;
    }
    if (t==h) return;
    const uint32_t v=pcm[t&PCM_MASK];
    *left+=(int16_t)(v&0xffffu);
    *right+=(int16_t)(v>>16);
    __atomic_store_n(&tail,t+1u,__ATOMIC_RELEASE);
}

/* Wait only for progress, not a fixed total transfer time. A stopped mixer
 * cannot hang an ELF forever. Yield through the existing DOS service path. */
static bool wait_room(unsigned need)
{
    if (terminate_requested()) return false;
    if (!__atomic_load_n(&cancel_pending,__ATOMIC_ACQUIRE) && room()>=need)
        return true;
    uint32_t t=__atomic_load_n(&tail,__ATOMIC_ACQUIRE), start=time_us_32();
    for (;;) {
        if (terminate_requested()) return false;
        if (!__atomic_load_n(&cancel_pending,__ATOMIC_ACQUIRE) && room()>=need)
            return true;
        uint32_t next=__atomic_load_n(&tail,__ATOMIC_ACQUIRE);
        if (next!=t) { t=next;start=time_us_32(); }
        else if ((uint32_t)(time_us_32()-start)>=PCM_STALL_US) return false;
        (void)arm_elf_yield();
    }
}
static void cancel(void)
{
    __atomic_store_n(&cancel_pending,1u,__ATOMIC_RELEASE);
}
/* Request and release are producer-side; the mixer acknowledges at
 * a frame boundary. A stalled mixer never leaves the ELF waiting forever. */
static bool acquire(SB16Timeline *t)
{
    if (!t) return false;
    uint32_t start=time_us_32();
    while (sb16_tl_lease(t)!=SB16_TL_FREE) {
        if (terminate_requested() || (uint32_t)(time_us_32()-start)>=PCM_STALL_US)
            return false;
        (void)arm_elf_yield();
    }
    if (terminate_requested()) return false;
    /* FREE guarantees no previous consumer still touches these positions.
     * Keep the wrap-safe head value, discard any cancelled tail. */
    __atomic_store_n(&tail,__atomic_load_n(&head,__ATOMIC_RELAXED),__ATOMIC_RELAXED);
    __atomic_store_n(&cancel_pending,0u,__ATOMIC_RELAXED);
    sb16_tl_request(t);
    start=time_us_32();
    while (sb16_tl_lease(t)!=SB16_TL_OWNED) {
        if (terminate_requested() || (uint32_t)(time_us_32()-start)>=PCM_STALL_US) {
            sb16_tl_release(t);
            return false;
        }
        (void)arm_elf_yield();
    }
    if (terminate_requested()) {
        sb16_tl_release(t);
        return false;
    }
    return true;
}
static int fk_audio_open(unsigned rate)
{
    if (!active || (owner && owner!=active) || rate<1000u || rate>96000u)
        return -1;
    if (!owner) {
        if (!acquire(active->timeline)) return -1;
        owner=active;
    } else if (!wait_room(0)) return -1;
    active->rate=rate;active->phase=0;active->open=true;
    return 0;
}

/* Exact rational nearest-neighbour resampling. phase is carried across
 * writes, including downsampling calls which produce no output. Count room
 * for an entire input frame before publishing any of its copies. */
static unsigned fk_audio_write(const short *lr,unsigned frames)
{
    FrankPCM *s=active;
    if (!s || s!=owner || !s->open || !lr) return 0;
    unsigned done=0;
    for (;done<frames;++done,lr+=2) {
        unsigned phase=s->phase;
        const unsigned n=phase<PCM_RATE ? (PCM_RATE-phase+s->rate-1u)/s->rate : 0u;
        if (!wait_room(n)) break;
        if (n) {
            const int l=(int)lr[0]*(int)s->gain/256;
            const int r=(int)lr[1]*(int)s->gain/256;
            const uint32_t v=(uint16_t)l|((uint32_t)(uint16_t)r<<16);
            unsigned h=__atomic_load_n(&head,__ATOMIC_RELAXED);
            for (unsigned i=0;i<n;++i) s->timeline->pcm[h++&PCM_MASK]=v;
            __atomic_store_n(&head,h,__ATOMIC_RELEASE);
        }
        s->phase=phase+n*s->rate-PCM_RATE;
    }
    return done;
}
static unsigned fk_audio_free(void)
{
    FrankPCM *s=active;
    if (!s || s!=owner || !s->open || __atomic_load_n(&cancel_pending,__ATOMIC_ACQUIRE)) return 0;
    /* n input frames fit iff n*PCM_RATE <= phase+room*rate. */
    return (s->phase+room()*s->rate)/PCM_RATE;
}
static void fk_audio_close(void)
{
    if (active && active==owner) active->open=false;
    /* Already queued audio continues to play; the lease is held until exit. */
}
static void fk_audio_volume(unsigned v)
{
    if (active) active->gain=(v>100u?100u:v)*256u/100u;
}
static void fk_beep(unsigned hz,unsigned ms)
{
    FrankPCM *s=active;
    if (!s || (owner && owner!=s) || !ms) return;
    FrankPCM saved=*s;
    if (fk_audio_open(PCM_RATE)) return;
    uint64_t remaining=(uint64_t)ms*PCM_RATE/1000u;
    unsigned phase=0;
    short buf[128*2];
    while (remaining && !terminate_requested()) {
        const unsigned n=remaining>128u?128u:(unsigned)remaining;
        for (unsigned i=0;i<n;++i) {
            const short v=hz && hz<=PCM_RATE/2u ? (phase<PCM_RATE/2u?-6000:6000) : 0;
            buf[2*i]=buf[2*i+1]=v;
            if (hz<=PCM_RATE/2u) {phase+=hz;if (phase>=PCM_RATE)phase-=PCM_RATE;}
        }
        if (fk_audio_write(buf,n)!=n) break;
        remaining-=n;
    }
    /* The beep ABI returns after playback, not merely after enqueueing. */
    if (!wait_room(PCM_FRAMES)) cancel();
    *s=saved;
}

int frank_pcm_run(SB16State *sb16,int (*body)(void *),void *opaque)
{
    FrankPCM context={.gain=256,.timeline=sb16_frank_timeline(sb16)};
    FrankPCM *saved=active;active=&context;
    int rc=body(opaque);
    if (owner==&context) {
        /* Drain on normal return, discard on Ctrl+C/DOS terminate or stalled
         * mixer. No reference to the application's stack survives this. */
        (void)wait_room(PCM_FRAMES);
        /* RELEASE is also the discard path. The next open waits for FREE
         * before resetting the FIFO; never wait on a stopped IRQ at exit. */
        sb16_tl_release(context.timeline);
        owner=NULL;
    }
    active=saved;
    return rc;
}
#define X(f) {#f,(void *)(f)}
static const struct {const char *name;void *addr;} exports[]={
    X(fk_audio_open),X(fk_audio_write),X(fk_audio_free),X(fk_audio_close),
    X(fk_audio_volume),X(fk_beep),
};
#undef X
uintptr_t frank_pcm_lookup(const char *name)
{
    if(name)for(size_t i=0;i<sizeof exports/sizeof exports[0];++i)
        if(!strcmp(name,exports[i].name))return (uintptr_t)exports[i].addr;
    return 0;
}
#else
uintptr_t frank_pcm_lookup(const char *name){(void)name;return 0;}
int frank_pcm_run(SB16State *sb16,int (*body)(void *),void *opaque){(void)sb16;return body(opaque);}
#endif
