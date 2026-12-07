#pragma once
#include "ext_discovery.h"
#include <string.h>

/* Mask order: EXT18,22,24,26. M2 TX spans GP9..24; M1 RX spans GP22..29.
 * Only these four GPIOs are muxed/enabled as outputs. */
#define EXT_RETURN_PHYS_MASK 0x2007u
#define EXT_RETURN_HOST_MASK 0x71u
static inline unsigned ext_return_tx_pins(unsigned lanes) {
    return ((lanes&1u)<<13)|((lanes&2u))|((lanes&4u))|((lanes&8u)>>3);
}
static inline unsigned ext_return_rx_pins(unsigned lanes) {
    return (lanes&1u)|((lanes&14u)<<3);
}
/* Full-width reply: two physical 16-bit symbols fit one FIFO word.
 * Spread the two nibbles into halfwords, then permute both at once.
 * EXT18 -> bit 13, EXT22 -> bit 1, EXT24 -> bit 2, EXT26 -> bit 0. */
static inline uint32_t ext_return_pack4(uint8_t value) {
    uint32_t pair = (value & 15u) | ((uint32_t)(value & 0xf0u) << 12);
    return ((pair & 0x00010001u) << 13) | (pair & 0x00060006u) |
           ((pair & 0x00080008u) >> 3);
}
/* Two physical 16-bit symbols per FIFO word. The r7 TX program uses two
 * words pulled before START; first FIFO word contains data symbols 2/3
 * (zero at full width). */
/* Constant-mask specializations keep the TX hot path loop-free. */
#define RT(m,v) ( \
    (((m)&1u)?(((v)&1u)<<13):0u) | \
    (((m)&2u)?((((v)>>!!((m)&1u))&1u)<<1):0u) | \
    (((m)&4u)?((((v)>>(!!((m)&1u)+!!((m)&2u)))&1u)<<2):0u) | \
    (((m)&8u)?(((v)>>(!!((m)&1u)+!!((m)&2u)+!!((m)&4u)))&1u):0u))
static inline uint64_t ext_return_pack(unsigned lanes,uint8_t value) {
#define RP(m,k) ((uint64_t)RT(m,value) | ((uint64_t)RT(m,value>>(k))<<16) | \
                 ((uint64_t)RT(m,value>>(2u*(k)))<<32) | ((uint64_t)RT(m,value>>(3u*(k)))<<48))
    switch(lanes) {
    case 3:return RP(3,2); case 5:return RP(5,2); case 6:return RP(6,2);
    case 9:return RP(9,2); case 10:return RP(10,2); case 12:return RP(12,2);
    case 7:return RP(7,3); case 11:return RP(11,3); case 13:return RP(13,3); case 14:return RP(14,3);
    case 15:return ext_return_pack4(value);
    default:return 0; // one-bit frames use the original UART program
    }
#undef RP
}
#undef RT
/* One probe UART byte, START/data/STOP/STOP/IDLE = 12 symbols.
 * All six words are queued before the probe transmitter is enabled. */
static inline uint32_t ext_return_probe_pair(uint8_t value,unsigned pair) {
    uint32_t result=0;
    for(unsigned j=0;j<2;++j) {
        unsigned s=2u*pair+j;
        if(s==0 || (s<=8 && (((uint8_t)~value)>>(s-1u)&1u)))
            result|=EXT_RETURN_PHYS_MASK<<(16u*j);
    }
    return result;
}
#define RU(m,v) ( \
    (((m)&1u)?((v)&1u):0u) | \
    (((m)&2u)?((((v)>>4)&1u)<<!!((m)&1u)):0u) | \
    (((m)&4u)?((((v)>>5)&1u)<<(!!((m)&1u)+!!((m)&2u))):0u) | \
    (((m)&8u)?((((v)>>6)&1u)<<(!!((m)&1u)+!!((m)&2u)+!!((m)&4u))):0u))
static inline unsigned ext_return_unpack4(uint32_t word) {
    // Last two 8-bit samples occupy bits 16..31 of the ISR.
    return ((word >> 16) & 1u) | ((word >> 19) & 14u) |
           ((word >> 20) & 16u) | ((word >> 23) & 224u);
}
static inline unsigned ext_return_unpack(unsigned mask,uint32_t word) {
    if(mask==15) return ext_return_unpack4(word);
#define RU2(m) (RU(m,word)|(RU(m,word>>8)<<2)|(RU(m,word>>16)<<4)|(RU(m,word>>24)<<6))
#define RU3(m) (RU(m,word>>8)|(RU(m,word>>16)<<3)|(RU(m,word>>24)<<6))
    switch(mask) {
    case 3:return RU2(3); case 5:return RU2(5); case 6:return RU2(6);
    case 9:return RU2(9); case 10:return RU2(10); case 12:return RU2(12);
    case 7:return RU3(7); case 11:return RU3(11); case 13:return RU3(13); case 14:return RU3(14);
    default:return 256u;
    }
#undef RU2
#undef RU3
}
#undef RU
/* Three identical CRC-valid discovery replies. Only lanes agreeing with
 * the mandatory EXT18 response qualify. No acceptance of a lone byte. */
typedef struct {
    uint8_t bytes[4][8],canonical[4][8],pos[4],hits[4];
} ext_return_probe;
static inline void ext_return_feed(ext_return_probe *p,unsigned lane,uint32_t word,
        unsigned rate,unsigned offered,unsigned forward_mask) {
    if(word>>31) {p->pos[lane]=0;return;}
    unsigned v=(uint8_t)~(word>>23),pos=p->pos[lane];
    if(!pos && v!=0xc3) return;
    p->bytes[lane][pos++]=(uint8_t)v;
    p->pos[lane]=(uint8_t)(pos==8?0:pos);
    if(pos!=8) return;
    const uint8_t *b=p->bytes[lane];
    if(!ext_discovery_valid(b,rate,offered) || ((b[2]|b[3]|b[4])&~forward_mask)) return;
    if(!p->hits[lane] || memcmp(b,p->canonical[lane],8)) {
        memcpy(p->canonical[lane],b,8);p->hits[lane]=1;
    } else if(p->hits[lane]<EXT_PROBE_REQUIRED) ++p->hits[lane];
}
static inline unsigned ext_return_detected(const ext_return_probe *p) {
    if(p->hits[0]<EXT_PROBE_REQUIRED) return 0;
    unsigned mask=1;
    for(unsigned lane=1;lane<4;++lane)
        if(p->hits[lane]>=EXT_PROBE_REQUIRED && !memcmp(p->canonical[0],p->canonical[lane],8))
            mask|=1u<<lane;
    return mask;
}
/* HOST confirms the return mask over the already selected forward bus.
 * CRC16 covers magic and mask. EXT18 remains mandatory for discovery. */
static inline void ext_return_select(uint8_t out[4],unsigned mask) {
    out[0]=0xb7;out[1]=(uint8_t)mask;
    uint16_t crc=ext_wire_crc_byte(ext_wire_crc_byte(0xffff,out[0]),out[1]);
    out[2]=(uint8_t)crc;out[3]=(uint8_t)(crc>>8);
}
static inline bool ext_return_selection_valid(const uint8_t in[4]) {
    if(in[0]!=0xb7 || in[1]>15 || !(in[1]&1u)) return false;
    uint16_t crc=ext_wire_crc_byte(ext_wire_crc_byte(0xffff,in[0]),in[1]);
    return in[2]==(uint8_t)crc && in[3]==(uint8_t)(crc>>8);
}
