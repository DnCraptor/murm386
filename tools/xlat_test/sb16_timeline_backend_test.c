/* Regression for the SB16 timeline backend in the real DSP source.
 * Link the actual 8237 controller. Only guest memory, IRQ and time are mocked. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/sb16.c"

static I8257State dma, hdma;
static uint8_t guest[65536];
static uint32_t now_us, bytes_read, irq_edges;
static bool irq_level;

void *pcmalloc(long n) { return malloc((size_t)n); }
uint32_t get_uticks(void) { return now_us; }
/* The runner substitutes these two memory accesses for the RP2350
 * address space. All DMA channel state and port operations are real. */
uint8_t pload8(uint32_t addr)
{
    assert(addr < sizeof guest);
    ++bytes_read;
    return guest[addr];
}
void pstore8(uint32_t addr, uint8_t val)
{
    assert(addr < sizeof guest);
    guest[addr] = val;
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
    dma.mask=hdma.mask=0xff; hdma.dshift=1;
    s->isa_dma=&dma; s->isa_hdma=&hdma;
    s->irq=5; s->dma=1; s->hdma=5; s->ver=0x0405;
    s->freq=11025; s->time_const=-1; s->set_irq=irq;
    now_us=bytes_read=irq_edges=0; irq_level=false;
    i8257_dma_register_channel(&dma,1,SB_read_DMA,s);
    i8257_dma_register_channel(&hdma,5,SB_read_DMA,s);
}
static int mix(SB16State *s)
{
    int l=0,r=0; sb16_getsample(s,&r,&l); assert(l==r); return l;
}
static void service(SB16State *s)
{
    i8257_dma_run(&dma); i8257_dma_run(&hdma); sb16_service(s,now_us);
}
/* Program exactly the masked mode/address/count/unmask sequence. */
static void program_dma(SB16State *s, I8257State *d, unsigned addr,
                        unsigned bytes, bool autoinit)
{
    const unsigned shift=d->dshift, port=2u<<shift;
    const unsigned count=(bytes>>shift)-1u;
    const unsigned base=addr>>shift;
    assert(bytes && !(bytes & ((1u<<shift)-1u)));
    sb16_sync(s);
    i8257_write_cont(d,2u<<shift,5,1);
    i8257_write_cont(d,3u<<shift,0x49u|(autoinit?0x10u:0u),1);
    i8257_write_cont(d,4u<<shift,0,1);
    i8257_write_page(d,3,addr>>16);
    i8257_write_chan(d,port,base&255u,1);
    i8257_write_chan(d,port,base>>8,1);
    i8257_write_chan(d,port+(1u<<shift),count&255u,1);
    i8257_write_chan(d,port+(1u<<shift),count>>8,1);
    sb16_sync(s);
    i8257_write_cont(d,2u<<shift,1,1);
}
static void start8(SB16State *s, unsigned block, unsigned tc)
{
    program_dma(s,&dma,0,block,false);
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
                if(starts) {
                    assert(!s.dma_running && bytes_read==starts*block);
                    assert(dma.regs[1].now[1]==(int)block && (dma.mask&2u));
                    assert(i8257_read_cont(&dma,0,1)&2u);
                    assert(!(i8257_read_cont(&dma,0,1)&2u));
                }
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
    SB16State s; setup(&s); program_dma(&s,&dma,0,512,true);
    s.freq=22050;
    for(unsigned i=0;i<512;i++) guest[i]=pattern(0,i);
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
    SB16State s; setup(&s); mix(&s); program_dma(&s,&dma,0,512,true);
    s.freq=11025; dma_cmd(&s,0xc6,0,511);
    now_us=1000; service(&s); assert(bytes_read==11);
    s.dma_paused=true; control(&s,0);
    now_us=20000; service(&s); assert(bytes_read==11);
    control(&s,1); s.dma_paused=false; service(&s); assert(bytes_read==11);
    now_us+=1000; service(&s); assert(bytes_read==22);
    sb16_sync(&s); i8257_write_cont(&dma,2,5,1);
    now_us+=10000; service(&s); assert(bytes_read==22 && s.dma_credit<=1000000u);
    sb16_sync(&s); i8257_write_cont(&dma,2,1,1); service(&s); assert(bytes_read==23);
    const uint32_t head=s.timeline.head, dac=s.timeline.dac;
    program_dma(&s,&hdma,0,512,true);
    s.freq=44100; dma_cmd(&s,0xb6,0x30,255);
    assert(s.timeline.head==head && s.timeline.dac==dac);
    assert(!(dma.dreq&2u) && (hdma.dreq&2u) && !s.dma_credit);
    now_us+=23; service(&s); assert(bytes_read==27);
    puts("pause, DMA mask, rate/format/channel switch preserve rendered output: OK");
}
static void overwrite_independent(void)
{
    SB16State s; setup(&s); mix(&s); program_dma(&s,&dma,0,512,true);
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
/* Independent counters: the controller must not invent data beyond TC,
 * and the DSP must not raise IRQ before its own requested byte count. */
static void terminal_count_contract(void)
{
    SB16State s; setup(&s);
    memset(guest,0x90,1024); guest[0x2000]=0xa0;
    program_dma(&s,&dma,0,1024,false);
    s.time_const=132; dma_cmd8(&s,0,1025);
    now_us=137000; service(&s);
    printf("non-auto DMA=1024, DSP=1025: read=%u irq=%u TC=%u mask=%u\n",
           bytes_read,irq_edges,!!(dma.status&2u),!!(dma.mask&2u));
    assert(bytes_read==1024 && s.dma_running && s.left_till_irq==1 && !irq_edges);
    assert(dma.regs[1].now[1]==1024 && (dma.mask&2u));
    assert(i8257_read_cont(&dma,0,1)&2u);
    assert(!(i8257_read_cont(&dma,0,1)&2u));
    now_us+=3000; service(&s); assert(bytes_read==1024);
    /* Reprogram DMA, not DSP: one outstanding request completes DSP. */
    program_dma(&s,&dma,0x2000,32,false);
    assert(bytes_read==1025 && !s.dma_running && irq_edges==1);
    assert(dma.regs[1].now[1]==1 && !(dma.status&2u));
    assert(s.timeline.dac==0x20002000u);

    setup(&s); program_dma(&s,&dma,0,512,true);
    guest[0]=0x9f; guest[511]=0x81;
    s.time_const=132; dma_cmd8(&s,0,1025);
    now_us=137000; service(&s);
    assert(bytes_read==1025 && !s.dma_running && irq_edges==1);
    assert(dma.regs[1].now[1]==1 && !(dma.mask&2u));
    assert(i8257_read_cont(&dma,0,1)&2u);
    assert(s.timeline.dac==0x1f001f00u);

    setup(&s); program_dma(&s,&dma,0,1024,false);
    s.time_const=132; dma_cmd8(&s,0,512);
    now_us=64000; service(&s);
    assert(bytes_read==512 && !s.dma_running && irq_edges==1);
    assert(dma.regs[1].now[1]==512 && !(dma.status&2u) && !(dma.mask&2u));
    sb16_ack_irq(&s,SB16_IRQ_8BIT);
    dma_cmd8(&s,0,512); /* Same controller block, second DSP block. */
    now_us+=64000; service(&s);
    assert(bytes_read==1024 && irq_edges==2 && (dma.status&2u) && (dma.mask&2u));

    setup(&s); program_dma(&s,&hdma,0,512,false);
    s.freq=44100; dma_cmd(&s,0xb0,0,255);
    now_us=6000; service(&s);
    assert(bytes_read==512 && !s.dma_running && irq_edges==1);
    assert(hdma.regs[1].now[1]==512 && (hdma.mask&2u) && (hdma.status&2u));
    assert(s.mixer_regs[0x82]&SB16_IRQ_16BIT);
    puts("independent DSP/8237 counts, TC, masks, auto-init and 16-bit DMA: OK");
}
/* Legacy callbacks need not commit intermediate positions. */
static int legacy_dma(void *opaque,int chan,int pos,int len)
{
    (void)opaque; (void)chan;
    return pos < len ? len : pos;
}
static void legacy_controller_contract(void)
{
    SB16State s; setup(&s);
    i8257_dma_register_channel(&dma,1,legacy_dma,NULL);
    program_dma(&s,&dma,0,32,false);
    i8257_dma_hold_DREQ(&dma,1);
    i8257_dma_run(&dma);
    assert(dma.regs[1].now[1]==32 && (dma.mask&2u));
    assert(i8257_read_cont(&dma,0,1)&2u);
    assert(!(i8257_read_cont(&dma,0,1)&2u));
    /* Merely unmasking an exhausted software block must not relatch TC. */
    i8257_write_cont(&dma,2,1,1);
    assert(!(i8257_read_cont(&dma,0,1)&2u));
    i8257_dma_release_DREQ(&dma,1);
    program_dma(&s,&dma,0,32,true);
    i8257_dma_hold_DREQ(&dma,1);
    i8257_dma_run(&dma);
    assert(!dma.regs[1].now[1] && !(dma.mask&2u) && (dma.status&2u));
    puts("legacy callback contract: OK");
}
/* The store occurs between two device service calls. The first byte
 * was due before the store; the next one is still in the future. */
static void dma_before_store(void)
{
    SB16State s; setup(&s); mix(&s);
    memset(guest,0x90,1025);
    start8(&s,1025,132);
    now_us=125000; service(&s);
    assert(bytes_read==1008);
    now_us=126000;
    sb16_dma_before_write(&s,1016,1);
    assert(bytes_read==1008); /* future byte alone cannot force an early read */
    sb16_dma_before_write(&s,1015,4);
    assert(bytes_read==1016); /* only the due prefix, not the entire block */
    memset(guest+1015,0x10,4);
    now_us=126500; service(&s);
    assert(bytes_read==1020);
    /* Byte 1015 was read before the store. Bytes 1016..1018 were not due
     * yet and must observe the updated memory. */
    const unsigned oldframe=(uint32_t)((((uint64_t)1016*1000000u+8064u)/8065u*SB16_TL_RATE+999999u)/1000000u);
    const unsigned newframe=(uint32_t)((((uint64_t)1017*1000000u+8064u)/8065u*SB16_TL_RATE+999999u)/1000000u);
    assert(s.timeline.pcm[oldframe&(SB16_TL_CAP-1u)]==0x10001000u);
    assert(s.timeline.pcm[newframe&(SB16_TL_CAP-1u)]==0x90009000u);
    now_us=137000; service(&s);
    assert(bytes_read==1025 && !s.dma_running && irq_edges==1);
    puts("DMA reads due before overlapping guest store; future bytes remain live: OK");
}
/* Same direction as the four-byte stores in GEOSCAPE, not a synthetic
 * instantaneous replacement of the entire buffer. The final guard byte
 * is not rewritten. Check the exact DAC values for all 17 tail bytes. */
static void dma_forward_rewrite(void)
{
    for(unsigned guarded=0;guarded<2;guarded++) {
        SB16State s; setup(&s); mix(&s);
        memset(guest,0x90,1024); guest[1024]=0x80;
        start8(&s,1025,132);
        now_us=125000; service(&s);
        assert(bytes_read==1008);
        for(unsigned p=0;p<1024;p+=4) {
            now_us=125000+1000*p/1024;
            if(guarded) sb16_dma_before_write(&s,p,4);
            memset(guest+p,0x10,4);
        }
        now_us=137000; service(&s);
        unsigned wrong=0;
        for(unsigned p=1008;p<1025;p++) {
            const uint32_t due=(uint32_t)(((uint64_t)(p+1)*1000000u+8064u)/8065u);
            const uint32_t f=(uint32_t)(((uint64_t)due*SB16_TL_RATE+999999u)/1000000u);
            const uint32_t wr=125000+1000*(p&~3u)/1024;
            const uint32_t expected=p==1024?0u:wr<due?0x90009000u:0x10001000u;
            wrong+=s.timeline.pcm[f&(SB16_TL_CAP-1u)]!=expected;
        }
        assert(wrong==(guarded?0u:8u));
        printf("forward DMA rewrite guarded=%u: wrong tail bytes=%u\n",guarded,wrong);
    }
}
int main(void)
{
    dma_before_store();
    dma_forward_rewrite();
    terminal_count_contract();
    legacy_controller_contract();
    status_before_buffer_reuse();
    no_carry(); periodic(513,71427); periodic(1025,137493);
    auto_reissue(); pause_mask_format(); overwrite_independent();
    puts("SB16 timeline backend: PASS");
}
