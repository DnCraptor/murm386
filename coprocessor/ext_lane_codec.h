#pragma once
#include <stdint.h>

/* EXT2/4/6 are bits 0/1/2 in the negotiated mask. EXT8 is mandatory.
 * PIO's 8-pin window ends at EXT8 on either board. The M2 window has
 * holes, including the opposite-direction EXT18; never mux those holes. */
#if defined(BOARD_M1)
#define EXT_LANE_P2 4u
#define EXT_LANE_P4 5u
#elif defined(BOARD_M2)
#define EXT_LANE_P2 0u
#define EXT_LANE_P4 1u
#else
#error EXT lane codec requires M1 or M2
#endif
#define EXT_LANE_ALL 7u
#define EXT_LANE_WIDTH(m) (1u + !!((m)&1u) + !!((m)&2u) + !!((m)&4u))
#define EXT_LANE_SYMBOLS(m) ((8u + EXT_LANE_WIDTH(m) - 1u) / EXT_LANE_WIDTH(m))
/* Compile-time deposit/extract into the selected GPIO positions, in EXT
 * order. Precompute byte packing and symbol extraction in FLASH, not RAM. */
#define EXT_LANE_MAP(m,v) ( \
    (((m)&1u) ? (((v)&1u)<<EXT_LANE_P2) : 0u) | \
    (((m)&2u) ? ((((v)>>(!!((m)&1u)))&1u)<<EXT_LANE_P4) : 0u) | \
    (((m)&4u) ? ((((v)>>(!!((m)&1u)+!!((m)&2u)))&1u)<<6) : 0u) | \
    ((((v)>>(EXT_LANE_WIDTH(m)-1u))&1u)<<7))
#define EXT_LANE_UNMAP(m,v) ( \
    (((m)&1u) ? (((v)>>EXT_LANE_P2)&1u) : 0u) | \
    (((m)&2u) ? ((((v)>>EXT_LANE_P4)&1u)<<(!!((m)&1u))) : 0u) | \
    (((m)&4u) ? ((((v)>>6)&1u)<<(!!((m)&1u)+!!((m)&2u))) : 0u) | \
    ((((v)>>7)&1u)<<(EXT_LANE_WIDTH(m)-1u)))
#define EXT_LANE_PACK(m,v) ( \
    (uint32_t)EXT_LANE_MAP(m,(v)) | \
    ((uint32_t)EXT_LANE_MAP(m,((v)>>EXT_LANE_WIDTH(m)))<<8) | \
    ((uint32_t)EXT_LANE_MAP(m,((v)>>(2u*EXT_LANE_WIDTH(m))))<<16) | \
    ((uint32_t)EXT_LANE_MAP(m,((v)>>(3u*EXT_LANE_WIDTH(m))))<<24))
#define EXT_LANE_16(f,m,b) f(m,b),f(m,b+1),f(m,b+2),f(m,b+3), \
    f(m,b+4),f(m,b+5),f(m,b+6),f(m,b+7),f(m,b+8),f(m,b+9), \
    f(m,b+10),f(m,b+11),f(m,b+12),f(m,b+13),f(m,b+14),f(m,b+15)
#define EXT_LANE_256(f,m) {EXT_LANE_16(f,m,0),EXT_LANE_16(f,m,16), \
    EXT_LANE_16(f,m,32),EXT_LANE_16(f,m,48),EXT_LANE_16(f,m,64), \
    EXT_LANE_16(f,m,80),EXT_LANE_16(f,m,96),EXT_LANE_16(f,m,112), \
    EXT_LANE_16(f,m,128),EXT_LANE_16(f,m,144),EXT_LANE_16(f,m,160), \
    EXT_LANE_16(f,m,176),EXT_LANE_16(f,m,192),EXT_LANE_16(f,m,208), \
    EXT_LANE_16(f,m,224),EXT_LANE_16(f,m,240)}
#define EXT_LANE_TABLE(f) {EXT_LANE_256(f,1),EXT_LANE_256(f,2), \
    EXT_LANE_256(f,3),EXT_LANE_256(f,4),EXT_LANE_256(f,5), \
    EXT_LANE_256(f,6),EXT_LANE_256(f,7)}
static const uint32_t ext_lane_pack[7][256] = EXT_LANE_TABLE(EXT_LANE_PACK);

/* Right-shifting IN places the last symbol at bits 24..31, earlier ones below.
 * Three-lane frames have one padding bit, which must remain zero. */
static inline unsigned ext_lane_unpack(uint8_t mask, unsigned width, uint32_t word) {
    // The receive FIFO is only eight words deep. Avoid multiple independent
    // XIP data reads for each byte: specialize the extraction by mask.
    // width is implied by mask; retain the caller's interface.
    (void)width;
#define U(m,o) EXT_LANE_UNMAP(m, (word >> (o)))
#define U2(m) (U(m,0) | (U(m,8)<<2) | (U(m,16)<<4) | (U(m,24)<<6))
#define U3(m) (U(m,8) | (U(m,16)<<3) | (U(m,24)<<6))
    switch (mask) {
        case 1: return U2(1);
        case 2: return U2(2);
        case 3: return U3(3);
        case 4: return U2(4);
        case 5: return U3(5);
        case 6: return U3(6);
        case 7: return U(7,16) | (U(7,24)<<4);
        default: return 256u;
    }
#undef U3
#undef U2
#undef U
}
