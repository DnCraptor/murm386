#include <assert.h>
#include <stdio.h>
#include "ext_lane_codec.h"
static const unsigned pins[4]={0,1,6,7};
int main(void) {
    for(unsigned mask=1;mask<=15;++mask) {
        unsigned pos[4],n=0,physical=0;
        for(unsigned i=0;i<4;++i) if(mask&(1u<<i)) {
            pos[n++]=i; physical|=1u<<pins[i];
        }
        assert(n==ext_width(mask));
        for(unsigned value=0;value<256;++value) {
            unsigned ns=(8+n-1)/n;
            uint32_t tx=ext_lane_pack(mask,value), rx=0;
            for(unsigned sym=0;sym<ns;++sym) {
                unsigned nibble=0,byte=0;
                for(unsigned j=0;j<n;++j) {
                    unsigned bit=(value>>(sym*n+j))&1u;
                    nibble|=bit<<pos[j]; byte|=bit<<pins[pos[j]];
                }
                assert((tx&15u)==nibble);
                tx>>=4;
                // Inactive inputs, including return GP22, may all read HIGH.
                rx=(rx>>8)|((uint32_t)(byte|(255u^physical))<<24);
            }
            assert(!tx);
            if(n>=2) {
                assert(ext_lane_unpack(mask,rx)==value);
                if(n==3) assert(ext_lane_unpack(mask,rx|(1u<<(24+pins[pos[2]])))>255);
            }
        }
    }
    // All physical sample pairs, with arbitrary inactive GPIO levels.
    for(unsigned pair=0;pair<65536u;++pair) {
        unsigned expected=0;
        for(unsigned sym=0;sym<2;++sym)
            for(unsigned lane=0;lane<4;++lane)
                expected|=((pair>>(8u*sym+pins[lane]))&1u)<<(4u*sym+lane);
        uint32_t word=((uint32_t)pair<<16)|0x5aa5u;
        assert(ext_lane_unpack4(word)==expected);
        assert(ext_lane_unpack(15,word)==expected);
    }
    for(unsigned v=0;v<256;++v) {
        uint32_t tx=ext_lane_broadcast(v);
        for(unsigned i=0;i<8;++i) assert(((tx>>(4*i))&15u)==(((v>>i)&1u)?15u:0u));
    }
    puts("15 masks x 256 bytes, inactive GPIO holes, padding, broadcast: PASS");
}
