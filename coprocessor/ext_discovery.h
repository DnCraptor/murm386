#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ext_wire.h"

/* Four physical lane bits: EXT2, EXT4, EXT6, EXT8. No mandatory lane. */
enum { EXT_RATE_COUNT = 3, EXT_LANE_ALL = 15, EXT_PROBE_BYTES = 8,
       EXT_PROBE_REPEATS = 3, EXT_PROBE_REQUIRED = 2,
       EXT_DISCOVERY_EXPIRE_US = 6000, EXT_DISCOVERY_RETRY_US = 8000,
       EXT_DISCOVERY_RESUME_US = 200000 };
static inline uint32_t ext_discovery_baud(unsigned rate) {
    static const uint32_t baud[EXT_RATE_COUNT] = {60000000u,48000000u,32000000u};
    return rate < EXT_RATE_COUNT ? baud[rate] : 0;
}
static inline unsigned ext_width(unsigned mask) {
    return !!(mask & 1u) + !!(mask & 2u) + !!(mask & 4u) + !!(mask & 8u);
}
static inline unsigned ext_symbols(unsigned mask) {
    unsigned n = ext_width(mask);
    return n ? (8u+n-1u)/n : 0;
}
/* Select forward goodput before wire/RPC overhead: byte has four framing
 * symbols plus ceil(8/width) data symbols. Ties prefer faster return baud. */
static inline unsigned ext_discovery_best(const uint8_t masks[3]) {
    unsigned best = EXT_RATE_COUNT;
    for (unsigned i = 0; i < EXT_RATE_COUNT; ++i) {
        if (!masks[i] || masks[i] > EXT_LANE_ALL) continue;
        if (best == EXT_RATE_COUNT ||
            (uint64_t)ext_discovery_baud(i)*(4u+ext_symbols(masks[best])) >
            (uint64_t)ext_discovery_baud(best)*(4u+ext_symbols(masks[i]))) best = i;
    }
    return best;
}
/* An unanswered sweep is not a failed rate: the peer might be booting.
 * Only reject a rate after a CRC-valid discovery reply selected it and
 * subsequent qualification failed. A new physical group starts at 60. */
static inline void ext_discovery_reject(unsigned *offered, unsigned *probe_mask,
                                        unsigned selected) {
    if (selected >= EXT_RATE_COUNT) return;
    *offered &= ~(1u << selected);
    if (*offered) return;
    *offered = 7;
    *probe_mask = *probe_mask == 15 ? 12u : *probe_mask == 12 ? 8u : 15u;
}
/* A different-baud listener can stall on a later offer. Its completed
 * probes are evidence from this sweep; reset only the partial decoder. */
static inline void ext_discovery_restart_probe(unsigned confirmed, uint8_t pos[4],
        uint8_t poll[4], uint8_t hits[4]) {
    for(unsigned j=0;j<4;++j) {
        pos[j]=poll[j]=0;
        hits[j]=(confirmed&(1u<<j)) ? EXT_PROBE_REQUIRED : 0;
    }
}
/* Requalify a previously working mode once before another full search.
 * EXT8 remains the START reference for discovery, even when not selected. */
static inline void ext_discovery_resume(unsigned *offered, unsigned *probe_mask,
        unsigned rate, unsigned lanes) {
    *offered=1u<<rate;
    *probe_mask=lanes|8u;
}
static inline void ext_discovery_reject_trial(unsigned *offered, unsigned *probe_mask,
        bool *resuming, unsigned selected) {
    if(*resuming) {
        *resuming=false;
        *offered=7;
        *probe_mask=15;
    }
    ext_discovery_reject(offered,probe_mask,selected);
}
static inline bool ext_discovery_quiet(uint32_t now, uint32_t last) {
    return (uint32_t)(now - last) >= EXT_DISCOVERY_EXPIRE_US;
}
static inline uint8_t ext_probe_byte(unsigned rate, unsigned pos) {
    static const uint8_t pattern[6] = {0x96,0x69,0x00,0xff,0x55,0xaa};
    return pos < 6 ? pattern[pos] : pos == 6 ? (uint8_t)(0x38u+rate) : (uint8_t)(0xc7u-rate);
}
/* Separate poll sequence: never count a poll as a rate offer. */
static inline uint8_t ext_poll_byte(unsigned rate,unsigned pos) {
    static const uint8_t pattern[6]={0xa7,0x58,0x33,0xcc,0x0f,0xf0};
    return pos<6 ? pattern[pos] : pos==6 ? (uint8_t)(0x70u+rate) : (uint8_t)(0x8fu-rate);
}
/* Reconstruct a one-lane UART frame from two parallel data words and
 * one stop sample, in the same representation as ext_uart_rx. */
static inline uint32_t ext_probe_lane_word(const uint32_t words[3],unsigned pin) {
    uint32_t data=0;
    for(unsigned i=0;i<8;++i) data|=((words[i/4]>>(8u*(i%4)+pin))&1u)<<i;
    return (data<<23)|(((words[2]>>(24u+pin))&1u)<<31);
}
static inline bool ext_pattern_feed(unsigned rate,uint8_t *pos,uint32_t word,bool poll) {
    if(word>>31) {*pos=0;return false;}
    uint8_t byte=(uint8_t)~(word>>23);
    uint8_t expected=poll ? ext_poll_byte(rate,*pos) : ext_probe_byte(rate,*pos);
    if(byte!=expected) {
        *pos=byte==(poll ? ext_poll_byte(rate,0) : ext_probe_byte(rate,0)) ? 1 : 0;
        return false;
    }
    if(++*pos!=EXT_PROBE_BYTES) return false;
    *pos=0;return true;
}
static inline bool ext_probe_feed(unsigned rate,uint8_t *pos,uint32_t word) {
    return ext_pattern_feed(rate,pos,word,false);
}
static inline bool ext_poll_feed(unsigned rate,uint8_t *pos,uint32_t word) {
    return ext_pattern_feed(rate,pos,word,true);
}
/* Eight-byte response, fits one RX FIFO. The three masks describe the
 * complete sweep. Rate is checked against both the receiver and score. */
static inline void ext_discovery_reply(uint8_t out[8], const uint8_t masks[3], unsigned rate) {
    out[0]=0xc3; out[1]=0x3c;
    for(unsigned i=0;i<3;++i) out[2+i]=masks[i];
    out[5]=(uint8_t)rate;
    uint16_t crc=0xffff;
    for(unsigned i=0;i<6;++i) crc=ext_wire_crc_byte(crc,out[i]);
    out[6]=(uint8_t)crc; out[7]=(uint8_t)(crc>>8);
}
static inline bool ext_discovery_valid(const uint8_t in[8], unsigned rate, unsigned offered) {
    if (in[0]!=0xc3 || in[1]!=0x3c || in[5]!=rate || rate>=EXT_RATE_COUNT || !(offered&(1u<<rate))) return false;
    for(unsigned i=0;i<3;++i)
        if(in[2+i]>EXT_LANE_ALL || (!(offered&(1u<<i)) && in[2+i])) return false;
    if(ext_discovery_best(in+2)!=rate) return false;
    uint16_t crc=0xffff;
    for(unsigned i=0;i<6;++i) crc=ext_wire_crc_byte(crc,in[i]);
    return in[6]==(uint8_t)crc && in[7]==(uint8_t)(crc>>8);
}
