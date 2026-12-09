#include "../ext_forward_link.h"
#include <assert.h>
#include <stdio.h>

/* Independent physical wiring model: M1 sample bit -> M2 GPIO -> PIO
 * rotated 16-bit input. Noise on unused pads must not change a frame. */
static uint16_t rx_sample(unsigned tx, unsigned mask, unsigned noise) {
    uint16_t sample = (uint16_t)noise;
    for (unsigned lane=0; lane<6; ++lane) {
        if (!(mask & (1u<<lane))) continue;
        unsigned pin=(unsigned)ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE,true,lane);
        unsigned bit=(pin+32u-20u)&31u;
        sample=(uint16_t)((sample & ~(1u<<bit)) | (((tx>>lane)&1u)<<bit));
    }
    return sample;
}
static void roundtrip(void) {
    unsigned long pairs=0;
    for (unsigned mask=1;mask<=EXT_FWD_BENCH;++mask) {
        if (mask==15 || !ext_fwd_extended(mask) || ext_fwd_width(mask)<4) continue;
        unsigned n=ext_fwd_symbols(mask);
        assert(n==3 || n==4);
        for (unsigned v=0;v<=65535u;++v) {
            uint32_t packed=ext_fwd_pack_pair(mask,(uint16_t)v);
            uint16_t s[4];
            for(unsigned i=0;i<4;++i) s[i]=rx_sample(packed>>(8u*i),mask,0xffffu);
            uint32_t a=(uint32_t)s[0] | ((uint32_t)s[1]<<16);
            uint32_t b=n==3 ? ((uint32_t)s[2]<<16) : (uint32_t)s[2] | ((uint32_t)s[3]<<16);
            uint16_t got;
            assert(ext_fwd_unpack_pair(mask,a,b,&got) && got==v);
            ++pairs;
        }
    }
    assert(pairs==21ul*65536ul);
    uint16_t result;
    assert(!ext_fwd_unpack_pair(63,0,1u<<28,&result)); /* nonzero padding */
    printf("extended physical pair codec: %lu pairs PASS\n",pairs);
}
static void discovery(void) {
    for(unsigned role=0;role<3;++role) for(unsigned b=0;b<2;++b) {
        unsigned pool=ext_fwd_mapped((enum ext_fwd_role)role,b);
        for(unsigned lane=0;lane<EXT_FWD_COUNT;++lane) {
            if(!(pool&EXT_FWD_BIT(lane))) continue;
            unsigned pin=(unsigned)ext_fwd_gpio((enum ext_fwd_role)role,b,lane);
            for(unsigned v=0;v<256;++v) {
                uint32_t samples[9]={0};
                for(unsigned i=0;i<8;++i) samples[i]=((~v>>i)&1u)<<pin;
                assert(ext_fwd_probe_word(samples,pin)==(uint32_t)(uint8_t)~v<<23);
                samples[8]=1u<<pin;
                assert(ext_fwd_probe_word(samples,pin)>>31);
            }
        }
    }
    for(unsigned v=0;v<256;++v) for(unsigned mask=1;mask<=63;++mask) {
        for(unsigned i=0;i<12;++i) {
            unsigned word=ext_fwd_probe_pair((uint16_t)mask,(uint8_t)v,i/2);
            unsigned sample=(word>>(16u*(i&1u)))&0xffffu;
            assert(sample==((i==0 || (i<=8 && ((~v>>(i-1u))&1u)))?mask:0));
        }
    }
    unsigned checked=0;
    for(unsigned a=0;a<64;++a) for(unsigned b=0;b<64;++b) for(unsigned c=0;c<64;++c) {
        ext_fwd_mask_t masks[3]={ext_fwd_usable(a),ext_fwd_usable(b),ext_fwd_usable(c)};
        unsigned best=ext_fwd_best(masks);
        if(best==3) continue;
        uint8_t msg[EXT_FWD_REPLY_BYTES];
        ext_fwd_reply(msg,masks,best);
        assert(ext_fwd_reply_valid(msg,best,7,63));
        ++checked;
        for(unsigned rate=0;rate<3;++rate) if(rate!=best)
            assert(!ext_fwd_reply_valid(msg,rate,7,63));
    }
    ext_fwd_mask_t masks[3]={0,63,31};
    uint8_t msg[EXT_FWD_REPLY_BYTES];
    ext_fwd_reply(msg,masks,1);
    for(unsigned i=0;i<sizeof msg*8;++i) {
        msg[i/8]^=1u<<(i%8);
        assert(!ext_fwd_reply_valid(msg,1,7,63));
        msg[i/8]^=1u<<(i%8);
    }
    assert(!ext_fwd_reply_valid(msg,1,7,31));
    ext_fwd_return_probe p={0};
    for(unsigned repeat=0;repeat<2;++repeat) for(unsigned i=0;i<sizeof msg;++i) {
        uint32_t word=(uint32_t)(uint8_t)~msg[i]<<23;
        ext_fwd_return_feed(&p,0,word,1,7,63);
        ext_fwd_return_feed(&p,3,word,1,7,63);
    }
    assert(ext_fwd_return_detected(&p)==9);
    unsigned offered=7, probe=63; bool resuming=false;
    for(unsigned next=0;next<4;++next) {
        const unsigned groups[4]={15,12,8,63};
        for(unsigned rate=0;rate<3;++rate) ext_fwd_reject_trial(&offered,&probe,&resuming,rate);
        assert(offered==7 && probe==groups[next]);
    }
    printf("extended discovery: %u masks/rates, probe waveforms and CRC PASS\n",checked);
}
int main(void) {
    roundtrip(); discovery();
    return 0;
}
