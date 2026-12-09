/* cc -std=c11 -O2 -Wall -Wextra -Werror coprocessor/tests/test_ext_wide_discovery.c -o /tmp/ext-wide && /tmp/ext-wide */
#include "../ext_wide_discovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_control(void) {
    uint8_t p[EXT_WIDE_CONTROL_BYTES];
    for (unsigned mask = 0; mask <= EXT_FWD_ALL; ++mask) {
        ext_wide_control offer = { .kind=EXT_WIDE_OFFER, .token=(uint16_t)(mask*117u), .offered=(ext_fwd_mask_t)mask };
        ext_wide_control c = {0};
        bool valid = (mask & EXT_FWD_BIT(EXT_FWD_8)) != 0;
        assert(ext_wide_encode(p, &offer) == valid);
        if (!valid) continue;
        assert(ext_wide_decode(&c, p, sizeof p));
        assert(c.kind == offer.kind && c.token == offer.token && c.offered == mask);
        for (unsigned i=0; i<sizeof p; ++i)
            for (unsigned bit=0; bit<8; ++bit) {
                p[i] ^= (uint8_t)(1u<<bit);
                assert(!ext_wide_decode(&c, p, sizeof p));
                p[i] ^= (uint8_t)(1u<<bit);
            }
        for (unsigned len=0; len<sizeof p; ++len) assert(!ext_wide_decode(&c,p,len));
        ext_wide_control result = offer;
        result.kind = EXT_WIDE_RESULT;
        result.accepted = (ext_fwd_mask_t)(mask & 0x555u);
        result.conflict = (ext_fwd_mask_t)(mask & 0xaaau);
        assert(ext_wide_encode(p,&result) && ext_wide_decode(&c,p,sizeof p));
        assert(ext_wide_matches(&offer,&c));
        assert(c.accepted==result.accepted && c.conflict==result.conflict);
        ++c.token; assert(!ext_wide_matches(&offer,&c));
        c = result; c.accepted |= 0x8000u; assert(!ext_wide_encode(p,&c));
        c = result; c.accepted = c.conflict = EXT_FWD_BIT(EXT_FWD_8);
        assert(!ext_wide_encode(p,&c));
        c = offer; c.accepted = EXT_FWD_BIT(EXT_FWD_8); assert(!ext_wide_encode(p,&c));
    }
}
static void check_signatures(void) {
    for (unsigned token=0; token<=UINT16_MAX; ++token) {
        uint16_t signatures[EXT_FWD_COUNT];
        for (unsigned i=0; i<EXT_FWD_COUNT; ++i) {
            signatures[i] = ext_wide_signature(i,(uint16_t)token);
            assert(__builtin_popcount(signatures[i])==8);
            for (unsigned j=0; j<i; ++j)
                assert(__builtin_popcount(signatures[i]^signatures[j])==8);
        }
    }
}
/* Model the electrical connection, not the receiver's expected pattern.
 * TX samples originate at real HOST GPIO positions; wire[] maps each RX
 * lane to a logical HOST lane, or -1 for a disconnected line. */
