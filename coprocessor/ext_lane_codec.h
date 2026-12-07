#pragma once
#include <stdint.h>
#include "ext_discovery.h"

/* HOST TX uses contiguous GP14..17. SLAVE RX uses GP20..27 with
 * holes at 22..25. Only selected physical pins are enabled as outputs. */
static inline uint32_t ext_lane_pack(unsigned mask, uint8_t value) {
    uint32_t result=0;
    unsigned width=ext_width(mask), symbols=ext_symbols(mask);
    for(unsigned s=0;s<symbols;++s) {
        unsigned k=0;
        for(unsigned lane=0;lane<4;++lane) if(mask&(1u<<lane)) {
            result |= (uint32_t)((value>>(s*width+k))&1u) << (4u*s+lane);
            ++k;
        }
    }
    return result;
}
/* Broadcast a single UART bit simultaneously on all four pads. */
static inline uint32_t ext_lane_broadcast(uint8_t value) {
    uint32_t result=0;
    for(unsigned i=0;i<8;++i) if(value&(1u<<i)) result|=15u<<(4u*i);
    return result;
}
/* Extract the actual M2 pin positions, ignoring GP22..25 and inactive lanes.
 * Specialize each mask: no table or loop in the byte receive hot path. */
#define U(m,v) ( \
    (((m)&1u)?((v)&1u):0u) | \
    (((m)&2u)?((((v)>>1)&1u)<<!!((m)&1u)):0u) | \
    (((m)&4u)?((((v)>>6)&1u)<<(!!((m)&1u)+!!((m)&2u))):0u) | \
    (((m)&8u)?((((v)>>7)&1u)<<(!!((m)&1u)+!!((m)&2u)+!!((m)&4u))):0u))
static inline unsigned ext_lane_unpack4(uint32_t word) {
    // GP20/21 and GP26/27; middle four output bits share one shift.
    return ((word >> 16) & 3u) | ((word >> 20) & 60u) | ((word >> 24) & 192u);
}
static inline unsigned ext_lane_unpack(unsigned mask, uint32_t word) {
    if(mask==15) return ext_lane_unpack4(word);
#define U2(m) (U(m,word)|(U(m,word>>8)<<2)|(U(m,word>>16)<<4)|(U(m,word>>24)<<6))
#define U3(m) (U(m,word>>8)|(U(m,word>>16)<<3)|(U(m,word>>24)<<6))
    switch(mask) {
    case 3:return U2(3); case 5:return U2(5); case 6:return U2(6);
    case 9:return U2(9); case 10:return U2(10); case 12:return U2(12);
    case 7:return U3(7); case 11:return U3(11); case 13:return U3(13); case 14:return U3(14);
    default:return 256u;
    }
#undef U2
#undef U3
}
#undef U
