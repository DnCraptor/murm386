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
/* The way of pc_service(): not when it can wait. */
static bool lazy;
static uint32_t services, waited;
static void service(SB16State *s)
{
    ++services;
    if (lazy) {
        const unsigned later = sb16_later(s, now_us, SB16_SERVICE_US);
        waited += later != 0;
        i8257_dma_run_but(&dma, later); i8257_dma_run_but(&hdma, later >> 4);
        if (!later) sb16_service(s, now_us);
        return;
    }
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
        now_us=124; service(&s); assert(!bytes_read); /* head held back */
        now_us=SB16_HEAD_DELAY_US; service(&s);
        assert(bytes_read==(uint32_t)((uint64_t)SB16_HEAD_DELAY_US*8065u/1000000u));
        now_us=63609; service(&s); assert(bytes_read==513 && !s.dma_running && irq_edges==1);
        assert(!s.dma_credit);
        if(host) assert(s.timeline.head!=s.timeline.read);
        now_us+=3000; start8(&s,513,132);
        service(&s); assert(bytes_read==513 && !s.dma_credit);
        now_us+=SB16_HEAD_DELAY_US; service(&s);
        assert(bytes_read==513+(uint32_t)((uint64_t)SB16_HEAD_DELAY_US*8065u/1000000u));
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
                /* Guest-visible progress is paced; the tail data may be
                 * captured earlier (sb16_snapshot_tail). */
                assert((uint32_t)dma.regs[1].now[1] <=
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
    printf("timer single-cycle %u bytes / %u us: %u starts, exact output%s\n",block,period,starts,
           lazy?", rare services":"");
}
static void auto_reissue(void)
{
    SB16State s; setup(&s); program_dma(&s,&dma,0,512,true);
    s.freq=22050;
    for(unsigned i=0;i<512;i++) guest[i]=pattern(0,i);
    dma_cmd(&s,0xc6,0,511);
    uint32_t next_svc=0,calls=0,seen_irq=0,seed=17,ends=0,end=512;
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
            const uint32_t due=(uint32_t)((uint64_t)now_us*22050u/1000000u);
            /* The interrupts come at the same services, the reads may be late */
            if(due>=end) { ++ends; end=due+512u; } /* the reissue starts a block */
            assert(irq_edges == ends);
            assert(lazy ? bytes_read <= due && due-bytes_read <= SB16_SERVICE_US*22050ull/1000000u+1u
                        : bytes_read == due);
            if (lazy && calls%7u==3u) { /* the guest reads the count */
                sb16_look(&s,&dma);
                const int at=i8257_read_chan(&dma,3,1);
                sb16_look(&s,&dma);
                const int left=at | (int)i8257_read_chan(&dma,3,1)<<8;
                const uint32_t seen=511u-(uint32_t)left, is=due%512u;
                assert(((is-seen)&511u) <= SB16_LOOK_US*22050ull/1000000u+1u);
            }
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
    printf("auto-init 22050 Hz, %u reissues: exact DMA clock and output%s\n",seen_irq,
           lazy?", rare services":"");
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
    /* 513 paced reads plus the 512-byte tail captured at 10 ms. */
    assert(bytes_read==1025 && dma.regs[1].now[1]==1008 && s.dma_running);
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
    /* Reprogram DMA, not DSP: one outstanding request completes DSP,
     * after the hold for a DSP command (SB16_RESID_HOLD_US). */
    program_dma(&s,&dma,0x2000,32,false);
    assert(bytes_read==1024 && s.resid==SB16_RESID_HELD);
    now_us+=SB16_RESID_HOLD_US; service(&s);
    now_us+=124; service(&s);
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
/* Paced data reads vs. the guests' own buffer writes (UFO, see
 * sb16_snapshot_tail). A: the producer completes the playing block right
 * after the start (INTRO adds its last channel after DSP 14h). B: the next
 * timer tick overwrites the buffer before the late-started block was read
 * (GEOSCAPE with a tick delivered 20 ms late). Both must play the data
 * the real card plays. */
static void snapshot_tail(void)
{
    /* skew: the single-cycle 8237 block runs a few bytes ahead of the DSP
     * block of the same size (UFO INTRO in the log: room 429..435 of 513),
     * the DSP tail continues in the next 8237 block the guest programs. */
    for (unsigned skew = 0; skew < 4; skew += 3)
    for (unsigned late = 0; late < 2; late++) {
        SB16State s; setup(&s);
        const unsigned block = late ? 1025u : 513u;
        for (unsigned i = 0; i < block; i++) guest[i] = 0x90;
        if (skew) {
            program_dma(&s, &dma, 0, block, false);
            s.time_const = 132;
            dma_cmd8(&s, 0, (int)skew);
            while (s.dma_running) { now_us += 100; service(&s); }
            sb16_ack_irq(&s, SB16_IRQ_8BIT);
            assert(dma.regs[1].now[1] == (int)skew && irq_edges == 1);
            s.time_const = 132;
            dma_cmd8(&s, 0, (int)block);
        } else {
            start8(&s, block, 132);
        }
        const uint32_t t0 = now_us, edges = irq_edges;
        mix(&s);
        uint32_t next_svc = t0, seed = 5;
        int first = 0, last = 0;
        const uint32_t end = (uint32_t)(((uint64_t)block * 1000000u + 8064u) / 8065u);
        for (uint32_t k = 0; usec(k) < end + 30000u; k++) {
            const uint32_t t = t0 + usec(k);
            while (next_svc <= t) {
                now_us = next_svc;
                const uint32_t rel = now_us - t0;
                if (!late && rel >= 600 && guest[block - 1] == 0x90)
                    for (unsigned i = 0; i < block; i++) guest[i] = 0xa0; /* +channel 3 */
                if (late && rel >= end - 9600u && guest[0] != 0x40)
                    for (unsigned i = 0; i < block; i++) guest[i] = 0x40; /* next mix */
                service(&s);
                /* The guest programs the next 8237 block at its TC. */
                if (skew && s.dma_running && (dma.mask & 2u))
                    program_dma(&s, &dma, 0, block, false);
                seed = seed * 1664525u + 1013904223u;
                next_svc += 310u + seed % 491u;
            }
            now_us = t;
            const int out = mix(&s);
            if (k < SB16_TL_DELAY + 40u) continue;
            const uint32_t v = usec(k - SB16_TL_DELAY);
            /* The last skew bytes come from the next 8237 block. */
            if (v + 200u + skew * 125u >= end) continue;
            if (v > 200u && !first) first = out;
            last = out;
        }
        if (late) assert(first == 0x1000 && last == 0x1000);
        else assert(first == 0x2000 && last == 0x2000);
        assert(!s.dma_running && irq_edges == edges + 1);
    }
    puts("single-cycle tail (also with the 8237 ahead of the DSP): late producer heard, "
         "early overwrite not heard: OK");
}

/* UFO INTRO mixes its last channel into the block after DSP 14h. A guest
 * slower than the paced first reads (here 2 ms) must still be heard from
 * the first byte on: the head is read after SB16_HEAD_DELAY_US. */
static void head_after_start(void)
{
    SB16State s; setup(&s);
    for (unsigned i = 0; i < 513; i++) guest[i] = 0x90;
    start8(&s, 513, 132);
    mix(&s);
    uint32_t next_svc = 0;
    int first = 0, last = 0, wrong = 0;
    for (uint32_t k = 0; usec(k) < 63600u + 30000u; k++) {
        const uint32_t t = usec(k);
        while (next_svc <= t) {
            now_us = next_svc;
            if (now_us >= 2000u && guest[0] == 0x90)
                for (unsigned i = 0; i < 513; i++) guest[i] = 0xa0;
            service(&s);
            next_svc += 310u;
        }
        now_us = t;
        const int out = mix(&s);
        if (k < SB16_TL_DELAY + 6u) continue;      /* first byte at 124 us */
        if (usec(k - SB16_TL_DELAY) + 200u >= 63600u) continue;
        if (!first) first = out;
        last = out;
        wrong += out != 0x2000;
    }
    assert(first == 0x2000 && last == 0x2000 && !wrong);
    puts("single-cycle head written 2 ms after the start: heard from the first byte: OK");
}

/* UFO INTRO (AUDIO_TRACE io): a late start leaves the DSP a few bytes
 * after the 8237 TC. At its next tick the guest arms the 8237 again and
 * sends DSP 14h ~0.5 ms later. The rest takes nothing from the new block
 * before the command, the command drops it, DSP and 8237 are aligned
 * again. Without a command the rest plays on after the hold
 * (snapshot_tail, terminal_count_contract). */
static void resid_rearm(void)
{
    SB16State s; setup(&s);
    program_dma(&s, &dma, 0, 513, false);
    s.time_const = 132; dma_cmd8(&s, 0, 517);
    while (dma.regs[1].now[1] < 513) { now_us += 100; service(&s); }
    assert(s.dma_running && s.left_till_irq == 4 && !irq_edges);
    for (unsigned tick = 0; tick < 4; tick++) {
        now_us += 7000; service(&s);
        sb16_ack_irq(&s, SB16_IRQ_8BIT); /* the tick reads 22Eh */
        const uint32_t edges = irq_edges;
        program_dma(&s, &dma, 0, 513, false);
        for (unsigned i = 0; i < 5; i++) { now_us += 100; service(&s); }
        assert(dma.regs[1].now[1] == 0 && irq_edges == edges);
        s.time_const = 132; dma_cmd8(&s, 0, 513);
        assert(s.resid == SB16_RESID_NONE && s.left_till_irq == 513);
        while (s.dma_running) { now_us += 100; service(&s); }
        assert(dma.regs[1].now[1] == 513 && irq_edges == edges + 1);
    }
    puts("single-cycle DSP rest at an 8237 re-arm: held, dropped by the next command, "
         "DSP and 8237 aligned: OK");
}

int main(void)
{
    terminal_count_contract();
    legacy_controller_contract();
    status_before_buffer_reuse();
    no_carry(); periodic(513,71427); periodic(1025,137493);
    auto_reissue(); pause_mask_format(); overwrite_independent();
    snapshot_tail();
    head_after_start();
    resid_rearm();
    lazy = true;
    services = waited = 0;
    periodic(513,71427); periodic(1025,137493); auto_reissue();
    snapshot_tail();
    head_after_start();
    resid_rearm();
    printf("%u of %u services waited\n", waited, services);
    assert(waited > services / 2u);
    puts("SB16 timeline backend: PASS");
}
