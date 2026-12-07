#include <assert.h>
#include <stdio.h>
#include "ext_return_codec.h"
static const unsigned txpin[4]={13,1,2,0},rxpin[4]={0,4,5,6};
static uint32_t wire_word(unsigned value,unsigned stop) {
    return ((uint32_t)(uint8_t)~value<<23)|(stop<<31);
}
int main(void) {
    unsigned tested=0;
    for(unsigned mask=1;mask<=15;++mask) {
        unsigned width=ext_width(mask),ns=ext_symbols(mask),phys=0,host=0;
        for(unsigned lane=0;lane<4;++lane) if(mask&(1u<<lane)) {
            phys|=1u<<txpin[lane];host|=1u<<rxpin[lane];
        }
        assert(ext_return_tx_pins(mask)==phys && ext_return_rx_pins(mask)==host);
        uint8_t sel[4];ext_return_select(sel,mask);
        assert(ext_return_selection_valid(sel)==!!(mask&1));
        for(unsigned j=0;j<32;++j) {
            sel[j/8]^=1u<<(j%8);assert(!ext_return_selection_valid(sel));sel[j/8]^=1u<<(j%8);
        }
        if(width<2) continue;
        for(unsigned val=0;val<256;++val) {
            uint64_t packed=ext_return_pack(mask,(uint8_t)val);
            uint32_t received=0;
            for(unsigned sym=0;sym<ns;++sym) {
                unsigned m2=(unsigned)(packed>>(sym*16))&0xffffu,m1=0,k=0;
                assert(!(m2&~phys));
                for(unsigned lane=0;lane<4;++lane) if(mask&(1u<<lane)) {
                    unsigned bit=(val>>(sym*width+k++))&1u;
                    assert(((m2>>txpin[lane])&1u)==bit);
                    m1|=bit<<rxpin[lane];
                }
                // All unrelated/disabled pads high: codec must ignore them.
                received=(received>>8)|((m1|(255u^host))<<24);
            }
            assert(ext_return_unpack(mask,received)==val);
            if(width==3) {
                unsigned high=31u-__builtin_clz(mask);
                assert(ext_return_unpack(mask,received|(1u<<(24+rxpin[high])))>255u);
            }
            ++tested;
        }
    }
    // All pairs of physical samples, including every state of the holes.
    // The lower ISR half may contain stale data and must not affect RX.
    for(unsigned pair=0;pair<65536u;++pair) {
        unsigned expected=0;
        for(unsigned sym=0;sym<2;++sym)
            for(unsigned lane=0;lane<4;++lane)
                expected|=((pair>>(8u*sym+rxpin[lane]))&1u)<<(4u*sym+lane);
        uint32_t word=((uint32_t)pair<<16)|0xa55au;
        assert(ext_return_unpack4(word)==expected);
        assert(ext_return_unpack(15,word)==expected);
    }
    for(unsigned val=0;val<256;++val)
        for(unsigned pair=0;pair<6;++pair) {
            uint32_t raw=ext_return_probe_pair((uint8_t)val,pair);
            for(unsigned j=0;j<2;++j) {
                unsigned sym=pair*2+j;
                bool high=sym==0||(sym<=8&&(((uint8_t)~val>>(sym-1u))&1u));
                assert(((raw>>(16*j))&0xffffu)==(high?EXT_RETURN_PHYS_MASK:0));
            }
        }
    // End-to-end masks: a missing EXT18 cannot train the return bus.
    // Every other subset must be recovered independently at each rate.
    for(unsigned rate=0;rate<3;++rate) for(unsigned conn=0;conn<16;++conn) {
        uint8_t masks[3]={0},reply[8];masks[rate]=15;
        ext_discovery_reply(reply,masks,rate);
        ext_return_probe p={0};
        for(unsigned rep=0;rep<3;++rep) for(unsigned byte=0;byte<8;++byte)
            for(unsigned lane=0;lane<4;++lane)
                ext_return_feed(&p,lane,wire_word((conn&(1u<<lane))?reply[byte]:255,0),rate,1u<<rate,15);
        assert(ext_return_detected(&p)==((conn&1u)?conn:0));
        // A CRC-valid reply with DIFFERENT forward mask cannot join the group.
        if(conn&1u) {
            masks[rate]=8;ext_discovery_reply(reply,masks,rate);
            for(unsigned rep=0;rep<3;++rep) for(unsigned i=0;i<8;++i)
                ext_return_feed(&p,1,wire_word(reply[i],0),rate,1u<<rate,15);
            assert(!(ext_return_detected(&p)&2u));
        }
    }
    printf("return codec: %u wide byte cases, 256 probe bytes, 48 discovery cases: PASS\n",tested);
}