static ext_wide_control simulate(enum ext_fwd_role host, bool hb, bool sb,
        ext_fwd_mask_t wired, ext_fwd_mask_t offered, const int wire[EXT_FWD_COUNT],
        unsigned base, unsigned width, uint16_t token, int corrupt_lane,
        int corrupt_sample, bool noise) {
    ext_wide_control offer={.kind=EXT_WIDE_OFFER,.token=token,.offered=offered}, result;
    ext_wide_rx rx;
    assert(ext_wide_rx_init(&rx,EXT_FWD_M2_TEST_SLAVE,sb,base,width));
    assert(!ext_wide_rx_result(&rx,&offer,&result));
    for (unsigned sample=0; sample<EXT_WIDE_SAMPLES; ++sample) {
        uint32_t tx;
        assert(ext_wide_tx_symbol(host,hb,wired,offered,token,sample,&tx));
        assert(!(tx & ~ext_wide_gpio_mask(host,hb,offered)));
        uint32_t value=noise?UINT32_MAX:0;
        for (unsigned i=0; i<EXT_FWD_COUNT; ++i) {
            int pin=ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE,sb,i);
            if(pin<0) continue;
            uint32_t bit=UINT32_C(1)<<(((unsigned)pin+32u-base)&31u);
            value &= ~bit;
            int src=wire[i]<0?-1:ext_fwd_gpio(host,hb,(unsigned)wire[i]);
            if(src>=0 && (tx & (UINT32_C(1)<<src))) value |= bit;
            if((int)i==corrupt_lane && (int)sample==corrupt_sample) value ^= bit;
        }
        assert(ext_wide_rx_sample(&rx,value));
    }
    assert(!ext_wide_rx_sample(&rx,0));
    assert(ext_wide_rx_result(&rx,&offer,&result));
    assert(ext_wide_matches(&offer,&result));
    return result;
}
int main(void) {
    check_control(); check_signatures();
    uint32_t invalid;
    assert(!ext_wide_tx_symbol(EXT_FWD_M1_HOST,false,0x3f,0x3f,0,0,&invalid));
    assert(!ext_wide_tx_symbol(EXT_FWD_M1_HOST,true,0x3f,0x7f,0,0,&invalid));
    assert(!ext_wide_tx_symbol(EXT_FWD_M2_TEST_SLAVE,true,0x3f,0x3f,0,0,&invalid));
    unsigned topology_count=0;
    for (unsigned host=EXT_FWD_M1_HOST; host<=EXT_FWD_M2_HOST; ++host)
        for(unsigned hb=0;hb<2;++hb) for(unsigned sb=0;sb<2;++sb) {
            const ext_fwd_mask_t wired=host==EXT_FWD_M1_HOST?EXT_WIDE_M1_M2_BENCH:EXT_FWD_ALL;
            ext_fwd_mask_t offered=ext_wide_offer_mask((enum ext_fwd_role)host,hb,wired);
            ext_fwd_mask_t mapped=ext_fwd_mapped(EXT_FWD_M2_TEST_SLAVE,sb);
            ext_fwd_mask_t common=offered&mapped;
            assert(offered==(host==EXT_FWD_M1_HOST?(hb?0x3fu:0x1fu):(hb?0x33fu:0x13fu)));
            for(unsigned connected=0;connected<=EXT_FWD_ALL;++connected) {
                if(connected&~common) continue;
                int wire[EXT_FWD_COUNT];
                for(unsigned i=0;i<EXT_FWD_COUNT;++i) wire[i]=(connected&EXT_FWD_BIT(i))?(int)i:-1;
                ext_wide_control r=simulate((enum ext_fwd_role)host,hb,sb,wired,offered,wire,0,32,(uint16_t)(connected*129u),-1,-1,true);
                assert(r.accepted==connected && !r.conflict);
                r=simulate((enum ext_fwd_role)host,hb,sb,wired,offered,wire,20,sb?24:16,0x1973,-1,-1,true);
                assert(r.accepted==connected && !r.conflict);
                ++topology_count;
            }
            int wire[EXT_FWD_COUNT];
            for(unsigned i=0;i<EXT_FWD_COUNT;++i) wire[i]=(common&EXT_FWD_BIT(i))?(int)i:-1;
            for(unsigned i=0;i<EXT_FWD_COUNT;++i) if(common&EXT_FWD_BIT(i)) {
                for(unsigned bit=0;bit<EXT_WIDE_SAMPLES;++bit) {
                    ext_wide_control r=simulate((enum ext_fwd_role)host,hb,sb,wired,offered,wire,0,32,0x4fd1,(int)i,(int)bit,false);
                    assert(r.accepted==(common&~EXT_FWD_BIT(i)) && !r.conflict);
                }
                for(unsigned j=0;j<EXT_FWD_COUNT;++j) if(j!=i && (mapped&EXT_FWD_BIT(j))) {
                    int old=wire[j]; wire[j]=(int)i; /* wrong wire or dominant short */
                    ext_wide_control r=simulate((enum ext_fwd_role)host,hb,sb,wired,offered,wire,0,32,0x5b33,-1,-1,false);
                    assert(!(r.accepted&EXT_FWD_BIT(i)) && (r.conflict&EXT_FWD_BIT(i)));
                    assert(!(r.accepted&EXT_FWD_BIT(j)));
                    wire[j]=old;
                    if(!(common&EXT_FWD_BIT(j))) continue;
                    wire[i]=(int)j; wire[j]=(int)i;
                    r=simulate((enum ext_fwd_role)host,hb,sb,wired,offered,wire,0,32,0x5b33,-1,-1,false);
                    assert(r.conflict==(EXT_FWD_BIT(i)|EXT_FWD_BIT(j)));
                    assert(r.accepted==(common&~r.conflict));
                    wire[i]=(int)i; wire[j]=(int)j;
                }
            }
        }
    /* Wired OR/AND of two or more distinct balanced Walsh signatures
     * cannot be mistaken for any valid balanced signature. */
    for(unsigned group=1;group<=EXT_FWD_ALL;++group) if(__builtin_popcount(group)>1) {
        uint16_t o=0,a=UINT16_MAX;
        for(unsigned i=0;i<EXT_FWD_COUNT;++i) if(group&EXT_FWD_BIT(i)) {
            uint16_t s=ext_wide_signature(i,0x4fd1); o|=s; a&=s;
        }
        assert(__builtin_popcount(o)>8 && __builtin_popcount(a)<8);
    }
    printf("EXT wide discovery: 65536 tokens, 4096 control masks, %u connected topologies (2 windows), CRC, missing, swapped, aliased and corrupt lanes PASS\n",topology_count);
    return 0;
}
