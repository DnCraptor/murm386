#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ext_discovery.h"
static unsigned reference(const uint8_t masks[3]) {
    static const unsigned baud[3]={60,48,32}, slots[5]={0,12,8,7,6};
    unsigned best=3, numerator=0,denominator=1;
    for(unsigned i=0;i<3;++i) {
        unsigned width=0;
        for(unsigned j=0;j<4;++j) if(masks[i]&(1u<<j)) ++width;
        if(width && baud[i]*denominator>numerator*slots[width]) {
            best=i;numerator=baud[i];denominator=slots[width];
        }
    }
    return best;
}
static uint32_t sample(uint8_t b) {return (uint32_t)(uint8_t)~b<<23;}
int main(void) {
    for(unsigned a=0;a<16;++a) for(unsigned b=0;b<16;++b) for(unsigned c=0;c<16;++c) {
        uint8_t masks[3]={a,b,c},reply[8];
        unsigned rate=ext_discovery_best(masks);
        assert(rate==reference(masks));
        if(rate==3) continue;
        ext_discovery_reply(reply,masks,rate);
        for(unsigned offered=1;offered<=7;++offered) {
            bool expected=(!a||(offered&1))&&(!b||(offered&2))&&(!c||(offered&4));
            assert(ext_discovery_valid(reply,rate,offered)==expected);
        }
        for(unsigned other=0;other<3;++other) assert(ext_discovery_valid(reply,other,7)==(other==rate));
        for(unsigned i=0;i<8;++i) for(unsigned bit=0;bit<8;++bit) {
            reply[i]^=1u<<bit;assert(!ext_discovery_valid(reply,rate,7));reply[i]^=1u<<bit;
        }
    }
    for(unsigned rate=0;rate<3;++rate) for(unsigned sent=0;sent<3;++sent) {
        uint8_t pos=0; unsigned hits=0;
        for(unsigned round=0;round<3;++round) for(unsigned i=0;i<8;++i)
            hits+=ext_probe_feed(rate,&pos,sample(ext_probe_byte(sent,i)));
        assert(hits==(sent==rate?3u:0u));
        for(unsigned bad=0;bad<8;++bad) {
            pos=0;hits=0;
            for(unsigned i=0;i<8;++i) hits+=ext_probe_feed(rate,&pos,sample(ext_probe_byte(rate,i))|(i==bad?0x80000000u:0));
            assert(!hits);
        }
    }
    /* All combinations of lane values, including holes and stop bits. */
    static const unsigned pins[4]={0,1,6,7};
    for(unsigned mask=0;mask<16;++mask) for(unsigned v=0;v<256;++v) {
        uint32_t words[3]={0x3c3c3c3cu,0x3c3c3c3cu,0x3c000000u};
        for(unsigned lane=0;lane<4;++lane) {
            uint8_t raw=(uint8_t)(v+lane*73u);
            for(unsigned i=0;i<8;++i)
                words[i/4]|=((uint32_t)(raw>>i)&1u)<<(8u*(i%4)+pins[lane]);
            words[2]|=((mask>>lane)&1u)<<(24u+pins[lane]);
        }
        for(unsigned lane=0;lane<4;++lane) {
            uint32_t got=ext_probe_lane_word(words,pins[lane]);
            assert((got>>31)==((mask>>lane)&1u));
            assert((uint8_t)(got>>23)==(uint8_t)(v+lane*73u));
        }
    }
    for(unsigned r=0;r<3;++r) for(unsigned sent=0;sent<3;++sent) {
        uint8_t probe=0,poll=0; unsigned probes=0,polls=0;
        for(unsigned i=0;i<8;++i) {
            uint32_t w=sample(ext_poll_byte(sent,i));
            probes+=ext_probe_feed(r,&probe,w); polls+=ext_poll_feed(r,&poll,w);
        }
        assert(!probes && polls==(r==sent));
        probe=poll=0; probes=polls=0;
        for(unsigned i=0;i<8;++i) {
            uint32_t w=sample(ext_probe_byte(sent,i));
            probes+=ext_probe_feed(r,&probe,w); polls+=ext_poll_feed(r,&poll,w);
        }
        assert(!polls && probes==(r==sent));
    }
    /* Cold start / independent restart: absence of a peer does not
     * eliminate a rate or a lane group, however many sweeps it misses. */
    unsigned offered=7, probe_mask=15;
    for(unsigned i=0;i<1000;++i) {
        ext_discovery_reject(&offered,&probe_mask,EXT_RATE_COUNT);
        assert(offered==7 && probe_mask==15);
    }
    /* Confirmed failure of a selected mode still uses bounded fallback. */
    static const unsigned groups[]={15,12,8,15};
    for(unsigned group=0;group<3;++group) {
        assert(offered==7 && probe_mask==groups[group]);
        ext_discovery_reject(&offered,&probe_mask,2);
        assert(offered==3 && probe_mask==groups[group]);
        ext_discovery_reject(&offered,&probe_mask,3);
        assert(offered==3 && probe_mask==groups[group]);
        ext_discovery_reject(&offered,&probe_mask,0);
        assert(offered==2 && probe_mask==groups[group]);
        ext_discovery_reject(&offered,&probe_mask,1);
        assert(offered==7 && probe_mask==groups[group+1]);
    }
    assert(!ext_discovery_quiet(6999,1000));
    assert(ext_discovery_quiet(7000,1000));
    assert(ext_discovery_quiet(5999,UINT32_MAX));
    assert(!ext_discovery_quiet(5998,UINT32_MAX));
    assert(EXT_DISCOVERY_RETRY_US>EXT_DISCOVERY_EXPIRE_US);
    for(unsigned m=0;m<=15;++m) {
        uint8_t pos[4]={1,2,3,4}, poll[4]={2,3,4,5}, hits[4]={1,1,1,1};
        ext_discovery_restart_probe(m,pos,poll,hits);
        for(unsigned j=0;j<4;++j) {
            assert(!pos[j] && !poll[j]);
            assert(hits[j]==((m&(1u<<j))?EXT_PROBE_REQUIRED:0));
        }
    }
    for(unsigned rate=0;rate<3;++rate) for(unsigned m=1;m<=15;++m) {
        bool resume=true;
        ext_discovery_resume(&offered,&probe_mask,rate,m);
        assert(offered==(1u<<rate) && probe_mask==(m|8u));
        ext_discovery_reject_trial(&offered,&probe_mask,&resume,rate);
        assert(!resume && offered==(7u&~(1u<<rate)) && probe_mask==15);
    }
    puts("4096 mask triples, offer subsets, CRC corruptions, wrong rate/stop, parallel samples, poll separation, cold-start retry and quiet boundary: PASS");
}
