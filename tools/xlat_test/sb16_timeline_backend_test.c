/* Regression for the SB16 timeline backend in the real DSP source.
 * Guest memory, controller dispatch, IRQ and microseconds are mocked. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/sb16.c"

static I8257State dma, hdma;
static SB16State *device;
static uint8_t guest[65536];
static uint32_t now_us, bytes_read, irq_edges, length, position, dreq;
static bool irq_level;

void *pcmalloc(long n) { return malloc((size_t)n); }
uint32_t get_uticks(void) { return now_us; }
void i8257_dma_hold_DREQ(IsaDma *d, int ch) { (void)d; dreq |= 1u << ch; }
void i8257_dma_release_DREQ(IsaDma *d, int ch) { (void)d; dreq &= ~(1u << ch); }
void i8257_dma_register_channel(IsaDma *d, int ch, IsaDmaTransferHandler f, void *p)
{ (void)d; (void)ch; (void)f; (void)p; }
int i8257_dma_read_memory(IsaDma *d, int ch, void *p, int pos, int len)
{
    (void)d;
    assert(pos >= 0 && len > 0 && (unsigned)(pos+len) <= sizeof guest);
    if (ch & 4) assert(!(pos & 1) && !(len & 1));
    memcpy(p, guest+pos, (size_t)len);
    bytes_read += (uint32_t)len;
    return len;
}
int i8257_dma_write_memory(IsaDma *d, int ch, void *p, int pos, int len)
{ (void)d; (void)ch; (void)p; (void)pos; return len; }
void i8257_dma_run(void *d)
{
    int ch = d == &hdma ? 5 : 1;
    if (device && length && (dreq & (1u << ch)) &&
        !(((I8257State *)d)->mask & (1u << (ch & 3))))
        position = (uint32_t)SB_read_DMA(device, ch, (int)position, (int)length);
}
static void irq(void *p, int n, int level)
{
    (void)p; assert(n==5);
    if (level && !irq_level) ++irq_edges;
    irq_level=level!=0;
}
static void setup(SB16State *s)
{
    memset(s,0,sizeof *s); memset(&dma,0,sizeof dma); memset(&hdma,0,sizeof hdma);
    memset(guest,0x80,sizeof guest);
    device=s; s->isa_dma=&dma; s->isa_hdma=&hdma;
    s->irq=5; s->dma=1; s->hdma=5; s->ver=0x0405;
    s->freq=11025; s->time_const=-1; s->set_irq=irq;
    now_us=bytes_read=irq_edges=length=position=dreq=0; irq_level=false;
}
static int mix(SB16State *s)
{
    int l=0,r=0; sb16_getsample(s,&r,&l); assert(l==r); return l;
}
static void service(SB16State *s)
{
    i8257_dma_run(&dma); i8257_dma_run(&hdma); sb16_service(s,now_us);
}
static void start8(SB16State *s, unsigned block, unsigned tc)
{
    sb16_sync(s);
    position=0; length=block;
    s->time_const=(int)tc;
    dma_cmd8(s,0,(int)block);
}
static uint8_t pattern(unsigned block, unsigned offset)
{
    return (uint8_t)(32u + (block*13u + offset*7u) % 192u);
}
static int pattern_pcm(unsigned block,unsigned offset)
{
    return ((int)pattern(block,offset)-128)*256;
}
static uint32_t usec(uint32_t frame)
{
    return (uint32_t)((uint64_t)frame*1000000u/SB16_TL_RATE);
}
/* No guest reads can be advanced by an unplayed physical tail. */
static void no_carry(void)
{
    for (unsigned host=0;host<2;host++) {
        SB16State s; setup(&s);
        if(host) mix(&s);
        start8(&s,513,132);
        assert(s.bytes_per_second==8065 && !s.dma_credit);
        service(&s); assert(!bytes_read);
        now_us=123; service(&s); assert(!bytes_read);
        now_us=124; service(&s); assert(bytes_read==1);
        now_us=63609; service(&s); assert(bytes_read==513 && !s.dma_running && irq_edges==1);
        assert(!s.dma_credit);
        if(host) assert(s.timeline.head!=s.timeline.read);
        now_us+=3000; start8(&s,513,132);
        service(&s); assert(bytes_read==513 && !s.dma_credit);
        now_us+=124; service(&s); assert(bytes_read==514);
    }
    puts("single-cycle restart independent of physical queue: OK");
}
/* INTRO and GEOSCAPE periods; the oracle includes their REAL idle gaps. */
static void periodic(unsigned block,unsigned period)
{
    SB16State s; setup(&s);
    const unsigned rate=8065;
    uint32_t next_start=0,next_svc=0,starts=0,calls=0,seed=123;
    const uint32_t frames=441000;
    for(uint32_t k=0;k<frames;k++) {
        uint32_t t=usec(k);
        while(next_start<=t || next_svc<=t) {
            if(next_start<=next_svc) {
                now_us=next_start;
                sb16_sync(&s);
                if(starts) assert(!s.dma_running && bytes_read==starts*block);
                sb16_ack_irq(&s,SB16_IRQ_8BIT);
                for(unsigned i=0;i<block;i++) guest[i]=pattern(starts,i);
                start8(&s,block,132); ++starts; next_start+=period;
                assert(bytes_read==(starts-1)*block && !s.dma_credit);
            } else {
                now_us=next_svc; service(&s);
                assert(bytes_read <= (starts-1)*block +
                    (uint32_t)(((uint64_t)(now_us-(starts-1)*period)*rate)/1000000u));
                seed=seed*1664525u+1013904223u;
                next_svc+=(++calls%241u==0)?12500u:310u+seed%491u;
            }
        }
        now_us=t;
        int out=mix(&s);
        if(k<SB16_TL_DELAY) { assert(!out); continue; }
        uint32_t v=usec(k-SB16_TL_DELAY);
        unsigned b=v/period;
        unsigned n=(unsigned)((uint64_t)(v%period)*rate/1000000u);
        if(n>block) n=block;
        int expected=n?pattern_pcm(b,n-1):b?pattern_pcm(b-1,block-1):0;
        assert(out==expected);
    }
    printf("timer single-cycle %u bytes / %u us: %u starts, exact output\n",block,period,starts);
}
static void auto_reissue(void)
{
    SB16State s; setup(&s); length=512;
    s.freq=22050;
    for(unsigned i=0;i<length;i++) guest[i]=pattern(0,i);
    dma_cmd(&s,0xc6,0,511);
    uint32_t next_svc=0,calls=0,seen_irq=0,seed=17;
    for(uint32_t k=0;k<441000u;k++) {
        const uint32_t t=usec(k);
        while(next_svc<=t) {
            now_us=next_svc; service(&s);
            if(irq_edges!=seen_irq) {
                seen_irq=irq_edges; sb16_ack_irq(&s,SB16_IRQ_8BIT);
                uint32_t credit=s.dma_credit, clock=s.dma_clock_us;
                dma_cmd(&s,0xc6,0,511);
                assert(s.dma_credit==credit && s.dma_clock_us==clock);
            }
            assert(bytes_read == (uint32_t)((uint64_t)now_us*22050u/1000000u));
            seed=seed*1664525u+1013904223u;
            next_svc+=(++calls%241u==0)?12500u:310u+seed%491u;
        }
        now_us=t; int out=mix(&s);
        if(k<SB16_TL_DELAY) { assert(!out); continue; }
        uint32_t v=usec(k-SB16_TL_DELAY);
        unsigned n=(unsigned)((uint64_t)v*22050u/1000000u);
        assert(out==(n?pattern_pcm(0,(n-1u)%512u):0));
    }
    assert(seen_irq>400);
    printf("auto-init 22050 Hz, %u reissues: exact DMA clock and output\n",seen_irq);
}
static void pause_mask_format(void)
{
    SB16State s; setup(&s); mix(&s); length=512;
    s.freq=11025; dma_cmd(&s,0xc6,0,511);
    now_us=1000; service(&s); assert(bytes_read==11);
    s.dma_paused=true; control(&s,0);
    now_us=20000; service(&s); assert(bytes_read==11);
    control(&s,1); s.dma_paused=false; service(&s); assert(bytes_read==11);
    now_us+=1000; service(&s); assert(bytes_read==22);
    sb16_sync(&s); dma.mask|=2u;
    now_us+=10000; service(&s); assert(bytes_read==22 && s.dma_credit<=1000000u);
    dma.mask&=~2u; service(&s); assert(bytes_read==23);
    const uint32_t head=s.timeline.head, dac=s.timeline.dac;
    sb16_sync(&s); position=0; length=512;
    s.freq=44100; dma_cmd(&s,0xb6,0x30,255);
    assert(s.timeline.head==head && s.timeline.dac==dac);
    assert(!(dreq&2u) && (dreq&(1u<<5)) && !s.dma_credit);
    now_us+=23; service(&s); assert(bytes_read==27);
    puts("pause, DMA mask, rate/format/channel switch preserve rendered output: OK");
}
static void overwrite_independent(void)
{
    SB16State s; setup(&s); mix(&s); length=512;
    s.freq=44100; dma_cmd(&s,0xc6,0,511);
    for(now_us=400;now_us<=1000000;now_us+=400) service(&s);
    assert(bytes_read==44100 && s.timeline.head-s.timeline.first==SB16_TL_CAP);
    puts("unconsumed/full host queue does not throttle DMA: OK");
}
/* A guest may reuse the DMA source immediately after reading the IRQ
 * status. All requests already due must observe the old memory. */
static void status_before_buffer_reuse(void)
{
    SB16State s; setup(&s); s.port=0x220;
    mix(&s);
    memset(guest,0x90,1024); guest[1024]=0x80;
    start8(&s,1025,132);
    now_us=125000; service(&s);
    assert(bytes_read==1008 && s.dma_running);
    now_us=137000;
    assert(sb16_dsp_read(&s,0x22e)==0x80);
    assert(bytes_read==1025 && !s.dma_running && irq_edges==1);
    assert(!sb16_irq_pending(&s));
    memset(guest,0x10,1024);
    now_us+=200; sb16_sync(&s);
    const unsigned frame=(126000ull*SB16_TL_RATE+999999u)/1000000u;
    assert(s.timeline.pcm[frame & (SB16_TL_CAP-1u)]==0x10001000u);
    assert(bytes_read==1025 && !sb16_irq_pending(&s));
    puts("IRQ status before DMA buffer reuse: OK");
}
int main(void)
{
    status_before_buffer_reuse();
    no_carry(); periodic(513,71427); periodic(1025,137493);
    auto_reissue(); pause_mask_format(); overwrite_independent();
    puts("SB16 timeline backend: PASS");
}
